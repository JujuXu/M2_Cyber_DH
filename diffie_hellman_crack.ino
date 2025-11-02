/*
  diffie_hellman_crack_fixed.ino
  Discrete log brute-force + BSGS (Arduino UNO & ESP32)
  Input via Serial: "base,mod,shared"
*/

#include <Arduino.h>
#include <stdlib.h>
#include <math.h>
#include <stdint.h>

#if defined(ESP32)
  #define SERIAL_BAUD 115200
#else
  #define SERIAL_BAUD 9600
#endif

// Limits for BSGS table size (number of baby steps)
#if defined(ESP32)
  const uint32_t MAX_BSGS_ENTRIES = 200000; // generous for ESP32 (dynamic)
#else
  const uint32_t MAX_BSGS_ENTRIES = 3000;   // safe-ish for UNO
#endif

// ---------- Hash table struct ----------
struct HashTable {
  uint32_t size;      // table size (power of two)
  uint32_t mask;
  uint32_t *keys;     // stored key = base^j % mod
  uint32_t *vals;     // stored value = j
};

// ---------- forward prototypes ----------
uint32_t modExp_u64(uint32_t base, uint32_t exp, uint32_t mod);
int32_t discrete_log_bruteforce(uint32_t base, uint32_t mod, uint32_t shared, unsigned long &time_us);
int32_t discrete_log_bsgs(uint32_t base, uint32_t mod, uint32_t shared, unsigned long &time_us);
uint32_t next_pow2(uint32_t x);
bool hashtable_init(HashTable &ht, uint32_t capacity);
void hashtable_free(HashTable &ht);
bool hashtable_put(HashTable &ht, uint32_t key, uint32_t val);
int32_t hashtable_get(HashTable &ht, uint32_t key);
int64_t egcd_inv(int64_t a, int64_t m);
uint64_t gcd64(uint64_t A, uint64_t B);
bool parseTriplet(const String &line, uint32_t &base, uint32_t &mod, uint32_t &shared);
void printHelp();

// ---------- implementation ----------

// modular exponentiation using 64-bit intermediates
uint32_t modExp_u64(uint32_t base, uint32_t exp, uint32_t mod) {
  if (mod == 0) return 0;
  uint64_t b = base % (uint64_t)mod;
  uint64_t res = 1;
  uint64_t m = mod;
  while (exp) {
    if (exp & 1U) res = (res * b) % m;
    exp >>= 1U;
    if (exp) b = (b * b) % m;
  }
  return (uint32_t)res;
}

// brute-force searching discrete log by iterative multiplication
int32_t discrete_log_bruteforce(uint32_t base, uint32_t mod, uint32_t shared, unsigned long &time_us) {
  if (mod == 1) { time_us = 0; return 0; }
  unsigned long t0 = micros();

  uint64_t cur = 1 % (uint64_t)mod; // base^0
  if ((uint32_t)cur == shared) {
    time_us = micros() - t0;
    return 0;
  }
  uint32_t maxIter = (mod > 1) ? (mod - 1) : 0;
  for (uint32_t a = 1; a <= maxIter; ++a) {
    cur = (cur * (uint64_t)base) % (uint64_t)mod;
    if ((uint32_t)cur == shared) {
      time_us = micros() - t0;
      return (int32_t)a;
    }
  }
  time_us = micros() - t0;
  return -1; // not found
}

// ---------- simple hash table helpers ----------
uint32_t next_pow2(uint32_t x) {
  if (x == 0) return 1;
  --x;
  x |= x >> 1;
  x |= x >> 2;
  x |= x >> 4;
  x |= x >> 8;
  x |= x >> 16;
  return x + 1;
}

bool hashtable_init(HashTable &ht, uint32_t capacity) {
  uint32_t tableSize = next_pow2(capacity * 2 + 1);
  ht.size = tableSize;
  ht.mask = tableSize - 1;
  if (tableSize == 0) return false;
  ht.keys = (uint32_t*) malloc(sizeof(uint32_t) * tableSize);
  ht.vals = (uint32_t*) malloc(sizeof(uint32_t) * tableSize);
  if (!ht.keys || !ht.vals) {
    if (ht.keys) free(ht.keys);
    if (ht.vals) free(ht.vals);
    ht.keys = nullptr;
    ht.vals = nullptr;
    return false;
  }
  for (uint32_t i = 0; i < tableSize; ++i) ht.keys[i] = 0xFFFFFFFFu;
  return true;
}

void hashtable_free(HashTable &ht) {
  if (ht.keys) free(ht.keys);
  if (ht.vals) free(ht.vals);
  ht.keys = nullptr; ht.vals = nullptr;
  ht.size = 0; ht.mask = 0;
}

bool hashtable_put(HashTable &ht, uint32_t key, uint32_t val) {
  uint32_t idx = (uint32_t)(key) & ht.mask;
  for (uint32_t i = 0; i < ht.size; ++i) {
    uint32_t k = ht.keys[idx];
    if (k == 0xFFFFFFFFu) {
      ht.keys[idx] = key;
      ht.vals[idx] = val;
      return true;
    }
    if (k == key) return true;
    idx = (idx + 1) & ht.mask;
  }
  return false;
}

int32_t hashtable_get(HashTable &ht, uint32_t key) {
  uint32_t idx = (uint32_t)(key) & ht.mask;
  for (uint32_t i = 0; i < ht.size; ++i) {
    uint32_t k = ht.keys[idx];
    if (k == 0xFFFFFFFFu) return -1;
    if (k == key) return (int32_t)ht.vals[idx];
    idx = (idx + 1) & ht.mask;
  }
  return -1;
}

// extended gcd modular inverse (returns inverse in [0, m-1] if gcd==1)
int64_t egcd_inv(int64_t a, int64_t m) {
  int64_t m0 = m, x0 = 0, x1 = 1;
  if (m == 1) return 0;
  while (a > 1) {
    int64_t q = a / m;
    int64_t t = m;
    m = a % m; a = t;
    t = x0; x0 = x1 - q * x0; x1 = t;
  }
  if (x1 < 0) x1 += m0;
  return x1;
}

uint64_t gcd64(uint64_t A, uint64_t B) {
  while (B) { uint64_t t = A % B; A = B; B = t; }
  return A;
}

// ---------- BSGS implementation ----------
int32_t discrete_log_bsgs(uint32_t base, uint32_t mod, uint32_t shared, unsigned long &time_us) {
  if (mod == 1) { time_us = 0; return 0; }
  unsigned long t0 = micros();

  uint32_t n = (mod > 1) ? (mod - 1) : 1;
  uint32_t m = (uint32_t)ceil(sqrt((double)n));
  if (m == 0) m = 1;

  if (m > MAX_BSGS_ENTRIES) {
    time_us = 0;
    return -2;
  }

  HashTable ht;
  if (!hashtable_init(ht, m)) {
    time_us = 0;
    return -3;
  }

  uint32_t cur = 1 % mod;
  for (uint32_t j = 0; j < m; ++j) {
    hashtable_put(ht, cur, j);
    cur = (uint32_t)((uint64_t)cur * (uint64_t)base % (uint64_t)mod);
  }

  uint32_t base_m = modExp_u64(base, m, mod);

  uint64_t g = gcd64(base_m, mod);
  uint32_t factor;
  if (g == 1) {
    int64_t inv = egcd_inv((int64_t)base_m, (int64_t)mod);
    factor = (uint32_t)inv;
  } else {
    // fallback: compute factor as base^(m*(mod-2)) mod mod as best-effort (works if mod prime)
    // watch out: exponent could overflow 32 bits; we use modExp with 32-bit exp reduced, best-effort.
    uint64_t exp = (uint64_t)m * (uint64_t)( (mod>2)? (mod - 2) : 0 );
    // reduce exponent modulo 0xFFFFFFFF to fit 32 bit for modExp; this is only best-effort if mod composite.
    uint32_t exp32 = (uint32_t)(exp & 0xFFFFFFFFu);
    factor = modExp_u64(base, exp32, mod);
  }

  uint32_t gamma = shared % mod;
  for (uint32_t i = 0; i <= m; ++i) {
    int32_t j = hashtable_get(ht, gamma);
    if (j >= 0) {
      uint32_t a = i * m + (uint32_t)j;
      hashtable_free(ht);
      time_us = micros() - t0;
      return (int32_t)a;
    }
    gamma = (uint32_t)((uint64_t)gamma * (uint64_t)factor % (uint64_t)mod);
  }

  hashtable_free(ht);
  time_us = micros() - t0;
  return -1;
}

// ---------- Serial parsing ----------
bool parseTriplet(const String &line, uint32_t &base, uint32_t &mod, uint32_t &shared) {
  char buf[96];
  line.substring(0, sizeof(buf) - 1).toCharArray(buf, sizeof(buf));
  char *tok = strtok(buf, ",; ");
  if (!tok) return false;
  unsigned long v1 = strtoul(tok, nullptr, 10);
  tok = strtok(nullptr, ",; ");
  if (!tok) return false;
  unsigned long v2 = strtoul(tok, nullptr, 10);
  tok = strtok(nullptr, ",; ");
  if (!tok) return false;
  unsigned long v3 = strtoul(tok, nullptr, 10);

  base = (uint32_t)v1;
  mod = (uint32_t)v2;
  shared = (uint32_t)v3;
  return true;
}

void printHelp() {
  Serial.println(F("\nDiscrete Log Bench (Arduino)"));
  Serial.println(F("Send a line: base,mod,shared"));
  Serial.println(F("Example: 5,503,123"));
  Serial.println(F("Outputs: brute-force result + BSGS result (if possible) and timings"));
  #if defined(ESP32)
    Serial.println(F("Note: ESP32 allows larger BSGS tables. UNO is limited."));
  #endif
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  while (!Serial) { /* wait */ }
  printHelp();
}

void loop() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  if (line.length() == 0) return;
  if (line.equalsIgnoreCase("h")) { printHelp(); return; }

  uint32_t base, mod, shared;
  if (!parseTriplet(line, base, mod, shared)) {
    Serial.println(F("Parse error. Use: base,mod,shared"));
    return;
  }

  Serial.println();
  Serial.print(F("Test: base=")); Serial.print(base);
  Serial.print(F(", mod=")); Serial.print(mod);
  Serial.print(F(", shared=")); Serial.println(shared);

  if (mod == 0) {
    Serial.println(F("mod cannot be 0."));
    return;
  }

  unsigned long t_bf;
  int32_t res_bf = discrete_log_bruteforce(base, mod, shared, t_bf);
  Serial.print(F("Brute-force: "));
  if (res_bf >= 0) {
    Serial.print(F("found a=")); Serial.print(res_bf);
    Serial.print(F("  ("));
    Serial.print(t_bf);
    Serial.println(F(" µs)"));
  } else {
    Serial.print(F("not found  "));
    Serial.print(F("(")); Serial.print(t_bf); Serial.println(F(" µs)"));
  }

  uint32_t n = (mod > 1) ? (mod - 1) : 1;
  uint32_t m = (uint32_t)ceil(sqrt((double)n));
  Serial.print(F("BSGS attempt: m=")); Serial.print(m);
  Serial.print(F("  (max allowed entries=")); Serial.print(MAX_BSGS_ENTRIES); Serial.println(F(")"));

  if (m > MAX_BSGS_ENTRIES) {
    Serial.println(F("Skipping BSGS: too large for this board."));
  } else {
    unsigned long t_bsgs;
    int32_t res_bsgs = discrete_log_bsgs(base, mod, shared, t_bsgs);
    Serial.print(F("BSGS: "));
    if (res_bsgs >= 0) {
      Serial.print(F("found a=")); Serial.print(res_bsgs);
      Serial.print(F("  ("));
      Serial.print(t_bsgs);
      Serial.println(F(" µs)"));
    } else if (res_bsgs == -2) {
      Serial.println(F("BSGS: skipped (too large)."));
    } else if (res_bsgs == -3) {
      Serial.println(F("BSGS: memory allocation failed."));
    } else {
      Serial.print(F("not found  "));
      Serial.print(F("(")); Serial.print(t_bsgs); Serial.println(F(" µs)"));
    }
  }

  Serial.println(F("\n--- Ready for next triplet ---"));
}
