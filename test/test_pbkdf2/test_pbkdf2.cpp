// Midstate PBKDF2 yadrosi (ESP32'da ishlatiladigan xuddi shu kod) RFC vektorlari va OpenSSL'ga qarshi.
#include <unity.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "crypto.h"
#include "pbkdf2_midstate.h"

using namespace kalit;

static std::string hex(const uint8_t* p, size_t n) {
  std::string s;
  char b[3];
  for (size_t i = 0; i < n; i++) {
    snprintf(b, sizeof b, "%02x", p[i]);
    s += b;
  }
  return s;
}

static std::string run(const char* pw, const char* salt, uint32_t it, size_t nout) {
  pbkdf2ms::SwPrf prf;
  std::vector<uint8_t> out(nout);
  TEST_ASSERT_TRUE(pbkdf2ms::pbkdf2(prf, (const uint8_t*)pw, strlen(pw), (const uint8_t*)salt, strlen(salt), it,
                                    out.data(), nout));
  return hex(out.data(), nout);
}

void test_known_answers() {
  TEST_ASSERT_EQUAL_STRING("120fb6cffcf8b32c43e7225256c4f837a86548c9", run("password", "salt", 1, 20).c_str());
  TEST_ASSERT_EQUAL_STRING("ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43",
                           run("password", "salt", 2, 32).c_str());
  TEST_ASSERT_EQUAL_STRING("c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a",
                           run("password", "salt", 4096, 32).c_str());
  TEST_ASSERT_EQUAL_STRING(
      "348c89dbcbd32b2f32d814b8116e84cf2b17347ebc1800181c4e2a1fb8dd53e1c635518c7dac47e9",
      run("passwordPASSWORDpassword", "saltSALTsaltSALTsaltSALTsaltSALTsalt", 4096, 40).c_str());
}

void test_matches_reference_many_shapes() {
  const size_t pwlens[] = {0, 1, 20, 55, 56, 63, 64, 65, 100, 200};
  const size_t saltlens[] = {0, 1, 16, 51, 52, 55, 56, 60, 64, 70, 130};
  const size_t nouts[] = {1, 20, 32, 33, 64, 100};
  const uint32_t iters[] = {1, 2, 3, 17, 1000};
  uint8_t pw[200], salt[130];
  for (size_t i = 0; i < sizeof pw; i++) pw[i] = (uint8_t)(i * 7 + 3);
  for (size_t i = 0; i < sizeof salt; i++) salt[i] = (uint8_t)(i * 13 + 5);
  for (size_t pl : pwlens)
    for (size_t sl : saltlens)
      for (size_t no : nouts)
        for (uint32_t it : iters) {
          if (it == 1000 && (sl % 2)) continue;  // sinov vaqtini cheklash
          uint8_t a[100], b[100];
          pbkdf2ms::SwPrf prf;
          TEST_ASSERT_TRUE(pbkdf2ms::pbkdf2(prf, pw, pl, salt, sl, it, a, no));
          TEST_ASSERT_TRUE(crypto::pbkdf2_sha256(pw, pl, salt, sl, it, b, no));
          TEST_ASSERT_EQUAL_MEMORY(b, a, no);
        }
}

void test_vault_shape_and_production_iterations() {
  // vault.cpp: 16 bayt salt, 32 bayt chiqish.
  const uint8_t salt[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
  const char* pw = "correct horse battery";
  uint8_t a[32], b[32];
  pbkdf2ms::SwPrf prf;
  TEST_ASSERT_TRUE(pbkdf2ms::pbkdf2(prf, (const uint8_t*)pw, strlen(pw), salt, 16, KALIT_KDF_ITER, a, 32));
  TEST_ASSERT_TRUE(crypto::pbkdf2_sha256((const uint8_t*)pw, strlen(pw), salt, 16, KALIT_KDF_ITER, b, 32));
  TEST_ASSERT_EQUAL_MEMORY(b, a, 32);
  // Ishlab chiqarish qiymati (100000) ham bir marta
  pbkdf2ms::SwPrf prf2;
  TEST_ASSERT_TRUE(pbkdf2ms::pbkdf2(prf2, (const uint8_t*)pw, strlen(pw), salt, 16, 100000, a, 32));
  TEST_ASSERT_TRUE(crypto::pbkdf2_sha256((const uint8_t*)pw, strlen(pw), salt, 16, 100000, b, 32));
  TEST_ASSERT_EQUAL_MEMORY(b, a, 32);
}

void test_rejects_bad_args() {
  pbkdf2ms::SwPrf prf;
  uint8_t o[32];
  TEST_ASSERT_FALSE(pbkdf2ms::pbkdf2(prf, (const uint8_t*)"p", 1, (const uint8_t*)"s", 1, 0, o, 32));
  TEST_ASSERT_FALSE(pbkdf2ms::pbkdf2(prf, (const uint8_t*)"p", 1, (const uint8_t*)"s", 1, 1, o, 0));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_known_answers);
  RUN_TEST(test_matches_reference_many_shapes);
  RUN_TEST(test_vault_shape_and_production_iterations);
  RUN_TEST(test_rejects_bad_args);
  return UNITY_END();
}
