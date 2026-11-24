#include "generator.h"
#include <string.h>
#include "wordlist.h"

namespace kalit {

namespace {
const char kLower[] = "abcdefghijkmnopqrstuvwxyz";  // "l" yo'q
const char kUpper[] = "ABCDEFGHJKLMNPQRSTUVWXYZ";   // "I", "O" yo'q
const char kDigit[] = "23456789";                   // "0", "1" yo'q
const char kSymbol[] = "!@#$%^&*-_=+";
const char kPin[] = "0123456789";

struct Cls {
  uint8_t bit;
  const char* chars;
};
const Cls kClasses[] = {{kCharLower, kLower}, {kCharUpper, kUpper}, {kCharDigit, kDigit}, {kCharSymbol, kSymbol}};

/// [0, n) bo'yicha tekis (modulo bias'siz), n <= 65536.
uint32_t below(Rng& rng, uint32_t n) {
  const uint32_t limit = 65536u - (65536u % n);
  for (;;) {
    uint8_t b[2];
    rng.fill(b, 2);
    const uint32_t v = (uint32_t)b[0] | ((uint32_t)b[1] << 8);
    if (v < limit) return v % n;
  }
}

int popcount(uint8_t v) {
  int n = 0;
  for (; v; v >>= 1) n += v & 1;
  return n;
}
}  // namespace

bool gen_valid(const GenSpec& s) {
  if (s.words) return s.words >= kWordsMin && s.words <= kWordsMax;
  if (s.charset == 0 || (s.charset & ~kCharAll)) return false;
  const size_t min = s.charset == kCharAll ? kGenMinFull : kGenMinCustom;
  return s.length >= min && s.length <= kGenMax;
}

size_t gen_password(Rng& rng, const GenSpec& s, char* out, size_t cap) {
  if (!gen_valid(s)) return 0;
  if (s.words) {
    size_t o = 0;
    for (size_t w = 0; w < s.words; w++) {
      const char* word = kWordlist[below(rng, (uint32_t)kWordCount)];
      const size_t n = strnlen(word, kWordMax);
      if (o + n + 2 > cap) return 0;  // '-' + NUL
      if (w) out[o++] = '-';
      memcpy(out + o, word, n);
      o += n;
    }
    out[o] = 0;
    return o;
  }
  if (cap < s.length + 1) return 0;
  char alpha[sizeof kLower + sizeof kUpper + sizeof kDigit + sizeof kSymbol];
  size_t an = 0;
  if (s.charset == kCharDigit) {
    memcpy(alpha, kPin, sizeof kPin - 1);
    an = sizeof kPin - 1;
  } else {
    for (const Cls& c : kClasses)
      if (s.charset & c.bit) {
        const size_t n = strlen(c.chars);
        memcpy(alpha + an, c.chars, n);
        an += n;
      }
  }
  for (size_t i = 0; i < s.length; i++) out[i] = alpha[below(rng, (uint32_t)an)];
  if (popcount(s.charset) > 1) {
    // Har sinfdan bittadan: o'rinlar qisman Fisher-Yates bilan tanlanadi (s.length >= 4 >= sinflar soni).
    uint8_t pos[kGenMax];
    for (size_t i = 0; i < s.length; i++) pos[i] = (uint8_t)i;
    size_t k = 0;
    for (const Cls& c : kClasses) {
      if (!(s.charset & c.bit)) continue;
      const size_t j = k + below(rng, (uint32_t)(s.length - k));
      const uint8_t t = pos[k];
      pos[k] = pos[j];
      pos[j] = t;
      out[pos[k]] = c.chars[below(rng, (uint32_t)strlen(c.chars))];
      k++;
    }
  }
  out[s.length] = 0;
  return s.length;
}

}  // namespace kalit
