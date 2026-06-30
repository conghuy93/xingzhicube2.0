#!/usr/bin/env python3
"""Test toc do server: goi 2 lan cung query de thay cache hit."""
import time, requests

URL = "http://127.0.0.1:8001/slideshow/show_image"

def call(q):
    t0 = time.time()
    r = requests.post(URL, json={"query": q}, timeout=30)
    dt = (time.time() - t0) * 1000
    try:
        j = r.json()
    except Exception:
        j = r.text
    print(f"  query='{q}'  HTTP {r.status_code}  {dt:.0f}ms  -> {j}")

for q in ["orange", "orange", "dog", "dog", "apple"]:
    call(q)
