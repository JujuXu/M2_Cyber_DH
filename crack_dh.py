#!/usr/bin/env python3
# dl_bench.py — Discrete log bench comme le sketch Arduino
# Entrée : "base,mod,shared"
# Sortie : résultat brute-force + BSGS (si possible) avec timings

# python crack_dh.py --mode uno
# python crack_dh.py --mode esp32
# python crack_dh.py --max-bsgs 100000

import sys
import math
import time
import argparse

# Réglages "par défaut" pour coller à UNO / ESP32
DEFAULT_MAX_BSGS_UNO = 3000
DEFAULT_MAX_BSGS_ESP32 = 200000

def now_us() -> int:
    return time.perf_counter_ns() // 1_000  # microseconds

def modexp_u64(base: int, exp: int, mod: int) -> int:
    # Python gère déjà les entiers arbitraires, mais on garde la signature Arduino-like
    return pow(base % mod, exp, mod) if mod else 0

def brute_force(base: int, mod: int, shared: int):
    if mod == 1:
        return 0, 0
    t0 = now_us()
    cur = 1 % mod  # base^0
    if cur == shared:
        return 0, now_us() - t0
    max_iter = (mod - 1) if mod > 1 else 0
    b = base % mod
    for a in range(1, max_iter + 1):
        cur = (cur * b) % mod
        if cur == shared:
            return a, now_us() - t0
    return -1, now_us() - t0

def inv_mod(a: int, m: int):
    # Python 3.8+: pow(a, -1, m) donne l'inverse modulaire si gcd(a,m)==1
    try:
        return pow(a, -1, m)
    except ValueError:
        return None  # pas d'inverse (m composite ou a non coprime)

def bsgs(base: int, mod: int, shared: int, max_entries: int):
    if mod == 1:
        return 0, 0
    t0 = now_us()
    n = (mod - 1) if mod > 1 else 1  # upper bound de l'ordre comme dans l'Arduino
    m = int(math.ceil(math.sqrt(n)))
    if m > max_entries:
        # on imite le sketch: on refuse poliment si trop grand
        return None, 0, m, "too_large"

    # Baby steps : dictionnaire value->j
    baby = {}
    cur = 1 % mod
    for j in range(m):
        # On garde le premier j rencontré (inutile d’écraser)
        if cur not in baby:
            baby[cur] = j
        cur = (cur * (base % mod)) % mod

    # factor = (base^m)^(-1) mod mod
    base_m = modexp_u64(base, m, mod)
    inv = inv_mod(base_m, mod)
    if inv is None:
        # comportement "best-effort" comme le fallback Arduino (utile si mod non premier)
        # NB: pour de la crypto réelle, il faut travailler mod premier/sous-groupe.
        try:
            inv = pow(base, m * (mod - 2), mod)
        except Exception:
            return None, now_us() - t0, m, "no_inverse"

    gamma = shared % mod
    for i in range(m + 1):
        j = baby.get(gamma, None)
        if j is not None:
            a = i * m + j
            return a, (now_us() - t0), m, None
        gamma = (gamma * inv) % mod

    return -1, (now_us() - t0), m, None

def main():
    ap = argparse.ArgumentParser(description="Discrete log bench (Arduino-like)")
    ap.add_argument("--mode", choices=["uno", "esp32"], default="uno",
                    help="pré-configure la limite BSGS (uno=3000, esp32=200000)")
    ap.add_argument("--max-bsgs", type=int, default=None,
                    help="taille max des baby-steps (écrase --mode)")
    args = ap.parse_args()

    max_entries = DEFAULT_MAX_BSGS_UNO if args.mode == "uno" else DEFAULT_MAX_BSGS_ESP32
    if args.max_bsgs is not None:
        max_entries = args.max_bsgs

    print("\nDiscrete Log Bench (Python) — mêmes sorties que l'Arduino")
    print("Envoyez des lignes 'base,mod,shared'  (ex: 5,503,123)")
    print(f"(BSGS max entries = {max_entries})\n")

    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        if line.lower() in ("h", "help", "?"):
            print("\nExemple: 5,503,123  |  changez la limite avec --max-bsgs N\n")
            continue
        try:
            base_s, mod_s, shared_s = [x.strip() for x in line.replace(";", ",").split(",")]
            base = int(base_s)
            mod = int(mod_s)
            shared = int(shared_s)
        except Exception:
            print("Parse error. Utilisez: base,mod,shared")
            continue

        print(f"\nTest: base={base}, mod={mod}, shared={shared}")

        # Brute-force
        a_bf, t_bf = brute_force(base, mod, shared)
        if a_bf >= 0:
            print(f"Brute-force: found a={a_bf}  ({t_bf} µs)")
        else:
            print(f"Brute-force: not found  ({t_bf} µs)")

        # BSGS
        a_bsgs, t_bsgs, m, err = bsgs(base, mod, shared, max_entries)
        print(f"BSGS attempt: m={m}  (max allowed entries={max_entries})")
        if err == "too_large":
            print("Skipping BSGS: too large for this board/profile.")
        elif err == "no_inverse":
            print(f"BSGS: inverse inexistant (mod non premier ?)  ({t_bsgs} µs)")
        else:
            if a_bsgs is None:
                print("BSGS: internal error.")
            elif a_bsgs >= 0:
                print(f"BSGS: found a={a_bsgs}  ({t_bsgs} µs)")
            else:
                print(f"BSGS: not found  ({t_bsgs} µs)")

        print("\n--- Ready for next triplet ---")

if __name__ == "__main__":
    main()
