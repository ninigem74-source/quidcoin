// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

package main

import (
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"errors"
)

type Hash [32]byte

func (h Hash) String() string {
	var r Hash
	for i := range h {
		r[i] = h[31-i]
	}
	return hex.EncodeToString(r[:])
}

func parseHash(s string) (h Hash, ok bool) {
	b, err := hex.DecodeString(s)
	if err != nil || len(b) != 32 {
		return h, false
	}
	for i := range h {
		h[i] = b[31-i]
	}
	return h, true
}

func dsha(b []byte) Hash {
	a := sha256.Sum256(b)
	return sha256.Sum256(a[:])
}

type OutPoint struct {
	Tx Hash
	N  uint32
}

type TxOut struct {
	Value  int64
	Script []byte
}

type Tx struct {
	ID       Hash
	In       []OutPoint
	Out      []TxOut
	Coinbase bool
	Stripped []byte // serialization without signatures: its double SHA-256 is the txid
}

var errShort = errors.New("bad transaction data")

type reader struct {
	b   []byte
	pos int
}

func (r *reader) take(n uint64) []byte {
	if n > uint64(len(r.b)-r.pos) {
		panic(errShort)
	}
	s := r.b[r.pos : r.pos+int(n)]
	r.pos += int(n)
	return s
}
func (r *reader) u32() uint32 { return binary.LittleEndian.Uint32(r.take(4)) }
func (r *reader) varint() uint64 {
	switch c := r.take(1)[0]; c {
	case 0xfd:
		return uint64(binary.LittleEndian.Uint16(r.take(2)))
	case 0xfe:
		return uint64(r.u32())
	case 0xff:
		return binary.LittleEndian.Uint64(r.take(8))
	default:
		return uint64(c)
	}
}

func (r *reader) tx() *Tx {
	t := &Tx{}
	var s bytes.Buffer
	s.Write(r.take(4))
	segwit := len(r.b)-r.pos >= 2 && r.b[r.pos] == 0 && r.b[r.pos+1] == 1
	if segwit {
		r.pos += 2
	}
	start := r.pos
	nin := r.varint()
	for i := uint64(0); i < nin; i++ {
		var op OutPoint
		copy(op.Tx[:], r.take(32))
		op.N = r.u32()
		r.take(r.varint())
		r.take(4)
		t.In = append(t.In, op)
	}
	nout := r.varint()
	for i := uint64(0); i < nout; i++ {
		v := int64(binary.LittleEndian.Uint64(r.take(8)))
		t.Out = append(t.Out, TxOut{v, bytes.Clone(r.take(r.varint()))})
	}
	s.Write(r.b[start:r.pos])
	if segwit {
		for i := uint64(0); i < nin; i++ {
			for k := r.varint(); k > 0; k-- {
				r.take(r.varint())
			}
		}
	}
	s.Write(r.take(4))
	t.Stripped = s.Bytes()
	t.ID = dsha(t.Stripped)
	t.Coinbase = len(t.In) == 1 && t.In[0].N == 0xffffffff && t.In[0].Tx == Hash{}
	return t
}

func guard(err *error) {
	if p := recover(); p != nil {
		if e, ok := p.(error); ok && errors.Is(e, errShort) {
			*err = errShort
			return
		}
		panic(p)
	}
}

func parseTx(b []byte) (t *Tx, err error) {
	defer guard(&err)
	r := &reader{b: b}
	t = r.tx()
	if r.pos != len(b) {
		return nil, errShort
	}
	return t, nil
}

type Block struct {
	Hash, Prev Hash
	Time       uint32
	Txs        []*Tx
}

func parseBlock(b []byte) (bl *Block, err error) {
	defer guard(&err)
	r := &reader{b: b}
	head := r.take(80)
	bl = &Block{Time: binary.LittleEndian.Uint32(head[68:72])}
	copy(bl.Prev[:], head[4:36])
	for n := r.varint(); n > 0; n-- {
		bl.Txs = append(bl.Txs, r.tx())
	}
	return bl, nil
}
