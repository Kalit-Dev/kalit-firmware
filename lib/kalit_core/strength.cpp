#include "strength.h"
#include <math.h>
#include <string.h>

namespace kalit {

namespace {
const char* const kCommonBases[] = {"password", "passw0rd", "qwerty", "qwertyuiop", "letmein", "admin", "welcome",
                                    "iloveyou", "parol", "login", "dragon", "monkey", "master", "abc", "uzbekistan",
                                    "toshkent", "samarqand", "kalit"};
const char* const kCommonPrefixes[] = {"password", "qwerty", "12345", "parol"};

bool is_common(const char* pw, size_t n) {
  char low[65];
  const size_t m = n < sizeof low - 1 ? n : sizeof low - 1;
  for (size_t i = 0; i < m; i++) low[i] = (char)((pw[i] >= 'A' && pw[i] <= 'Z') ? pw[i] + 32 : pw[i]);
  low[m] = 0;
  for (const char* p : kCommonPrefixes)
    if (strncmp(low, p, strlen(p)) == 0) return true;
  size_t end = m;  // oxiridagi raqam/belgilar ("parol123!") olib tashlanadi
  while (end > 0 && !(low[end - 1] >= 'a' && low[end - 1] <= 'z')) end--;
  for (const char* b : kCommonBases)
    if (end == strlen(b) && memcmp(low, b, end) == 0) return true;
  return false;
}
}  // namespace

uint32_t password_entropy_bits(const char* pw, size_t n) {
  if (n == 0) return 0;
  if (is_common(pw, n)) return 0;
  bool lower = false, upper = false, digit = false, symbol = false, other = false;
  bool seen[256] = {false};
  size_t distinct = 0, eff = 0;
  for (size_t i = 0; i < n; i++) {
    const uint8_t c = (uint8_t)pw[i];
    if (c >= 'a' && c <= 'z') lower = true;
    else if (c >= 'A' && c <= 'Z') upper = true;
    else if (c >= '0' && c <= '9') digit = true;
    else if (c >= 0x80) other = true;
    else symbol = true;
    if (!seen[c]) {
      seen[c] = true;
      distinct++;
    }
    bool free_char = false;
    if (i >= 2) {
      const int d1 = (int)c - (int)(uint8_t)pw[i - 1], d0 = (int)(uint8_t)pw[i - 1] - (int)(uint8_t)pw[i - 2];
      free_char = d1 == d0 && d1 >= -1 && d1 <= 1;
    }
    if (!free_char) eff++;
  }
  if (eff > 3 * distinct) eff = 3 * distinct;
  const unsigned pool = (lower ? 26u : 0u) + (upper ? 26u : 0u) + (digit ? 10u : 0u) + (symbol ? 33u : 0u) + (other ? 64u : 0u);
  return (uint32_t)((float)eff * log2f((float)pool));
}

}  // namespace kalit
