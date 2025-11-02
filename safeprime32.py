#!/usr/bin/env python3
# safeprime_auto.py
# 1) Affiche p, q, g_q, g_full + vérifs
# 2) Sélectionne automatiquement une base + un exposant et calcule shared = pow(base, exp, p)
#
# Exemples:
#   python safeprime_auto.py 5
#   python safeprime_auto.py 5 --seed 42
#   python safeprime_auto.py 5 --mode g_full
#   python safeprime_auto.py 5 --mode g_full2 --exp 4000

import random
from argparse import ArgumentParser

MAX32 = (1 << 32) - 1

def is_probable_prime(n: int) -> bool:
    if n < 2:
        return False
    small = [2,3,5,7,11,13,17,19,23,29]
    for p in small:
        if n == p:
            return True
        if n % p == 0:
            return False
    d = n - 1; s = 0
    while d % 2 == 0:
        d //= 2; s += 1
    def mr(a: int) -> bool:
        x = pow(a % n, d, n)
        if x in (1, n-1): return True
        for _ in range(s-1):
            x = (x * x) % n
            if x == n-1: return True
        return False
    for a in (2,7,61):
        if a % n == 0: return True
        if not mr(a): return False
    return True

def find_safe_prime_by_digits(digits: int, seed: int | None = None, max_tries: int = 1_000_000):
    if digits < 1 or digits > 10:
        raise ValueError("digits doit être entre 1 et 10 (≤32 bits).")
    lo = 10**(digits - 1)
    hi = min(10**digits - 1, MAX32)
    rng = random.SystemRandom() if seed is None else random.Random(seed)
    q_lo = max(2, lo // 2)
    q_hi = (hi - 1) // 2
    if q_lo > q_hi:
        raise ValueError("Aucun q possible pour ce nombre de digits.")
    for _ in range(max_tries):
        q = rng.randrange(q_lo | 1, q_hi + 1, 2)
        if not is_probable_prime(q): continue
        p = 2*q + 1
        if p < lo or p > hi: continue
        if is_probable_prime(p): return p, q
    raise RuntimeError("Échec: aucun premier sûr trouvé.")

def generator_of_order_q(p: int, q: int) -> int:
    rng = random.SystemRandom()
    while True:
        h = rng.randrange(2, p-1)
        g = pow(h, 2, p)   # dans QR(p), ordre q sauf si =1
        if g != 1: return g

def primitive_root_full_group(p: int, q: int) -> int:
    rng = random.SystemRandom()
    while True:
        g = rng.randrange(2, p-1)
        if pow(g, 2, p) != 1 and pow(g, q, p) != 1:
            return g

def main():
    ap = ArgumentParser(description="Safe prime + générateurs + pow(base,exp,p) AUTOsélection")
    ap.add_argument("digits", type=int, help="Nombre de chiffres pour p (1..10)")
    ap.add_argument("--seed", type=int, default=None, help="Graine RNG (optionnel)")
    ap.add_argument("--mode", choices=["g_q","g_full","g_full2"], default="g_q",
                    help="Choix automatique de la base (défaut: g_q)")
    ap.add_argument("--exp", type=int, default=None,
                    help="Exposant à utiliser (sinon choisi automatiquement selon le mode)")
    args = ap.parse_args()

    # 1) Safe prime + générateurs + vérifs
    p, q = find_safe_prime_by_digits(args.digits, seed=args.seed)
    g_q = generator_of_order_q(p, q)          # ordre q
    g_full = primitive_root_full_group(p, q)  # ordre 2q

    print(f"Safe prime trouvé (digits={args.digits})")
    print(f"p = {p}")
    print(f"q = {q}   (vérif: p = 2*q + 1 -> {2*q+1 == p})\n")

    print("Générateurs utiles :")
    print(f"- g_q   (ordre q)       = {g_q}")
    print(f"- g_full(ordre 2q)      = {g_full}\n")

    print("Vérifications :")
    print(f"g_q^q % p == 1 ?      {pow(g_q, q, p) == 1}")
    print(f"g_q^2 % p == 1 ?      {pow(g_q, 2, p) == 1}   (doit être False)")
    print(f"g_full^q % p == 1 ?   {pow(g_full, q, p) == 1} (doit être False)")
    print(f"g_full^2 % p == 1 ?   {pow(g_full, 2, p) == 1} (doit être False)")

    # 2) Sélection auto base + exposant + pow()
    rng = random.SystemRandom() if args.seed is None else random.Random(args.seed)
    if args.mode == "g_q":
        base = g_q
        order = q
        exp = args.exp if args.exp is not None else rng.randrange(1, q)  # [1..q-1]
    elif args.mode == "g_full":
        base = g_full
        order = 2*q
        exp = args.exp if args.exp is not None else rng.randrange(1, 2*q)  # [1..2q-1]
    else:  # g_full2 => sous-groupe (ordre q)
        base = pow(g_full, 2, p)
        order = q
        exp = args.exp if args.exp is not None else rng.randrange(1, q)  # [1..q-1]

    shared = pow(base, exp, p)

    print("\nSélection automatique & résultat :")
    print(f"mod = {p}")
    print(f"base = {base}   (ordre attendu = {order})")
    print(f"exp  = {exp}")
    print(f"shared = pow(base, exp, p) = {shared}")

if __name__ == "__main__":
    main()
