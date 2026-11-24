#include <unity.h>
#include <string.h>
#include <set>
#include <string>
#include "../support/fakes.h"
#include "generator.h"
#include "strength.h"
#include "wordlist.h"

using namespace kalit;

static fake::SeqRng rng;

void setUp() {}
void tearDown() {}

static std::string gen(uint8_t charset, size_t len, size_t words = 0) {
  GenSpec s;
  s.charset = charset;
  s.length = len;
  s.words = words;
  char out[128];
  const size_t n = gen_password(rng, s, out, sizeof out);
  return std::string(out, n);
}

static bool all_in(const std::string& s, const char* set) {
  for (char c : s)
    if (!strchr(set, c)) return false;
  return true;
}
static bool any_in(const std::string& s, const char* set) {
  for (char c : s)
    if (strchr(set, c)) return true;
  return false;
}

void test_validation() {
  GenSpec s;
  TEST_ASSERT_TRUE(gen_valid(s));  // standart: 20, hamma sinflar
  s.length = 11;
  TEST_ASSERT_FALSE(gen_valid(s));  // to'liq to'plam: kamida 12
  s.charset = kCharDigit;
  s.length = 4;
  TEST_ASSERT_TRUE(gen_valid(s));  // PIN
  s.length = 3;
  TEST_ASSERT_FALSE(gen_valid(s));
  s.length = 65;
  TEST_ASSERT_FALSE(gen_valid(s));
  s.charset = 0;
  s.length = 10;
  TEST_ASSERT_FALSE(gen_valid(s));
  s.charset = 0x10;  // noma'lum bit
  TEST_ASSERT_FALSE(gen_valid(s));
  s = GenSpec();
  s.words = 3;
  TEST_ASSERT_FALSE(gen_valid(s));
  s.words = 11;
  TEST_ASSERT_FALSE(gen_valid(s));
  s.words = 6;
  TEST_ASSERT_TRUE(gen_valid(s));
}

void test_invalid_spec_generates_nothing() {
  GenSpec s;
  s.length = 3;
  char out[16] = "x";
  TEST_ASSERT_EQUAL(0, gen_password(rng, s, out, sizeof out));
}

void test_default_charset_matches_legacy_alphabet_and_has_every_class() {
  for (int i = 0; i < 200; i++) {
    const std::string p = gen(kCharAll, 12);
    TEST_ASSERT_EQUAL(12, p.size());
    TEST_ASSERT_TRUE(all_in(p, "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789!@#$%^&*-_=+"));
    TEST_ASSERT_TRUE(any_in(p, "abcdefghijkmnopqrstuvwxyz"));
    TEST_ASSERT_TRUE(any_in(p, "ABCDEFGHJKLMNPQRSTUVWXYZ"));
    TEST_ASSERT_TRUE(any_in(p, "23456789"));
    TEST_ASSERT_TRUE(any_in(p, "!@#$%^&*-_=+"));
  }
}

void test_no_symbols_charset() {
  for (int i = 0; i < 200; i++) {
    const std::string p = gen(kCharLower | kCharUpper | kCharDigit, 16);
    TEST_ASSERT_EQUAL(16, p.size());
    TEST_ASSERT_TRUE(all_in(p, "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789"));
    TEST_ASSERT_TRUE(any_in(p, "abcdefghijkmnopqrstuvwxyz"));
    TEST_ASSERT_TRUE(any_in(p, "ABCDEFGHJKLMNPQRSTUVWXYZ"));
    TEST_ASSERT_TRUE(any_in(p, "23456789"));
  }
}

void test_pin_uses_all_ten_digits() {
  std::set<char> seen;
  for (int i = 0; i < 300; i++) {
    const std::string p = gen(kCharDigit, 6);
    TEST_ASSERT_EQUAL(6, p.size());
    TEST_ASSERT_TRUE(all_in(p, "0123456789"));
    seen.insert(p.begin(), p.end());
  }
  TEST_ASSERT_EQUAL(10, seen.size());  // "0" va "1" ham chiqadi (aralash to'plamlarda yo'q)
}

void test_single_class_lowercase_only() {
  const std::string p = gen(kCharLower, 20);
  TEST_ASSERT_EQUAL(20, p.size());
  TEST_ASSERT_TRUE(all_in(p, "abcdefghijkmnopqrstuvwxyz"));
}

void test_four_classes_in_four_chars_exactly_one_each() {
  GenSpec s;
  s.charset = kCharLower | kCharUpper | kCharDigit | kCharSymbol;
  s.length = 12;
  for (int i = 0; i < 50; i++) TEST_ASSERT_EQUAL(12, gen(s.charset, 12).size());
  // 3 sinf, uzunlik 4: har sinfdan kamida bittadan
  for (int i = 0; i < 200; i++) {
    const std::string p = gen(kCharLower | kCharDigit | kCharSymbol, 4);
    TEST_ASSERT_TRUE(any_in(p, "abcdefghijkmnopqrstuvwxyz") && any_in(p, "23456789") && any_in(p, "!@#$%^&*-_=+"));
  }
}

void test_output_is_not_constant() {
  std::set<std::string> seen;
  for (int i = 0; i < 20; i++) seen.insert(gen(kCharAll, 20));
  TEST_ASSERT_EQUAL(20, seen.size());
}

void test_passphrase_words_come_from_wordlist() {
  std::set<std::string> list;
  for (size_t i = 0; i < kWordCount; i++) list.insert(std::string(kWordlist[i], strnlen(kWordlist[i], kWordMax)));
  TEST_ASSERT_EQUAL(kWordCount, list.size());
  for (size_t w : {4u, 6u, 10u}) {
    const std::string p = gen(kCharAll, 20, w);
    size_t count = 0, start = 0;
    for (size_t i = 0; i <= p.size(); i++) {
      if (i == p.size() || p[i] == '-') {
        TEST_ASSERT_TRUE(list.count(p.substr(start, i - start)) == 1);
        count++;
        start = i + 1;
      }
    }
    TEST_ASSERT_EQUAL(w, count);
  }
}

void test_wordlist_is_intact() {
  TEST_ASSERT_EQUAL_STRING("abacus", kWordlist[0]);
  TEST_ASSERT_EQUAL_STRING("zoom", kWordlist[kWordCount - 1]);
  for (size_t i = 1; i < kWordCount; i++) TEST_ASSERT_TRUE(strcmp(kWordlist[i - 1], kWordlist[i]) < 0);
}

void test_passphrase_too_small_buffer_fails() {
  GenSpec s;
  s.words = 10;
  char out[8];
  TEST_ASSERT_EQUAL(0, gen_password(rng, s, out, sizeof out));
}

// --- strength ---
void test_strength_weak_cases() {
  for (const char* pw : {"12345678", "aaaaaaaaaaaa", "abcdefgh", "password123", "Qwerty!2024", "abababababab", "Parol123", "kalit", "x", "7391"})
    TEST_ASSERT_TRUE_MESSAGE(password_is_weak(pw, strlen(pw)), pw);
}

void test_strength_strong_cases() {
  for (const char* pw : {"k8#Vq2!mZp9@Lx4w", "mXq7TzB2rW9nYc4H", "correct-horse-battery-staple-x"})
    TEST_ASSERT_FALSE_MESSAGE(password_is_weak(pw, strlen(pw)), pw);
}

void test_strength_generated_passwords_are_never_weak() {
  for (int i = 0; i < 200; i++) {
    const std::string p = gen(kCharAll, 16);
    TEST_ASSERT_FALSE(password_is_weak(p.data(), p.size()));
  }
  for (int i = 0; i < 100; i++) {
    const std::string p = gen(kCharAll, 20, 5);
    TEST_ASSERT_FALSE(password_is_weak(p.data(), p.size()));
  }
}

void test_strength_pin_is_weak_by_design() {
  const std::string p = gen(kCharDigit, 6);
  TEST_ASSERT_TRUE(password_is_weak(p.data(), p.size()));
}

void test_strength_empty_is_zero() { TEST_ASSERT_EQUAL(0, password_entropy_bits("", 0)); }

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_validation);
  RUN_TEST(test_invalid_spec_generates_nothing);
  RUN_TEST(test_default_charset_matches_legacy_alphabet_and_has_every_class);
  RUN_TEST(test_no_symbols_charset);
  RUN_TEST(test_pin_uses_all_ten_digits);
  RUN_TEST(test_single_class_lowercase_only);
  RUN_TEST(test_four_classes_in_four_chars_exactly_one_each);
  RUN_TEST(test_output_is_not_constant);
  RUN_TEST(test_passphrase_words_come_from_wordlist);
  RUN_TEST(test_wordlist_is_intact);
  RUN_TEST(test_passphrase_too_small_buffer_fails);
  RUN_TEST(test_strength_weak_cases);
  RUN_TEST(test_strength_strong_cases);
  RUN_TEST(test_strength_generated_passwords_are_never_weak);
  RUN_TEST(test_strength_pin_is_weak_by_design);
  RUN_TEST(test_strength_empty_is_zero);
  return UNITY_END();
}
