#include <string.h>
#include <unity.h>
#include "textfit.h"

using namespace kalit;

void setUp() {}
void tearDown() {}

static void test_short_unchanged() {
  char o[22];
  fit_text("github.com", o, sizeof o, 21);
  TEST_ASSERT_EQUAL_STRING("github.com", o);
}

static void test_exact_fit() {
  char o[22];
  fit_text("123456789012345678901", o, sizeof o, 21);
  TEST_ASSERT_EQUAL_STRING("123456789012345678901", o);
}

static void test_middle_ellipsis_keeps_tld() {
  char o[22];
  fit_text("login.accounts.evil-example-bank.com", o, sizeof o, 21);
  TEST_ASSERT_EQUAL_UINT(21, strlen(o));
  TEST_ASSERT_NOT_NULL(strstr(o, ".."));
  TEST_ASSERT_EQUAL_STRING(".com", o + strlen(o) - 4);
  TEST_ASSERT_EQUAL_INT('l', o[0]);
}

static void test_non_ascii_replaced() {
  char o[22];
  fit_text("a\xD0\xB1" "c\n", o, sizeof o, 21);
  TEST_ASSERT_EQUAL_STRING("a??c?", o);
}

static void test_null_and_tiny() {
  char o[4];
  fit_text(nullptr, o, sizeof o, 3);
  TEST_ASSERT_EQUAL_STRING("", o);
  fit_text("abcdefgh", o, sizeof o, 3);
  TEST_ASSERT_EQUAL_STRING("abc", o);
}

static void test_cols_clamped_to_buffer() {
  char o[6];
  fit_text("abcdefghijkl", o, sizeof o, 99);
  TEST_ASSERT_TRUE(strlen(o) <= 5);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_short_unchanged);
  RUN_TEST(test_exact_fit);
  RUN_TEST(test_middle_ellipsis_keeps_tld);
  RUN_TEST(test_non_ascii_replaced);
  RUN_TEST(test_null_and_tiny);
  RUN_TEST(test_cols_clamped_to_buffer);
  return UNITY_END();
}
