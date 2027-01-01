// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

package main

import (
	"net/http"
	"net/http/httptest"
	"testing"
	"time"
)

func TestVisitor(t *testing.T) {
	for in, want := range map[string]string{"": "", "1.2.3.4": "1.2.3.4", "9.9.9.9, 1.2.3.4": "1.2.3.4", "::ffff:1.2.3.4": "1.2.3.4", "2001:db8::1": "2001:db8::/64", "x": "unknown"} {
		r := httptest.NewRequest("GET", "/", nil)
		if in != "" {
			r.Header.Set("X-Forwarded-For", in)
		}
		if got := visitor(r); got != want {
			t.Errorf("%q: %q, want %q", in, got, want)
		}
	}
}

func TestLimits(t *testing.T) {
	s := &server{x: newIndex(newNode()), own: newPool(), public: newPool()}
	h := s.handler()
	ask := func(ip string) int {
		r := httptest.NewRequest("GET", "/api/info", nil)
		if ip != "" {
			r.Header.Set("X-Forwarded-For", ip)
		}
		w := httptest.NewRecorder()
		h.ServeHTTP(w, r)
		return w.Code
	}
	for range 150 {
		ask("1.1.1.1")
	}
	if c := ask("1.1.1.1"); c != 200 {
		t.Fatal("refused too early", c)
	}
	for range 200 {
		ask("1.1.1.1")
	}
	if c := ask("1.1.1.1"); c != http.StatusTooManyRequests {
		t.Fatal("not limited", c)
	}
	if ask("2.2.2.2") != 200 || ask("") != 200 {
		t.Fatal("others must not be limited")
	}
	for range 300 {
		if ask("") != 200 {
			t.Fatal("the owner must not be limited")
		}
	}
	now := time.Now()
	var v visitors
	for v.allow("a", 5, now) {
	}
	if v.allow("a", 1, now) || !v.allow("a", 5, now.Add(3*time.Second)) {
		t.Fatal("refill is wrong")
	}
	for i := range maxKnown + 10 {
		v.allow(time.Duration(i).String(), 1, now)
	}
	if len(v.m) > maxKnown || v.allow("new", 1, now) || !v.allow("new", 1, now.Add(5*time.Minute)) {
		t.Fatal("the table must stay small and empty itself")
	}
}
