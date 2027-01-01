// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

package main

import "strings"

// Key is the 34-byte locking script of a Vault (OP_2) or Fast (OP_3) address.
type Key [34]byte

const bech32Chars = "qpzry9x8gf2tvdw0s3jn54khce6mua7l"

func scriptKey(s []byte) (k Key, ok bool) {
	if len(s) != 34 || (s[0] != 0x52 && s[0] != 0x53) || s[1] != 0x20 {
		return k, false
	}
	copy(k[:], s)
	return k, true
}

func polymod(v []byte) uint32 {
	c := uint32(1)
	for _, x := range v {
		top := c >> 25
		c = (c&0x1ffffff)<<5 ^ uint32(x)
		for i, g := range []uint32{0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3} {
			if top>>i&1 == 1 {
				c ^= g
			}
		}
	}
	return c
}

// addressKey reads a qd1z / qd1r address (bech32m, witness version 2 or 3, 32 bytes).
func addressKey(addr, hrp string) (k Key, ok bool) {
	a := strings.ToLower(addr)
	if (a != addr && strings.ToUpper(addr) != addr) || !strings.HasPrefix(a, hrp+"1") {
		return k, false
	}
	var v []byte
	for _, c := range hrp {
		v = append(v, byte(c>>5))
	}
	v = append(v, 0)
	for _, c := range hrp {
		v = append(v, byte(c&31))
	}
	start := len(v)
	for _, c := range a[len(hrp)+1:] {
		i := strings.IndexRune(bech32Chars, c)
		if i < 0 {
			return k, false
		}
		v = append(v, byte(i))
	}
	d := v[start:]
	if len(d) != 1+52+6 || polymod(v) != 0x2bc830a3 || (d[0] != 2 && d[0] != 3) {
		return k, false
	}
	k[0], k[1] = 0x50+d[0], 0x20
	acc, bits, n := 0, 0, 2
	for _, x := range d[1:53] {
		acc = (acc<<5 | int(x)) & 0xfff
		if bits += 5; bits >= 8 {
			bits -= 8
			k[n] = byte(acc >> bits)
			n++
		}
	}
	return k, acc&(1<<bits-1) == 0
}
