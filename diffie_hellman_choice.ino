/*
 * Benchmark modExp(base, exp, mod) via Serial: "base,exp,mod"
 * Compatible UNO (ATmega328P) et ESP32.
 * Mesure le temps (µs) + compte les squares & multiplies.
 * NB: Ce test évalue la PERF d'un CALCUL, pas l'échange DH (qui se ferait sur 2 devices).
 */

#include <Arduino.h>
#include <stdlib.h>

#if defined(ESP32)
  #define SERIAL_BAUD 115200
#else
  #define SERIAL_BAUD 115200
#endif

// Compteurs pour analyse de complexité
volatile unsigned long COUNT_SQUARES = 0;
volatile unsigned long COUNT_MULTS   = 0;

// Exponentiation modulaire (square-and-multiply) avec intermédiaires 64-bit
// Retourne (base^exp) % mod pour des uint32_t.
// IMPORTANT: les intermédiaires sont faits en 64-bit pour éviter overflow sur UNO.
uint32_t modExp_u64(uint32_t base, uint32_t exp, uint32_t mod) {
  if (mod == 0) return 0;
  uint64_t b = base % (uint64_t)mod;
  uint64_t res = 1;
  uint64_t m = mod;

  COUNT_SQUARES = 0;
  COUNT_MULTS   = 0;

  while (exp) {
    if (exp & 1U) {
      res = (res * b) % m;  // multiply
      COUNT_MULTS++;
    }
    exp >>= 1U;
    if (exp) {
      b = (b * b) % m;      // square
      COUNT_SQUARES++;
    }
  }
  return (uint32_t)res;
}

// Lecture d'une ligne complète depuis le moniteur série
bool readLine(String &line) {
  if (!Serial.available()) return false;
  line = Serial.readStringUntil('\n');
  line.trim();
  return (line.length() > 0);
}

// Parse "base,exp,mod" -> 3 uint32_t
bool parseTriplet(const String& line, uint32_t &base, uint32_t &exp, uint32_t &mod) {
  // Copie en c-string pour strtok
  char buf[64];
  line.substring(0, sizeof(buf)-1).toCharArray(buf, sizeof(buf));
  char *tok = strtok(buf, ",; ");
  if (!tok) return false;
  char *endp = nullptr;
  unsigned long v1 = strtoul(tok, &endp, 10);

  tok = strtok(nullptr, ",; ");
  if (!tok) return false;
  unsigned long v2 = strtoul(tok, &endp, 10);

  tok = strtok(nullptr, ",; ");
  if (!tok) return false;
  unsigned long v3 = strtoul(tok, &endp, 10);

  base = (uint32_t)v1;
  exp  = (uint32_t)v2;
  mod  = (uint32_t)v3;
  return true;
}

void printHelp() {
  Serial.println(F("\n=== modExp benchmark ==="));
  Serial.println(F("Entrez: base,exp,mod   (ex: 5,4095,2039)"));
  Serial.println(F("Commandes:"));
  Serial.println(F("  h    -> aide"));
  Serial.println(F("  q    -> (optionnel) reset soft (ESP32) / ignorer"));
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  while (!Serial) { /* attendre USB si nécessaire */ }

  printHelp();
  Serial.println();
}

void loop() {
  String line;
  if (!readLine(line)) return;

  if (line.equalsIgnoreCase("h")) { printHelp(); return; }
#if defined(ESP32)
  if (line.equalsIgnoreCase("q")) { ESP.restart(); return; }
#endif

  uint32_t base, exp, mod;
  if (!parseTriplet(line, base, exp, mod)) {
    Serial.println(F("Format invalide. Exemple: 5,4095,2039"));
    return;
  }
  if (mod == 0) {
    Serial.println(F("mod ne peut pas valoir 0."));
    return;
  }

  // Message récapitulatif (hors timing)
  Serial.print(F("\nTest: base=")); Serial.print(base);
  Serial.print(F(", exp=")); Serial.print(exp);
  Serial.print(F(", mod=")); Serial.println(mod);

  // --- Mesure du temps d'1 calcul ---
  // IMPORTANT: pas de Serial.print() pendant la mesure
  unsigned long t0 = micros();
  uint32_t out = modExp_u64(base, exp, mod);
  unsigned long t1 = micros();

  // Affichage des résultats
  Serial.print(F("Résultat: ")); Serial.println(out);
  Serial.print(F("Temps calcul: ")); Serial.print(t1 - t0); Serial.println(F(" µs"));
  Serial.print(F("Squares: ")); Serial.print(COUNT_SQUARES);
  Serial.print(F(" | Multiplies: ")); Serial.println(COUNT_MULTS);

  // Conseils de protocole
  Serial.println(F("Re-entrer un triplet ou 'h' pour aide."));
}
