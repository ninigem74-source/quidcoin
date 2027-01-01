// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

package main

import (
	"encoding/hex"
	"errors"
	"log"
	"sort"
	"strconv"
	"sync"
	"time"
)

// The index is a small address book of the chain, kept in memory and rebuilt from the node at every
// start: which coins each address has, and where each fingerprint was stamped. It holds public chain
// data only.

type Coin struct {
	Op       OutPoint
	Value    int64
	Key      Key
	Height   int // -1 = waiting (in the mempool)
	Coinbase bool
	SpentBy  Hash
	Spent    bool
}

type blockRec struct {
	hash    Hash
	time    uint32
	txs     []Hash
	created []*Coin
	spent   []*Coin
	stamps  []Hash
}

type stampRec struct {
	Tx     Hash
	Height int
}

type Index struct {
	node *Node
	hrp  string

	mu     sync.RWMutex
	chain  string
	target int
	synced bool
	blocks []*blockRec // by height
	coins  map[OutPoint]*Coin
	byKey  map[Key][]*Coin
	txs    map[Hash]int // confirmed transactions: height
	stamps map[Hash][]stampRec

	mem       map[Hash]*Tx
	memSpent  map[OutPoint]Hash
	memByKey  map[Key][]*Coin
	memStamps map[Hash][]Hash
}

func newIndex(n *Node) *Index {
	x := &Index{node: n}
	x.reset()
	return x
}

func (x *Index) reset() {
	x.blocks = nil
	x.coins = map[OutPoint]*Coin{}
	x.byKey = map[Key][]*Coin{}
	x.txs = map[Hash]int{}
	x.stamps = map[Hash][]stampRec{}
	x.setMempool(map[Hash]*Tx{})
}

// stampOf returns the 32-byte fingerprint of an "OP_RETURN <32 bytes>" output.
func stampOf(s []byte) (h Hash, ok bool) {
	if len(s) != 34 || s[0] != 0x6a || s[1] != 0x20 {
		return h, false
	}
	copy(h[:], s[2:])
	return h, true
}

func (x *Index) connect(b *Block) {
	h := len(x.blocks)
	rec := &blockRec{hash: b.Hash, time: b.Time}
	for _, t := range b.Txs {
		rec.txs = append(rec.txs, t.ID)
		x.txs[t.ID] = h
		if !t.Coinbase {
			for _, op := range t.In {
				if c := x.coins[op]; c != nil {
					c.Spent, c.SpentBy = true, t.ID
					rec.spent = append(rec.spent, c)
				}
			}
		}
		for i, o := range t.Out {
			if k, ok := scriptKey(o.Script); ok {
				c := &Coin{Op: OutPoint{t.ID, uint32(i)}, Value: o.Value, Key: k, Height: h, Coinbase: t.Coinbase}
				x.coins[c.Op] = c
				x.byKey[k] = append(x.byKey[k], c)
				rec.created = append(rec.created, c)
			} else if fp, ok := stampOf(o.Script); ok && !t.Coinbase {
				x.stamps[fp] = append(x.stamps[fp], stampRec{t.ID, h})
				rec.stamps = append(rec.stamps, fp)
			}
		}
	}
	x.blocks = append(x.blocks, rec)
}

func (x *Index) disconnect() {
	h := len(x.blocks) - 1
	rec := x.blocks[h]
	for _, c := range rec.spent {
		c.Spent, c.SpentBy = false, Hash{}
	}
	for i := len(rec.created) - 1; i >= 0; i-- {
		c := rec.created[i]
		delete(x.coins, c.Op)
		l := x.byKey[c.Key]
		if l = l[:len(l)-1]; len(l) == 0 { // coins are added in chain order, so the newest is last
			delete(x.byKey, c.Key)
		} else {
			x.byKey[c.Key] = l
		}
	}
	for i := len(rec.stamps) - 1; i >= 0; i-- {
		l := x.stamps[rec.stamps[i]]
		if l = l[:len(l)-1]; len(l) == 0 {
			delete(x.stamps, rec.stamps[i])
		} else {
			x.stamps[rec.stamps[i]] = l
		}
	}
	for _, id := range rec.txs {
		delete(x.txs, id)
	}
	x.blocks = x.blocks[:h]
}

func (x *Index) setMempool(m map[Hash]*Tx) {
	x.mem = m
	x.memSpent = map[OutPoint]Hash{}
	x.memByKey = map[Key][]*Coin{}
	x.memStamps = map[Hash][]Hash{}
	for id, t := range m {
		for _, op := range t.In {
			x.memSpent[op] = id
		}
		for i, o := range t.Out {
			if k, ok := scriptKey(o.Script); ok {
				x.memByKey[k] = append(x.memByKey[k], &Coin{Op: OutPoint{id, uint32(i)}, Value: o.Value, Key: k, Height: -1})
			} else if fp, ok := stampOf(o.Script); ok {
				x.memStamps[fp] = append(x.memStamps[fp], id)
			}
		}
	}
}

func (x *Index) fetchBlock(hash string) (*Block, error) {
	var raw string
	if err := x.node.Call("getblock", &raw, hash, 0); err != nil {
		return nil, err
	}
	b, err := hex.DecodeString(raw)
	if err != nil {
		return nil, err
	}
	bl, err := parseBlock(b)
	if err != nil {
		return nil, err
	}
	bl.Hash, _ = parseHash(hash)
	return bl, nil
}

// fetchRange loads blocks [from, to] with a few requests at a time.
func (x *Index) fetchRange(from, to int) ([]*Block, error) {
	out := make([]*Block, to-from+1)
	errs := make([]error, len(out))
	sem := make(chan struct{}, 4)
	var wg sync.WaitGroup
	for i := range out {
		wg.Add(1)
		sem <- struct{}{}
		go func() {
			defer func() { <-sem; wg.Done() }()
			var hash string
			if errs[i] = x.node.Call("getblockhash", &hash, from+i); errs[i] == nil {
				out[i], errs[i] = x.fetchBlock(hash)
			}
		}()
	}
	wg.Wait()
	return out, errors.Join(errs...)
}

// update brings the index up to the node's current chain and mempool.
func (x *Index) update() error {
	var info struct {
		Chain  string `json:"chain"`
		Blocks int    `json:"blocks"`
	}
	if err := x.node.Call("getblockchaininfo", &info); err != nil {
		return err
	}
	x.mu.Lock()
	if info.Chain != x.chain {
		x.reset()
		x.chain, x.synced = info.Chain, false
		x.hrp = map[string]string{"main": "qd", "regtest": "qdrt"}[info.Chain]
	}
	x.target = info.Blocks
	x.mu.Unlock()

	// Undo blocks that are no longer in the node's chain.
	for {
		h := len(x.blocks) - 1
		if h < 0 {
			break
		}
		if h <= info.Blocks {
			var hash string
			if err := x.node.Call("getblockhash", &hash, h); err != nil {
				return err
			}
			if want, _ := parseHash(hash); want == x.blocks[h].hash {
				break
			}
		}
		x.mu.Lock()
		x.disconnect()
		x.mu.Unlock()
	}
	for len(x.blocks) <= info.Blocks {
		from := len(x.blocks)
		to := min(from+199, info.Blocks)
		list, err := x.fetchRange(from, to)
		if err != nil {
			return err
		}
		x.mu.Lock()
		for _, b := range list {
			if n := len(x.blocks); n > 0 && b.Prev != x.blocks[n-1].hash {
				x.mu.Unlock()
				return nil // the chain moved while loading: the next round sorts it out
			}
			x.connect(b)
		}
		x.mu.Unlock()
		if to-from == 199 {
			log.Printf("reading the chain: block %d of %d", to, info.Blocks)
		}
	}

	var ids []string
	if err := x.node.Call("getrawmempool", &ids); err != nil {
		return err
	}
	mem := make(map[Hash]*Tx, len(ids))
	changed := len(ids) != len(x.mem)
	for _, id := range ids {
		h, _ := parseHash(id)
		if t := x.mem[h]; t != nil {
			mem[h] = t
			continue
		}
		var raw string
		if x.node.Call("getrawtransaction", &raw, id) != nil {
			continue // left the mempool meanwhile
		}
		b, _ := hex.DecodeString(raw)
		t, err := parseTx(b)
		if err != nil {
			return err
		}
		mem[h], changed = t, true
	}
	x.mu.Lock()
	if changed {
		x.setMempool(mem)
	}
	if !x.synced {
		log.Printf("ready at block %d", len(x.blocks)-1)
	}
	x.synced = true
	x.mu.Unlock()
	return nil
}

func (x *Index) run(poll time.Duration, wake <-chan struct{}) {
	last := ""
	for {
		if err := x.update(); err != nil {
			x.mu.Lock()
			x.synced = false
			x.mu.Unlock()
			if err.Error() != last {
				last = err.Error()
				log.Printf("waiting for the node: %s", last)
			}
			if err := x.node.detect(); err == nil {
				last = ""
			}
		} else {
			last = ""
		}
		select {
		case <-time.After(poll):
		case <-wake:
		}
	}
}

// ---- answers ----

type coinJSON struct {
	Txid     string `json:"txid"`
	N        uint32 `json:"n"`
	Value    string `json:"value"` // base units, as text: large amounts do not fit a JavaScript number
	Script   string `json:"script"`
	Height   int    `json:"height"`
	Coinbase bool   `json:"coinbase"`
}

type histJSON struct {
	Txid   string `json:"txid"`
	Height int    `json:"height"`
	Time   uint32 `json:"time"`
	Delta  string `json:"delta"`
}

type coinsJSON struct {
	Height    int        `json:"height"`
	Coins     []coinJSON `json:"coins"`
	MoreCoins int        `json:"moreCoins"` // coins left out because the list is too long (smallest ones)
	Total     string     `json:"total"`
	History   []histJSON `json:"history"`
	Used      []string   `json:"used"` // scripts that were ever paid
}

const maxCoins, maxHistory = 3000, 200

func (x *Index) lookup(keys []Key) coinsJSON {
	x.mu.RLock()
	defer x.mu.RUnlock()
	r := coinsJSON{Height: len(x.blocks) - 1, Coins: []coinJSON{}, History: []histJSON{}, Used: []string{}}
	var open []*Coin
	total := int64(0)
	delta := map[Hash]int64{}
	for _, k := range keys {
		all := append([]*Coin(nil), x.byKey[k]...)
		for _, c := range x.memByKey[k] {
			if _, mined := x.txs[c.Op.Tx]; !mined { // a new block may already hold it
				all = append(all, c)
			}
		}
		if len(all) > 0 {
			r.Used = append(r.Used, hex.EncodeToString(k[:]))
		}
		for _, c := range all {
			delta[c.Op.Tx] += c.Value
			if c.Spent {
				delta[c.SpentBy] -= c.Value
			} else if by, ok := x.memSpent[c.Op]; ok {
				delta[by] -= c.Value
			} else {
				open = append(open, c)
				total += c.Value
			}
		}
	}
	r.Total = strconv.FormatInt(total, 10)
	sort.Slice(open, func(i, j int) bool { return open[i].Value > open[j].Value })
	if len(open) > maxCoins {
		r.MoreCoins = len(open) - maxCoins
		open = open[:maxCoins]
	}
	for _, c := range open {
		r.Coins = append(r.Coins, coinJSON{c.Op.Tx.String(), c.Op.N, strconv.FormatInt(c.Value, 10), hex.EncodeToString(c.Key[:]), c.Height, c.Coinbase})
	}
	for id, d := range delta {
		e := histJSON{Txid: id.String(), Height: -1, Delta: strconv.FormatInt(d, 10)}
		if h, ok := x.txs[id]; ok {
			e.Height, e.Time = h, x.blocks[h].time
		}
		r.History = append(r.History, e)
	}
	order := func(h int) int {
		if h < 0 {
			return 1 << 60
		}
		return h
	}
	sort.Slice(r.History, func(i, j int) bool {
		a, b := r.History[i], r.History[j]
		if a.Height != b.Height {
			return order(a.Height) > order(b.Height)
		}
		return a.Txid < b.Txid
	})
	if len(r.History) > maxHistory {
		r.History = r.History[:maxHistory]
	}
	return r
}

type stampJSON struct {
	Txid   string `json:"txid"`
	Height int    `json:"height"`
	Time   uint32 `json:"time"`
}

func (x *Index) findStamp(fp Hash) []stampJSON {
	x.mu.RLock()
	defer x.mu.RUnlock()
	out := []stampJSON{}
	for _, s := range x.stamps[fp] {
		out = append(out, stampJSON{s.Tx.String(), s.Height, x.blocks[s.Height].time})
	}
	for _, id := range x.memStamps[fp] {
		if _, mined := x.txs[id]; mined {
			continue
		}
		out = append(out, stampJSON{id.String(), -1, 0})
	}
	return out
}

// stripped returns a transaction without its signatures; the wallet checks it against the txid.
func (x *Index) stripped(id Hash) ([]byte, error) {
	x.mu.RLock()
	t := x.mem[id]
	h, confirmed := x.txs[id]
	hash := ""
	if confirmed {
		hash = x.blocks[h].hash.String()
	}
	x.mu.RUnlock()
	if t != nil {
		return t.Stripped, nil
	}
	if !confirmed {
		return nil, errors.New("unknown transaction")
	}
	var raw string
	if err := x.node.Call("getrawtransaction", &raw, id.String(), false, hash); err != nil {
		return nil, err
	}
	b, err := hex.DecodeString(raw)
	if err != nil {
		return nil, err
	}
	if t, err = parseTx(b); err != nil {
		return nil, err
	}
	return t.Stripped, nil
}
