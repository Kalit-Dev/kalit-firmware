// Kalit benchmark (esp32bench env): pio run -e esp32bench -t upload && pio device monitor
// Har o'lchov 3 marta; min/avg ms. PBKDF2 variantlari bir-biri bilan solishtiriladi (MATCH/MISMATCH).
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <string.h>
#include "crypto.h"
#include "pbkdf2_esp32.h"

#ifndef KALIT_KDF_ITER
#define KALIT_KDF_ITER 100000
#endif

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

using namespace kalit;

static const int kRuns = 3;

template <class F>
static void bench(const char* name, int reps, F fn) {
  uint32_t mn = 0xFFFFFFFFu;
  uint64_t sum = 0;
  for (int r = 0; r < kRuns; r++) {
    const uint32_t t0 = micros();
    for (int i = 0; i < reps; i++) fn();
    const uint32_t us = (micros() - t0) / (uint32_t)reps;
    if (us < mn) mn = us;
    sum += us;
  }
  Serial.printf("%-34s min %9.3f ms  avg %9.3f ms  (x%d per run)\n", name, mn / 1000.0, (double)sum / kRuns / 1000.0,
                reps);
}

static void print_mem(const char* tag) {
  Serial.printf("[%s] heap free %u (min %u, largest block %u), loopTask stack high-water %u B, CPU %u MHz\n", tag,
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap(),
                (unsigned)uxTaskGetStackHighWaterMark(nullptr) * 4, (unsigned)getCpuFrequencyMhz());
}

static void run_all() {
  static const char* pw = "correct horse battery";
  static const uint8_t salt[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
  uint8_t a[32], b[32], c[32];

  Serial.printf("\n=== Kalit bench, KALIT_KDF_ITER=%d ===\n", (int)KALIT_KDF_ITER);
  print_mem("start");

  // Tez baho (2000 iteratsiya): har variant uchun 100k ga ekstrapolyatsiya, darhol chop etiladi.
  {
    const uint32_t kQuick = 2000;
    uint8_t q1[32], q2[32], q3[32];
    Serial.println("-- tez baho (2000 iter, x50 = 100k) --");
    Serial.println("mbedtls ...");
    uint32_t t0 = micros();
    crypto::pbkdf2_sha256_mbedtls((const uint8_t*)pw, strlen(pw), salt, 16, kQuick, q1, 32);
    Serial.printf("QUICK mbedtls : %.0f ms per 100k\n", (micros() - t0) * 50 / 1000.0);
    Serial.println("sw ...");
    t0 = micros();
    crypto::pbkdf2_sha256_sw((const uint8_t*)pw, strlen(pw), salt, 16, kQuick, q2, 32);
    Serial.printf("QUICK sw      : %.0f ms per 100k\n", (micros() - t0) * 50 / 1000.0);
    Serial.println("hw ...");
    t0 = micros();
    crypto::pbkdf2_sha256_hw((const uint8_t*)pw, strlen(pw), salt, 16, kQuick, q3, 32);
    Serial.printf("QUICK hw      : %.0f ms per 100k\n", (micros() - t0) * 50 / 1000.0);
    Serial.printf("QUICK match sw=%d hw=%d\n", memcmp(q1, q2, 32) == 0, memcmp(q1, q3, 32) == 0);
    Serial.println("-- to'liq o'lchov boshlandi (sekin bo'lishi mumkin) --");
  }

  bench("PBKDF2 mbedtls", 1, [&] {
    crypto::pbkdf2_sha256_mbedtls((const uint8_t*)pw, strlen(pw), salt, 16, KALIT_KDF_ITER, a, 32);
  });
  bench("PBKDF2 fast SW (midstate)", 1, [&] {
    crypto::pbkdf2_sha256_sw((const uint8_t*)pw, strlen(pw), salt, 16, KALIT_KDF_ITER, b, 32);
  });
  bench("PBKDF2 HW SHA (midstate)", 1, [&] {
    crypto::pbkdf2_sha256_hw((const uint8_t*)pw, strlen(pw), salt, 16, KALIT_KDF_ITER, c, 32);
  });
  Serial.println(memcmp(a, b, 32) == 0 ? "PBKDF2 MATCH (mbedtls == sw)" : "PBKDF2 MISMATCH (mbedtls != sw)");
  Serial.println(memcmp(a, c, 32) == 0 ? "PBKDF2 MATCH (mbedtls == hw)" : "PBKDF2 MISMATCH (mbedtls != hw)");
  Serial.println("Hozirgi pbkdf2_sha256() yo'li (build flag bo'yicha):");
  bench("PBKDF2 crypto::pbkdf2_sha256", 1,
        [&] { crypto::pbkdf2_sha256((const uint8_t*)pw, strlen(pw), salt, 16, KALIT_KDF_ITER, c, 32); });

  uint8_t priv[32], pub[32], out[32];
  for (int i = 0; i < 32; i++) priv[i] = (uint8_t)(i * 5 + 1);
  crypto::x25519_public(priv, pub);
  bench("X25519 scalar mult (DH)", 3, [&] { crypto::x25519(priv, pub, out); });
  bench("X25519 public key", 3, [&] { crypto::x25519_public(priv, pub); });

  bench("HKDF-ish (3x HMAC-SHA256)", 50, [&] {
    uint8_t prk[32], t1[32], t2[32];
    crypto::hmac_sha256(salt, 16, priv, 32, prk);
    uint8_t m[33];
    m[0] = 1;
    crypto::hmac_sha256(prk, 32, m, 1, t1);
    memcpy(m, t1, 32);
    m[32] = 2;
    crypto::hmac_sha256(prk, 32, m, 33, t2);
  });

  static uint8_t buf[1024], ct[1024 + 16];
  memset(buf, 0xA5, sizeof buf);
  bench("ChaCha20-Poly1305 enc 1 KiB", 20, [&] { crypto::aead_encrypt(priv, 1, nullptr, 0, buf, sizeof buf, ct, sizeof ct); });
  bench("SHA-256 1 KiB", 50, [&] { crypto::sha256(buf, sizeof buf, out); });

  print_mem("end");
  Serial.println("=== done ===");
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  run_all();
}

void loop() {
  delay(10000);
  run_all();
}
