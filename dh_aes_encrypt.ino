// Requires: Arduino Crypto Library (RWeatherley) installed
// Files used: ChaChaPoly.h, SHA256.h
#include <ChaChaPoly.h>
#include <SHA256.h>

#define SERIAL_BAUD 115200
#define MAX_PLAINTEXT 256
#define NONCE_SIZE 12   // ChaChaPoly supports 64 or 96 bit IV; we use 96-bit (12 bytes)
#define TAG_SIZE 16     // Poly1305 tag size

// ---- Helpers ------------------------------------------------
bool hexCharToByte(char c, uint8_t &out) {
  if (c >= '0' && c <= '9') { out = c - '0'; return true; }
  if (c >= 'a' && c <= 'f') { out = 10 + c - 'a'; return true; }
  if (c >= 'A' && c <= 'F') { out = 10 + c - 'A'; return true; }
  return false;
}

size_t hexToBytes(const String &hex, uint8_t *buf, size_t bufMax) {
  size_t len = hex.length();
  size_t bytes = len / 2;
  if (bytes > bufMax) bytes = bufMax;
  for (size_t i = 0; i < bytes; ++i) {
    uint8_t hi, lo;
    if (!hexCharToByte(hex[2*i], hi) || !hexCharToByte(hex[2*i+1], lo)) return 0;
    buf[i] = (hi << 4) | lo;
  }
  return bytes;
}

String bytesToHex(const uint8_t *data, size_t len) {
  const char *hex = "0123456789abcdef";
  String s;
  s.reserve(len * 2 + 1);
  for (size_t i = 0; i < len; ++i) {
    s += hex[(data[i] >> 4) & 0xF];
    s += hex[data[i] & 0xF];
  }
  return s;
}

// ---- Globals ------------------------------------------------
ChaChaPoly cipher;
SHA256 hasher;

uint8_t key[32]; // 256-bit key for ChaChaPoly
uint8_t nonce[NONCE_SIZE];
uint8_t tag[TAG_SIZE];

void setup() {
  Serial.begin(SERIAL_BAUD);
  while (!Serial) { delay(5); } // wait for Serial on some boards
  Serial.println();
  Serial.println(F("[ready] Send shared key (hex or text) followed by newline."));
}

void loop() {
  // Wait for a line on Serial
  if (!Serial.available()) { delay(10); return; }

  String line = Serial.readStringUntil('\n');
  line.trim();
  if (line.length() == 0) return;

  Serial.println();
  Serial.print(F("Received input: "));
  Serial.println(line);

  // Try parse hex (expecting 64 hex chars -> 32 bytes)
  bool ok = false;
  size_t got = 0;
  if (line.length() >= 2 && (line.length() % 2 == 0)) {
    got = hexToBytes(line, key, sizeof(key));
    if (got == sizeof(key)) ok = true;
  }

  if (!ok) {
    // Derive 32-byte key by SHA256 of the input (useful if user sent ascii secret)
    hasher.reset();
    hasher.update((const uint8_t *)line.c_str(), line.length());
    hasher.finalize(key, sizeof(key));
    Serial.println(F("Input not 32-byte-hex; derived 32-byte key = SHA256(input)."));
  } else {
    Serial.println(F("Parsed 32-byte key from hex input."));
  }
  Serial.print(F("Key (hex): "));
  Serial.println(bytesToHex(key, sizeof(key)));

  // Prepare plaintext (replace this string if you want)
  const char *plaintext = "Hello from Arduino - test message!";
  size_t pt_len = strlen(plaintext);
  if (pt_len > MAX_PLAINTEXT) pt_len = MAX_PLAINTEXT;

  // Buffers
  uint8_t pt_buf[MAX_PLAINTEXT];
  uint8_t ct_buf[MAX_PLAINTEXT];
  uint8_t dec_buf[MAX_PLAINTEXT];
  memcpy(pt_buf, plaintext, pt_len);

  // Create a nonce from micros() + some pattern (for demo only)
  uint32_t t = micros();
  for (uint8_t i = 0; i < NONCE_SIZE; ++i) {
    nonce[i] = (uint8_t)((t >> (8 * (i % 4))) & 0xFF) ^ (uint8_t)i;
  }

  // TIMING measurements (use unsigned long for micros)
  unsigned long t_start, t_end;
  unsigned long t_keysetup, t_ivsetup, t_encrypt, t_tag, t_decrypt, t_check, t_tot, t_tot_enc, t_tot_dec;

  // --- Key setup
  t_start = micros();
  bool setk = cipher.setKey(key, sizeof(key));
  t_end = micros();
  t_keysetup = t_end - t_start;
  if (!setk) {
    Serial.println(F("Error: setKey failed."));
    return;
  }

  // --- IV / nonce setup
  t_start = micros();
  bool setiv = cipher.setIV(nonce, NONCE_SIZE);
  t_end = micros();
  t_ivsetup = t_end - t_start;
  if (!setiv) {
    Serial.println(F("Error: setIV failed."));
    return;
  }

  // Optional: add AAD (additional authenticated data)
  // cipher.addAuthData(...);

  // --- Encryption
  t_start = micros();
  cipher.encrypt(ct_buf, pt_buf, pt_len);
  t_end = micros();
  t_encrypt = t_end - t_start;

  // --- Compute Tag
  t_start = micros();
  cipher.computeTag(tag, TAG_SIZE);
  t_end = micros();
  t_tag = t_end - t_start;

  // Output ciphertext + tag
  Serial.print(F("Nonce (hex): "));
  Serial.println(bytesToHex(nonce, NONCE_SIZE));
  Serial.print(F("Ciphertext (hex): "));
  Serial.println(bytesToHex(ct_buf, pt_len));
  Serial.print(F("Tag (hex): "));
  Serial.println(bytesToHex(tag, TAG_SIZE));

  // For decryption, re-init (safe practice)
  // Note: we measure decryption times similarly
  t_start = micros();
  bool setk2 = cipher.setKey(key, sizeof(key)); // re-set key
  t_end = micros();
  unsigned long t_keysetup2 = t_end - t_start; // (we can report it too)
  (void)t_keysetup2;

  t_start = micros();
  bool setiv2 = cipher.setIV(nonce, NONCE_SIZE);
  t_end = micros();
  unsigned long t_ivsetup2 = t_end - t_start;
  (void)t_ivsetup2;

  // --- Decrypt
  t_start = micros();
  cipher.decrypt(dec_buf, ct_buf, pt_len);
  t_end = micros();
  t_decrypt = t_end - t_start;

  // --- Check Tag
  t_start = micros();
  bool okTag = cipher.checkTag(tag, TAG_SIZE);
  t_end = micros();
  t_check = t_end - t_start;

  t_tot = t_keysetup + t_ivsetup + t_encrypt + t_tag + t_decrypt + t_check;
  t_tot_enc = t_keysetup + t_ivsetup + t_encrypt + t_tag;
  t_tot_dec = t_keysetup + t_ivsetup + t_decrypt + t_check;

  // Print timings
  Serial.println();
  Serial.println(F("---- Timing (microseconds) ----"));
  Serial.print(F("Key setup: ")); Serial.println(t_keysetup);
  Serial.print(F("IV setup:  ")); Serial.println(t_ivsetup);
  Serial.print(F("Encrypt:   ")); Serial.println(t_encrypt);
  Serial.print(F("ComputeTag:")); Serial.println(t_tag);
  Serial.print(F("Decrypt:   ")); Serial.println(t_decrypt);
  Serial.print(F("CheckTag:  ")); Serial.println(t_check);
  Serial.println("");
  Serial.print(F("Encrypt tot:  ")); Serial.println(t_tot_enc);
  Serial.print(F("Decrypt tot:  ")); Serial.println(t_tot_dec);
  Serial.print(F("Total time:  ")); Serial.println(t_tot);
  Serial.println(F("-------------------------------"));

  // Print decrypted plaintext (NUL-terminate)
  dec_buf[pt_len] = 0;
  Serial.print(F("Decrypted text: "));
  Serial.println((char*)dec_buf);
  Serial.print(F("Tag valid? "));
  Serial.println(okTag ? F("YES") : F("NO"));

  Serial.println();
  Serial.println(F("Send another key/text or reset device."));
  // loop back for next input
}
