#!/usr/bin/env python3
# dl_parallel.py
# Lance en parallèle : brute-force et BSGS "avancé" (prise en compte mod prime / safe-prime / factorisation)
# Conçu pour résultats <= 64 bits (pense aux limites UNO/ESP32)
#
# Usage: python dl_parallel.py
#        python dl_parallel.py --base 5 --mod 503 --shared 123 --max-bsgs 200000

import argparse
import math
import time
import sys
from multiprocessing import Process, Queue

# ----------------- helpers timing -----------------
def now_us():
    return time.perf_counter_ns() // 1_000

# ----------------- Miller-Rabin deterministic pour < 2^64 -----------------
def is_probable_prime(n: int) -> bool:
    if n < 2:
        return False
    small_primes = [2,3,5,7,11,13,17,19,23,29,31,37]
    for p in small_primes:
        if n == p:
            return True
        if n % p == 0:
            return False
    # bases déterministes pour < 2^64
    witnesses = (2, 325, 9375, 28178, 450775, 9780504, 1795265022)
    d = n - 1
    s = 0
    while d % 2 == 0:
        d //= 2
        s += 1
    def check(a):
        x = pow(a % n, d, n)
        if x == 1 or x == n - 1:
            return True
        for _ in range(s - 1):
            x = (x * x) % n
            if x == n - 1:
                return True
        return False
    for a in witnesses:
        if a % n == 0:
            return True
        if not check(a):
            return False
    return True

# ----------------- Pollard Rho factoring (64-bit friendly) -----------------
import random
def _rho_one(n):
    if n % 2 == 0:
        return 2
    if n % 3 == 0:
        return 3
    # random polynomial x^2 + c
    while True:
        x = random.randrange(2, n-1)
        y = x
        c = random.randrange(1, n-1)
        d = 1
        while d == 1:
            x = (x * x + c) % n
            y = (y * y + c) % n
            y = (y * y + c) % n
            d = math.gcd(abs(x - y), n)
            if d == n:
                break
        if d > 1 and d < n:
            return d

def factorize(n: int) -> dict:
    """Return dict prime->exp for n (best-effort; works fine for 64-bit)."""
    res = {}
    def _factor(n):
        if n == 1:
            return
        if is_probable_prime(n):
            res[n] = res.get(n, 0) + 1
            return
        d = _rho_one(n)
        if d is None:
            # fallback to trial division
            f = 2
            while f*f <= n:
                while n % f == 0:
                    res[f] = res.get(f,0) + 1
                    n //= f
                f += 1
            if n > 1:
                res[n] = res.get(n,0) + 1
            return
        _factor(d)
        _factor(n // d)
    _factor(n)
    return res

# ----------------- Brute force -----------------
def brute_force_worker(base:int, mod:int, shared:int, out_q: Queue):
    t0 = now_us()
    if mod == 1:
        out_q.put(("brute", 0, now_us()-t0))
        return
    cur = 1 % mod
    if cur == shared:
        out_q.put(("brute", 0, now_us()-t0))
        return
    b = base % mod
    max_iter = (mod - 1) if mod > 1 else 0
    for a in range(1, max_iter+1):
        cur = (cur * b) % mod
        if cur == shared:
            out_q.put(("brute", a, now_us()-t0))
            return
    out_q.put(("brute", -1, now_us()-t0))
    return

# ----------------- BSGS (basic) -----------------
def inv_mod(a, m):
    try:
        return pow(a, -1, m)
    except ValueError:
        return None

def bsgs_basic(base:int, mod:int, shared:int, max_entries:int):
    t0 = now_us()
    if mod == 1:
        return 0, now_us()-t0, 1, None
    n = (mod - 1) if mod > 1 else 1
    m = int(math.ceil(math.sqrt(n)))
    if m > max_entries:
        return None, 0, m, "too_large"
    baby = {}
    cur = 1 % mod
    b = base % mod
    for j in range(m):
        if cur not in baby:
            baby[cur] = j
        cur = (cur * b) % mod
    base_m = pow(b, m, mod)
    inv = inv_mod(base_m, mod)
    if inv is None:
        return None, now_us()-t0, m, "no_inverse"
    gamma = shared % mod
    for i in range(m+1):
        j = baby.get(gamma, None)
        if j is not None:
            a = i*m + j
            return a, now_us()-t0, m, None
        gamma = (gamma * inv) % mod
    return -1, now_us()-t0, m, None

# ----------------- Advanced BSGS worker -----------------
def compute_order_by_factor_reduction(base:int, mod:int, factorization: dict):
    """
    If we know factorization of modulus group order (e.g. mod is prime => order = mod-1),
    attempt to compute multiplicative order of base by dividing out prime factors.
    Returns order (int) or None.
    """
    order = None
    # candidate order: if mod prime -> mod-1 else use mod-1 as candidate anyway
    cand = (mod - 1) if mod > 1 else 1
    if cand <= 0:
        return None
    order = cand
    for p, e in factorization.items():
        pe = p**e
        while order % p == 0:
            if pow(base, order//p, mod) == 1:
                order //= p
            else:
                break
    return order

def bsgs_advanced_worker(base:int, mod:int, shared:int, max_entries:int, out_q: Queue):
    t_start = now_us()
    # Step 0: quick primality check
    prime = is_probable_prime(mod)
    strategy_log = []
    # Strategy A: naive BSGS on mod-1 (same as Arduino-like)
    a, t_bs, m, err = bsgs_basic(base, mod, shared, max_entries)
    strategy_log.append(("basic", a, t_bs, m, err))
    if a is not None and a != -1:
        out_q.put(("bsgs", "basic", a, t_bs, strategy_log))
        return

    # Strategy B: if mod prime, try to factor mod-1 and compute order, then BSGS on order
    if prime:
        factor = factorize(mod-1)
        strategy_log.append(("factor_mod-1", factor))
        order = compute_order_by_factor_reduction(base, mod, factor)
        if order is not None and order != mod-1:
            # attempt BSGS but limit m to sqrt(order)
            n = order
            m2 = int(math.ceil(math.sqrt(n)))
            if m2 <= max_entries:
                # baby steps up to m2, but we reuse code by treating mod unchanged but limit m
                # we implement a custom BSGS that uses order n and m2
                t0 = now_us()
                baby = {}
                cur = 1 % mod
                b = base % mod
                for j in range(m2):
                    if cur not in baby:
                        baby[cur] = j
                    cur = (cur * b) % mod
                base_m = pow(b, m2, mod)
                inv = inv_mod(base_m, mod)
                if inv is not None:
                    gamma = shared % mod
                    for i in range(m2+1):
                        j = baby.get(gamma, None)
                        if j is not None:
                            a2 = i*m2 + j
                            t_used = now_us() - t0
                            strategy_log.append(("bsgs_on_order", n, a2, t_used, m2))
                            out_q.put(("bsgs", "order", a2, t_used, strategy_log))
                            return
                        gamma = (gamma * inv) % mod
                else:
                    strategy_log.append(("order_bsgs", "no_inverse"))
            else:
                strategy_log.append(("order_bsgs", "m_too_large", m2, "max", max_entries))

    # Strategy C: try to detect safe prime p = 2q+1
    if prime:
        if (mod - 1) % 2 == 0:
            q = (mod - 1) // 2
            if is_probable_prime(q):
                # safe prime detected
                strategy_log.append(("safe_prime", q))
                # attempt BSGS in subgroup of order q: if base^2 == 1 then it's in small subgroup -> skip
                if pow(base, q, mod) != 1:
                    # compute BSGS with n = q
                    n = q
                    m3 = int(math.ceil(math.sqrt(n)))
                    if m3 <= max_entries:
                        t0 = now_us()
                        baby = {}
                        cur = 1 % mod
                        b = base % mod
                        for j in range(m3):
                            if cur not in baby:
                                baby[cur] = j
                            cur = (cur * b) % mod
                        base_m = pow(b, m3, mod)
                        inv = inv_mod(base_m, mod)
                        if inv is not None:
                            gamma = shared % mod
                            for i in range(m3+1):
                                j = baby.get(gamma, None)
                                if j is not None:
                                    a3 = i*m3 + j
                                    t_used = now_us() - t0
                                    strategy_log.append(("bsgs_on_subgroup_q", q, a3, t_used, m3))
                                    out_q.put(("bsgs", "subgroup_q", a3, t_used, strategy_log))
                                    return
                                gamma = (gamma * inv) % mod
                        else:
                            strategy_log.append(("subgroup_q", "no_inverse"))
                    else:
                        strategy_log.append(("subgroup_q", "m_too_large", m3, "max", max_entries))

    # Strategy D: try factorization of mod-1 even if mod composite (best-effort)
    # Factor mod-1 and attempt to reduce exponent as with prime case
    try:
        factor = factorize(mod-1)
        strategy_log.append(("factor_mod-1_composite", factor))
        order = compute_order_by_factor_reduction(base, mod, factor)
        if order is not None and order > 0:
            n = order
            m4 = int(math.ceil(math.sqrt(n)))
            if m4 <= max_entries:
                # try BSGS with m4
                t0 = now_us()
                baby = {}
                cur = 1 % mod
                b = base % mod
                for j in range(m4):
                    if cur not in baby:
                        baby[cur] = j
                    cur = (cur * b) % mod
                base_m = pow(b, m4, mod)
                inv = inv_mod(base_m, mod)
                if inv is not None:
                    gamma = shared % mod
                    for i in range(m4+1):
                        j = baby.get(gamma, None)
                        if j is not None:
                            a4 = i*m4 + j
                            t_used = now_us() - t0
                            strategy_log.append(("bsgs_from_composite_order", n, a4, t_used, m4))
                            out_q.put(("bsgs", "composite_order", a4, t_used, strategy_log))
                            return
                        gamma = (gamma * inv) % mod
                else:
                    strategy_log.append(("composite_order", "no_inverse"))
            else:
                strategy_log.append(("composite_order", "m_too_large", m4, "max", max_entries))
    except Exception as e:
        strategy_log.append(("factorization_failed", str(e)))

    # If everything failed, return logs and status
    total_t = now_us() - t_start
    out_q.put(("bsgs", "not_found", -1, total_t, strategy_log))
    return

# ----------------- main orchestration -----------------
def main():
    ap = argparse.ArgumentParser(description="DL benchmark parallel (brute vs bsgs advanced)")
    ap.add_argument("--base", type=int, default=None)
    ap.add_argument("--mod", type=int, default=None)
    ap.add_argument("--shared", type=int, default=None)
    ap.add_argument("--max-bsgs", type=int, default=3000,
                    help="max baby-step entries (UNO ~3000; ESP32 can be 200k)")
    args = ap.parse_args()

    if args.base is None or args.mod is None or args.shared is None:
        print("Enter triplets 'base,mod,shared' (comma separated). End with Ctrl-D (or Ctrl-Z on Windows).")
        for line in sys.stdin:
            line = line.strip()
            if not line:
                continue
            try:
                base_s, mod_s, shared_s = [x.strip() for x in line.replace(";",",").split(",")]
                base = int(base_s); mod = int(mod_s); shared = int(shared_s)
            except Exception:
                print("Parse error. Use: base,mod,shared")
                continue
            orchestrate_one(base, mod, shared, args.max_bsgs)
        return
    else:
        orchestrate_one(args.base, args.mod, args.shared, args.max_bsgs)

def orchestrate_one(base, mod, shared, max_bsgs):
    print(f"\n=== Test base={base} mod={mod} shared={shared}  (max_bsgs={max_bsgs})")
    q = Queue()
    p1 = Process(target=brute_force_worker, args=(base, mod, shared, q))
    p2 = Process(target=bsgs_advanced_worker, args=(base, mod, shared, max_bsgs, q))

    t0 = now_us()
    p1.start()
    p2.start()

    results = {}
    got = 0
    # We expect 2 messages: one from brute, one from bsgs (but be tolerant)
    while got < 2:
        try:
            msg = q.get(timeout=10)  # may raise queue.Empty on timeout
        except Exception as e:
            print("Timeout waiting for workers (they may be long). Terminating them.")
            for pr in (p1, p2):
                if pr.is_alive():
                    pr.terminate()
            break

        # msg should be a tuple like ("brute", a, t) OR ("bsgs", mode, a, t, strategy_log)
        if not isinstance(msg, (tuple, list)) or len(msg) == 0:
            print("Received unexpected message from worker:", msg)
            got += 1
            continue

        tag = msg[0]
        if tag == "brute":
            # Accept either ("brute", a, t) or ("brute", a) style
            if len(msg) >= 3:
                _, a, t = msg[0], msg[1], msg[2]
            elif len(msg) == 2:
                _, a = msg
                t = None
            else:
                a = None; t = None
            results['brute'] = {'a': a, 't': t}
            got += 1

        elif tag == "bsgs":
            # Normalize structure robustly
            # Expected: ("bsgs", mode, a, t, strategy_log)
            mode = msg[1] if len(msg) > 1 else None
            a = msg[2] if len(msg) > 2 else None
            t = msg[3] if len(msg) > 3 else None
            log = msg[4] if len(msg) > 4 else None
            results['bsgs'] = {'mode': mode, 'a': a, 't': t, 'log': log}
            got += 1

        else:
            print("Unknown tag from worker:", msg)
            got += 1

    # ensure processes stopped
    p1.join(timeout=0.1)
    p2.join(timeout=0.1)
    if p1.is_alive():
        p1.terminate()
    if p2.is_alive():
        p2.terminate()

    # pretty print results
    if 'brute' in results:
        a = results['brute']['a']
        t = results['brute']['t']
        if a is None:
            print(f"Brute-force: no result (time={t})")
        elif a >= 0:
            print(f"Brute-force: found a={a}  ({t} µs)")
        else:
            print(f"Brute-force: not found  ({t} µs)")

    if 'bsgs' in results:
        b = results['bsgs']
        mode = b.get('mode')
        a = b.get('a')
        t = b.get('t')
        log = b.get('log')
        if a is None:
            print(f"BSGS: no result (mode={mode})  (time={t})")
        elif a >= 0:
            print(f"BSGS ({mode}): found a={a}  ({t} µs)")
        else:
            print(f"BSGS ({mode}): not found  (time={t})")
        if log:
            print("Detailed BSGS log (last entries):")
            if isinstance(log, list):
                for entry in log[-8:]:
                    print("  ", entry)
            else:
                print("  ", log)

    print("=== end test ===\n")

if __name__ == "__main__":
    main()
