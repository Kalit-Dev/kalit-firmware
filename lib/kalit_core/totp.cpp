#include "totp.h"
#include <string.h>

namespace kalit {
namespace totp {

namespace {
inline uint32_t rol(uint32_t v, int s) { return (v << s) | (v >> (32 - s)); }

struct Sha1 {
  uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
  uint8_t buf[64];
  size_t nbuf = 0;
  uint64_t total = 0;

  void block(const uint8_t* p) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++)
      w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) | ((uint32_t)p[4 * i + 2] << 8) | p[4 * i + 3];
    for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
      uint32_t f, k;
      if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
      else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
      else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
      else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
      const uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d; d = c; c = rol(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
  }

  void update(const uint8_t* p, size_t n) {
    total += n;
    while (n > 0) {
      const size_t take = n < 64 - nbuf ? n : 64 - nbuf;
      memcpy(buf + nbuf, p, take);
      nbuf += take; p += take; n -= take;
      if (nbuf == 64) { block(buf); nbuf = 0; }
    }
  }

  void finish(uint8_t out[20]) {
    const uint64_t bits = total * 8;
    const uint8_t pad = 0x80;
    update(&pad, 1);
    const uint8_t zero = 0;
    while (nbuf != 56) update(&zero, 1);
    uint8_t len[8];
    for (int i = 0; i < 8; i++) len[i] = (uint8_t)(bits >> (56 - 8 * i));
    update(len, 8);
    for (int i = 0; i < 5; i++) {
      out[4 * i] = (uint8_t)(h[i] >> 24);
      out[4 * i + 1] = (uint8_t)(h[i] >> 16);
      out[4 * i + 2] = (uint8_t)(h[i] >> 8);
      out[4 * i + 3] = (uint8_t)h[i];
    }
    memset(buf, 0, sizeof buf);
  }
};
}  // namespace

void sha1(const uint8_t* in, size_t n, uint8_t out[20]) {
  Sha1 s;
  s.update(in, n);
  s.finish(out);
}

void hmac_sha1(const uint8_t* key, size_t nkey, const uint8_t* msg, size_t nmsg, uint8_t out[20]) {
  uint8_t k[64] = {0};
  if (nkey > 64) sha1(key, nkey, k);
  else memcpy(k, key, nkey);
  uint8_t ipad[64], opad[64];
  for (int i = 0; i < 64; i++) {
    ipad[i] = (uint8_t)(k[i] ^ 0x36);
    opad[i] = (uint8_t)(k[i] ^ 0x5c);
  }
  uint8_t inner[20];
  Sha1 a;
  a.update(ipad, 64);
  a.update(msg, nmsg);
  a.finish(inner);
  Sha1 b;
  b.update(opad, 64);
  b.update(inner, 20);
  b.finish(out);
  memset(k, 0, sizeof k);
  memset(ipad, 0, sizeof ipad);
  memset(opad, 0, sizeof opad);
  memset(inner, 0, sizeof inner);
}

void hotp6(const uint8_t* seed, size_t nseed, uint64_t counter, char out[kDigits + 1]) {
  uint8_t msg[8];
  for (int i = 0; i < 8; i++) msg[i] = (uint8_t)(counter >> (56 - 8 * i));
  uint8_t mac[20];
  hmac_sha1(seed, nseed, msg, 8, mac);
  const size_t off = mac[19] & 0x0f;
  const uint32_t bin = (((uint32_t)mac[off] & 0x7f) << 24) | ((uint32_t)mac[off + 1] << 16) |
                       ((uint32_t)mac[off + 2] << 8) | (uint32_t)mac[off + 3];
  uint32_t v = bin % 1000000u;
  for (int i = (int)kDigits - 1; i >= 0; i--) {
    out[i] = (char)('0' + v % 10);
    v /= 10;
  }
  out[kDigits] = 0;
  memset(mac, 0, sizeof mac);
}

void code(const uint8_t* seed, size_t nseed, uint64_t unix_s, char out[kDigits + 1], uint32_t* valid_for) {
  hotp6(seed, nseed, unix_s / kPeriod, out);
  if (valid_for) *valid_for = kPeriod - (uint32_t)(unix_s % kPeriod);
}

}  // namespace totp
}  // namespace kalit
