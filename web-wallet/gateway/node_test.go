// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

package main

import (
	"fmt"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func fakeNode(t *testing.T, pass string, blocks int, pruned bool) string {
	s := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if _, p, _ := r.BasicAuth(); p != pass {
			w.WriteHeader(http.StatusUnauthorized)
			return
		}
		fmt.Fprintf(w, `{"result":{"chain":"main","blocks":%d,"pruned":%v},"error":null}`, blocks, pruned)
	}))
	t.Cleanup(s.Close)
	return s.URL[strings.LastIndex(s.URL, ":")+1:]
}

func folder(t *testing.T, conf, cookie string) string {
	d := t.TempDir()
	os.WriteFile(filepath.Join(d, "quidcoin.conf"), []byte(conf), 0o600)
	if cookie != "" {
		os.WriteFile(filepath.Join(d, ".cookie"), []byte("__cookie__:"+cookie), 0o600)
	}
	return d
}

func TestDetect(t *testing.T) {
	mining := fakeNode(t, "mine", 7391, false)
	miner := folder(t, "\ufeffrpcuser=me\r\nrpcpassword=mine\r\nrpcport="+mining+"\r\n", "")
	// The wallet app's node could not take the port, so its cookie does not fit the node that holds it.
	app := folder(t, "listen=1\nrpcport="+mining+"\n", "other")
	alone := folder(t, "rpcport="+fakeNode(t, "app", 7391, false), "app")
	behind := folder(t, "rpcport="+fakeNode(t, "slow", 12, false), "slow")
	pruned := folder(t, "rpcport="+fakeNode(t, "small", 9000, true), "small")
	for _, c := range []struct {
		name string
		dirs []string
		want string
	}{
		{"wallet app's cookie does not fit", []string{app, miner}, miner},
		{"two good nodes: first folder", []string{miner, alone}, miner},
		{"a node that is behind is not chosen", []string{behind, alone}, alone},
		{"a pruned node is not chosen", []string{pruned, behind}, behind},
		{"mining node stopped, wallet app runs", []string{folder(t, "rpcuser=me\nrpcpassword=old\nrpcport="+mining, ""), alone}, alone},
	} {
		n := newNode()
		n.DataDirs = c.dirs
		if err := n.detect(); err != nil || n.Dir != c.want {
			t.Errorf("%s: %v %s", c.name, err, n.Dir)
		}
	}
	n := newNode()
	n.DataDirs = []string{pruned}
	if err := n.detect(); err == nil || !strings.Contains(err.Error(), "prune") {
		t.Errorf("pruned only: %v", err)
	}
	n.DataDirs = []string{app}
	if n.detect() == nil {
		t.Error("wrong password accepted")
	}
}
