// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

package main

import (
	"bufio"
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"time"
)

// Node talks JSON-RPC to the operator's own quidcoind on this computer.
type Node struct {
	URL, User, Pass string // set by hand (flags), or found by detect()
	DataDirs        []string
	Port            string // overrides rpcport from quidcoin.conf
	Dir             string // data folder of the node in use
	fixed           bool

	mu     sync.Mutex
	client http.Client
}

type rpcError struct {
	Code    int    `json:"code"`
	Message string `json:"message"`
}

func (e *rpcError) Error() string { return e.Message }

var errNoNode = errors.New("no running Quidcoin node found")

func defaultDataDirs() []string {
	var d []string
	if a := os.Getenv("APPDATA"); a != "" {
		d = append(d, `C:\Quidcoin\data`, filepath.Join(a, "Quidcoin-Wallet"), filepath.Join(a, "Quidcoin"))
	}
	if h, err := os.UserHomeDir(); err == nil {
		d = append(d, filepath.Join(h, ".quidcoin"))
	}
	return d
}

// readConf returns rpcport, rpcuser and rpcpassword from the main section of quidcoin.conf.
func readConf(dir string) map[string]string {
	out := map[string]string{}
	f, err := os.Open(filepath.Join(dir, "quidcoin.conf"))
	if err != nil {
		return out
	}
	defer f.Close()
	main := true
	s := bufio.NewScanner(f)
	for s.Scan() {
		line := strings.TrimSpace(strings.TrimPrefix(s.Text(), "\ufeff"))
		if strings.HasPrefix(line, "[") {
			main = line == "[main]"
			continue
		}
		k, v, ok := strings.Cut(line, "=")
		if !ok || !main || strings.HasPrefix(line, "#") {
			continue
		}
		k = strings.TrimSpace(k)
		if _, seen := out[k]; !seen { // the node uses the first value too
			out[k] = strings.TrimSpace(v)
		}
	}
	return out
}

type login struct{ dir, url, user, pass string }

// logins lists every node folder on this computer with the passwords found in it.
func (n *Node) logins() []login {
	var out []login
	for _, dir := range n.DataDirs {
		conf := readConf(dir)
		port := n.Port
		if port == "" {
			port = conf["rpcport"]
		}
		if port == "" {
			port = "27332"
		}
		url := "http://127.0.0.1:" + port + "/"
		for _, sub := range []string{"", "regtest"} {
			if b, err := os.ReadFile(filepath.Join(dir, sub, ".cookie")); err == nil {
				if u, p, ok := strings.Cut(strings.TrimSpace(string(b)), ":"); ok {
					out = append(out, login{dir, url, u, p})
				}
			}
		}
		if conf["rpcuser"] != "" {
			out = append(out, login{dir, url, conf["rpcuser"], conf["rpcpassword"]})
		}
	}
	return out
}

func (n *Node) use(l login) {
	n.mu.Lock()
	n.URL, n.User, n.Pass = l.url, l.user, l.pass
	n.mu.Unlock()
}

// detect finds the running nodes and uses the one that knows the most blocks (the first folder wins a
// tie). Two nodes can run on one computer, for example a mining node and the wallet app's own; a folder
// whose password does not fit the node on that port is skipped.
func (n *Node) detect() error {
	if n.fixed {
		return nil
	}
	n.mu.Lock()
	old := login{"", n.URL, n.User, n.Pass}
	n.mu.Unlock()
	last, best, found := errNoNode, -1, login{}
	for _, l := range n.logins() {
		n.use(l)
		var info struct {
			Blocks int
			Pruned bool
		}
		if err := n.callOnce("getblockchaininfo", nil, &info); err != nil {
			last = err
		} else if info.Pruned {
			last = errors.New("the node in " + l.dir + " does not keep all blocks (remove prune= from its quidcoin.conf)")
		} else if info.Blocks > best {
			best, found = info.Blocks, l
		}
	}
	if best < 0 {
		n.use(old)
		return last
	}
	n.use(found)
	if found.dir != n.Dir {
		n.Dir = found.dir
		log.Printf("using the node in %s (block %d)", found.dir, best)
	}
	return nil
}

func (n *Node) callOnce(method string, params []any, result any) error {
	if params == nil {
		params = []any{}
	}
	body, err := json.Marshal(map[string]any{"jsonrpc": "1.0", "id": 1, "method": method, "params": params})
	if err != nil {
		return err
	}
	n.mu.Lock()
	url, user, pass := n.URL, n.User, n.Pass
	n.mu.Unlock()
	if url == "" {
		return errNoNode
	}
	req, err := http.NewRequest("POST", url, bytes.NewReader(body))
	if err != nil {
		return err
	}
	req.SetBasicAuth(user, pass)
	req.Header.Set("Content-Type", "application/json")
	resp, err := n.client.Do(req)
	if err != nil {
		return fmt.Errorf("the node does not answer: %w", err)
	}
	defer resp.Body.Close()
	if resp.StatusCode == http.StatusUnauthorized || resp.StatusCode == http.StatusForbidden {
		return errors.New("the node refused the login")
	}
	raw, err := io.ReadAll(resp.Body)
	if err != nil {
		return err
	}
	var r struct {
		Result json.RawMessage `json:"result"`
		Error  *rpcError       `json:"error"`
	}
	if err := json.Unmarshal(raw, &r); err != nil {
		return fmt.Errorf("unexpected answer from the node (HTTP %d)", resp.StatusCode)
	}
	if r.Error != nil {
		return r.Error
	}
	return json.Unmarshal(r.Result, result)
}

// Call runs one command. If the node was restarted (new cookie), it logs in again once.
func (n *Node) Call(method string, result any, params ...any) error {
	err := n.callOnce(method, params, result)
	var re *rpcError
	if err == nil || errors.As(err, &re) {
		return err
	}
	if n.detect() != nil {
		return err
	}
	return n.callOnce(method, params, result)
}

func newNode() *Node { return &Node{client: http.Client{Timeout: 120 * time.Second}} }
