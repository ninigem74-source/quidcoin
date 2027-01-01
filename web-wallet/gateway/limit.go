// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

package main

import (
	"net/http"
	"net/netip"
	"strings"
	"sync"
	"time"
)

// pool limits the requests handled at the same time. Visitors have their own, so they can't block the owner.
type pool struct{ light, heavy chan struct{} }

func newPool() pool { return pool{make(chan struct{}, 16), make(chan struct{}, 4)} }

// visitor returns who asks, when a web server or relay in front says so, and "" for the owner's own computer.
// The last entry is the one the server in front wrote itself.
func visitor(r *http.Request) string {
	f := r.Header.Values("X-Forwarded-For")
	if len(f) == 0 {
		return ""
	}
	all := strings.Split(f[len(f)-1], ",")
	a, err := netip.ParseAddr(strings.TrimSpace(all[len(all)-1]))
	if err != nil {
		return "unknown"
	}
	a = a.Unmap()
	if a.Is6() { // one home has a whole /64
		p, _ := a.WithZone("").Prefix(64)
		return p.String()
	}
	return a.String()
}

const (
	burst     = 200.0 // requests at once
	perSecond = 2.0   // and then this many
	maxKnown  = 20000
)

type bucket struct {
	left float64
	last time.Time
}

// visitors counts the requests of each visitor, in memory only.
type visitors struct {
	mu sync.Mutex
	m  map[string]*bucket
}

func (v *visitors) allow(who string, cost float64, now time.Time) bool {
	v.mu.Lock()
	defer v.mu.Unlock()
	if v.m == nil {
		v.m = map[string]*bucket{}
	}
	b := v.m[who]
	if b == nil {
		if len(v.m) >= maxKnown {
			for k, o := range v.m {
				if now.Sub(o.last).Seconds()*perSecond >= burst {
					delete(v.m, k) // full again: nothing to remember
				}
			}
			if len(v.m) >= maxKnown {
				return false
			}
		}
		b = &bucket{burst, now}
		v.m[who] = b
	}
	b.left = min(burst, b.left+now.Sub(b.last).Seconds()*perSecond)
	b.last = now
	if b.left < cost {
		return false
	}
	b.left -= cost
	return true
}
