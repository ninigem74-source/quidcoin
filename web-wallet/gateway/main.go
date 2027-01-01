// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Quidcoin web wallet gateway: serves the wallet page and connects it to your own Quidcoin node.
// It never sees keys: they stay in the visitor's browser, which sends only addresses to look up and
// finished, signed transactions.
package main

import (
	_ "embed"
	"encoding/hex"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"os"
	"os/exec"
	"runtime"
	"strings"
	"time"
)

//go:embed wallet.html
var page []byte

const version = "0.4"

type server struct {
	x           *Index
	wake        chan struct{}
	own, public pool // public: visitors who come through a web server or relay in front
	visitors    visitors
	fork5555    int
}

func reply(w http.ResponseWriter, code int, v any) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(code)
	json.NewEncoder(w).Encode(v)
}

func fail(w http.ResponseWriter, code int, msg string) {
	reply(w, code, map[string]string{"error": msg})
}

func (s *server) api(heavy bool, method string, needSync bool, f http.HandlerFunc) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		// Any site may use this API (it only serves public chain data and accepts signed transactions).
		w.Header().Set("Access-Control-Allow-Origin", "*")
		if r.Method == "OPTIONS" {
			w.Header().Set("Access-Control-Allow-Headers", "Content-Type")
			w.Header().Set("Access-Control-Allow-Methods", "GET, POST")
			w.WriteHeader(http.StatusNoContent)
			return
		}
		if r.Method != method {
			fail(w, http.StatusMethodNotAllowed, "wrong method")
			return
		}
		p := s.own
		if ip := visitor(r); ip != "" {
			p = s.public
			cost := 1.0
			if heavy {
				cost = 5
			}
			if !s.visitors.allow(ip, cost, time.Now()) {
				fail(w, http.StatusTooManyRequests, "too many requests, wait a minute and try again")
				return
			}
		}
		limit := p.light
		if heavy {
			limit = p.heavy
		}
		select {
		case limit <- struct{}{}:
			defer func() { <-limit }()
		case <-time.After(5 * time.Second):
			fail(w, http.StatusTooManyRequests, "the gateway is busy, try again in a moment")
			return
		}
		if needSync {
			s.x.mu.RLock()
			ok := s.x.synced
			s.x.mu.RUnlock()
			if !ok {
				fail(w, http.StatusServiceUnavailable, "the gateway is still reading the chain, try again in a moment")
				return
			}
		}
		f(w, r)
	}
}

func body(w http.ResponseWriter, r *http.Request, max int64, v any) bool {
	if err := json.NewDecoder(http.MaxBytesReader(w, r.Body, max)).Decode(v); err != nil {
		fail(w, http.StatusBadRequest, "bad request")
		return false
	}
	return true
}

func (s *server) info(w http.ResponseWriter, r *http.Request) {
	s.x.mu.RLock()
	defer s.x.mu.RUnlock()
	o := map[string]any{"name": "quidcoin-gateway", "version": version, "chain": s.x.chain, "synced": s.x.synced,
		"height": len(s.x.blocks) - 1, "target": s.x.target}
	if n := len(s.x.blocks); n > 0 {
		o["hash"], o["time"] = s.x.blocks[n-1].hash.String(), s.x.blocks[n-1].time
	}
	if s.fork5555 > 0 { // test chains only; the wallet knows the main chain's rules itself
		o["testFork"] = s.fork5555
	}
	reply(w, 200, o)
}

func (s *server) coins(w http.ResponseWriter, r *http.Request) {
	var q struct{ Addresses []string }
	if !body(w, r, 1<<16, &q) {
		return
	}
	if len(q.Addresses) > 400 {
		fail(w, http.StatusBadRequest, "too many addresses")
		return
	}
	s.x.mu.RLock()
	hrp := s.x.hrp
	s.x.mu.RUnlock()
	seen := map[Key]bool{}
	var keys []Key
	for _, a := range q.Addresses {
		k, ok := addressKey(a, hrp)
		if !ok {
			fail(w, http.StatusBadRequest, "not a Quidcoin address of this chain")
			return
		}
		if !seen[k] {
			seen[k] = true
			keys = append(keys, k)
		}
	}
	reply(w, 200, s.x.lookup(keys))
}

func (s *server) prevtx(w http.ResponseWriter, r *http.Request) {
	var q struct{ Txids []string }
	if !body(w, r, 1<<16, &q) {
		return
	}
	if len(q.Txids) > 100 {
		fail(w, http.StatusBadRequest, "too many transactions")
		return
	}
	out, size := map[string]string{}, 0
	for _, id := range q.Txids {
		h, ok := parseHash(id)
		if !ok {
			fail(w, http.StatusBadRequest, "bad transaction id")
			return
		}
		b, err := s.x.stripped(h)
		if err != nil {
			fail(w, http.StatusNotFound, "transaction "+id+": "+err.Error())
			return
		}
		if size += len(b); size > 8<<20 {
			break // the wallet asks again for the rest
		}
		out[id] = hex.EncodeToString(b)
	}
	reply(w, 200, map[string]any{"txs": out})
}

func (s *server) send(w http.ResponseWriter, r *http.Request) {
	var q struct{ Hex string }
	if !body(w, r, 9<<20, &q) {
		return
	}
	var txid string
	if err := s.x.node.Call("sendrawtransaction", &txid, q.Hex); err != nil {
		var re *rpcError
		if errors.As(err, &re) {
			fail(w, http.StatusUnprocessableEntity, re.Message)
		} else {
			log.Print(err)
			fail(w, http.StatusBadGateway, "the gateway's node does not answer")
		}
		return
	}
	select {
	case s.wake <- struct{}{}:
	default:
	}
	reply(w, 200, map[string]string{"txid": txid})
}

func (s *server) stamp(w http.ResponseWriter, r *http.Request) {
	b, err := hex.DecodeString(strings.TrimPrefix(r.URL.Path, "/api/stamp/"))
	if err != nil || len(b) != 32 {
		fail(w, http.StatusBadRequest, "a fingerprint has 64 characters (0-9, a-f)")
		return
	}
	reply(w, 200, map[string]any{"stamps": s.x.findStamp(Hash(b))})
}

func (s *server) home(w http.ResponseWriter, r *http.Request) {
	if r.URL.Path != "/" {
		http.NotFound(w, r)
		return
	}
	h := w.Header()
	h.Set("Content-Type", "text/html; charset=utf-8")
	h.Set("Cache-Control", "no-cache")
	h.Set("X-Frame-Options", "DENY")
	h.Set("X-Content-Type-Options", "nosniff")
	h.Set("Referrer-Policy", "no-referrer")
	w.Write(page)
}

func (s *server) handler() http.Handler {
	m := http.NewServeMux()
	m.HandleFunc("/", s.home)
	m.HandleFunc("/api/info", s.api(false, "GET", false, s.info))
	m.HandleFunc("/api/coins", s.api(false, "POST", true, s.coins))
	m.HandleFunc("/api/prevtx", s.api(true, "POST", true, s.prevtx))
	m.HandleFunc("/api/send", s.api(true, "POST", true, s.send))
	m.HandleFunc("/api/stamp/", s.api(false, "GET", true, s.stamp))
	return m
}

func openBrowser(url string) {
	switch runtime.GOOS {
	case "windows":
		exec.Command("rundll32", "url.dll,FileProtocolHandler", url).Start()
	case "darwin":
		exec.Command("open", url).Start()
	}
}

func ours(url string) bool {
	c := http.Client{Timeout: 3 * time.Second}
	r, err := c.Get(url + "api/info")
	if err != nil {
		return false
	}
	defer r.Body.Close()
	b, _ := io.ReadAll(io.LimitReader(r.Body, 4096))
	return strings.Contains(string(b), "quidcoin-gateway")
}

func main() {
	listen := flag.String("listen", "127.0.0.1:27390", "address and port for the wallet page")
	datadir := flag.String("datadir", "", "the node's data folder (default: look in the usual places)")
	rpc := flag.String("rpc", "", "node command address, for example http://127.0.0.1:27332/ (with -rpcuser and -rpcpassword)")
	user := flag.String("rpcuser", "", "node command user")
	pass := flag.String("rpcpassword", "", "node command password")
	port := flag.String("rpcport", "", "node command port (default: from quidcoin.conf, else 27332)")
	noBrowser := flag.Bool("nobrowser", false, "do not open the browser")
	testFork := flag.Int("testfork5555", 0, "test chains only: height of the block-5555 rules")
	flag.Parse()
	log.SetFlags(log.Ltime)

	url := "http://" + *listen + "/"
	fmt.Println("Quidcoin web wallet gateway " + version)
	l, err := net.Listen("tcp", *listen)
	if err != nil {
		if ours(url) {
			fmt.Println("It is already running. Opening " + url)
			if !*noBrowser {
				openBrowser(url)
				time.Sleep(3 * time.Second)
			}
			return
		}
		fmt.Println("Cannot start on " + *listen + ": " + err.Error())
		time.Sleep(15 * time.Second)
		os.Exit(1)
	}

	n := newNode()
	n.Port = *port
	n.DataDirs = defaultDataDirs()
	if *datadir != "" {
		n.DataDirs = []string{*datadir}
	}
	if *rpc != "" {
		n.URL, n.User, n.Pass, n.fixed = *rpc, *user, *pass, true
	}
	if err := n.detect(); err != nil {
		fmt.Println("Your Quidcoin node is not running yet (" + err.Error() + ").")
		fmt.Println("Start your node or the Quidcoin Wallet; this window will find it by itself.")
	}
	s := &server{x: newIndex(n), wake: make(chan struct{}, 1), own: newPool(), public: newPool(), fork5555: *testFork}
	go s.x.run(3*time.Second, s.wake)

	fmt.Println("Wallet page: " + url)
	fmt.Println("Keep this window open while you use the wallet. Close it to stop.")
	if !*noBrowser {
		openBrowser(url)
	}
	hs := &http.Server{Handler: s.handler(), ReadHeaderTimeout: 10 * time.Second, ReadTimeout: 60 * time.Second, WriteTimeout: 150 * time.Second, IdleTimeout: 60 * time.Second}
	log.Fatal(hs.Serve(l))
}
