/*
 * Mesure de performance Diffie-Hellman simplifié
 * Pour Arduino UNO (ATmega328P)
 * Auteur : ton cuberdon préféré ❤️
 *
 * But : mesurer les temps d’exécution de chaque étape.
 */

const unsigned long p = 8863;   // Modulo premier partagé (modifiable)
unsigned long g = 3;     // Base (générateur)
unsigned long a = 6;           // Secret privé de l'appareil A
unsigned long b = 15;          // Secret privé de l'appareil B
unsigned long A, B;            // Clés publiques
unsigned long sharedA, sharedB; // Clés partagées

void setup() {
  Serial.begin(9600);
  while (!Serial);

  Serial.println(F("=== Test de performance : Diffie-Hellman simplifié ==="));
  Serial.print(F("Paramètres publics : p=")); Serial.print(p);
  Serial.print(F(", g=")); Serial.println(g);

  unsigned long start_global = micros();

  // --- Étape 1 : calcul des clés publiques ---
  unsigned long t1 = micros();
  A = modExp(g, a, p);   // A = g^a mod p
  unsigned long t2 = micros();
  B = modExp(g, b, p);   // B = g^b mod p
  unsigned long t3 = micros();

  Serial.println();
  Serial.print(F("Clé publique de A : ")); Serial.println(A);
  Serial.print(F("Clé publique de B : ")); Serial.println(B);

  Serial.println();
  Serial.print(F("Temps calcul clé publique A : "));
  Serial.print(t2 - t1);
  Serial.println(F(" µs"));
  Serial.print(F("Temps calcul clé publique B : "));
  Serial.print(t3 - t2);
  Serial.println(F(" µs"));

  // --- Étape 2 : calcul de la clé partagée ---
  unsigned long t4 = micros();
  sharedA = modExp(B, a, p);   // Clé partagée calculée par A
  unsigned long t5 = micros();
  sharedB = modExp(A, b, p);   // Clé partagée calculée par B
  unsigned long t6 = micros();

  Serial.println();
  Serial.print(F("Clé partagée A : ")); Serial.println(sharedA);
  Serial.print(F("Clé partagée B : ")); Serial.println(sharedB);

  Serial.println();
  Serial.print(F("Temps calcul clé partagée A : "));
  Serial.print(t5 - t4);
  Serial.println(F(" µs"));
  Serial.print(F("Temps calcul clé partagée B : "));
  Serial.print(t6 - t5);
  Serial.println(F(" µs"));

  // --- Étape 3 : temps global ---
  unsigned long end_global = micros();
  Serial.println();
  Serial.print(F("⏱️  Temps total d'exécution : "));
  Serial.print(end_global - start_global);
  Serial.println(F(" µs"));

  if (sharedA == sharedB)
    Serial.println(F("\n✅ Les deux côtés ont dérivé la même clé secrète !"));
  else
    Serial.println(F("\n❌ Erreur : les clés diffèrent."));
}

void loop() {}

// Fonction d’exponentiation modulaire : (base^exp) mod mod
uint32_t modExp(uint32_t base, uint32_t exp, uint32_t mod) {
  uint64_t b = base % mod;
  uint64_t res = 1;
  uint64_t m = mod;
  while (exp) {
    if (exp & 1) res = (res * b) % m;
    exp >>= 1;
    b = (b * b) % m;
  }
  return (uint32_t)res;
}

