#pragma once
// PBKDF2-HMAC-SHA256, apparatdan mustaqil yadro. HMAC'ning ipad/opad SHA-256 "midstate"lari BIR marta
// hisoblanadi; har iteratsiya aynan 2 ta siqish (compress) bloki: inner(U) va outer(inner).
// Natija standart PBKDF2 bilan bit-ma'noda bir xil (test/test_pbkdf2 OpenSSL va RFC vektorlariga qarshi).
//
// `Prf` siyosati (policy) iteratsiya ichki qismini almashtirish imkonini beradi (SW compress yoki ESP32 HW SHA).
// Barcha siyosatlar SwPrf'dan meros oladi: set_key() va first() (har blokda bir marta) har doim dasturiy.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(__GNUC__) && !defined(__clang__)
#define KALIT_FAST __attribute__((optimize("O3")))
#else
#define KALIT_FAST
#endif

#ifdef ARDUINO
#include <esp_attr.h>
#define KALIT_K_ATTR DRAM_ATTR  // K jadvali tez DRAM'da (flash-cache bo'lmasin)
#else
#define KALIT_K_ATTR
#endif

namespace kalit {
namespace pbkdf2ms {

static KALIT_K_ATTR const uint32_t kK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98,
    0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
    0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8,
    0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
    0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
    0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
    0xc67178f2};

static const uint32_t kIV[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

inline uint32_t load_be32(const uint8_t* p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
inline void store_be32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24);
  p[1] = (uint8_t)(v >> 16);
  p[2] = (uint8_t)(v >> 8);
  p[3] = (uint8_t)v;
}

#define KALIT_ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
#define KALIT_RND(a, b, c, d, e, f, g, h, i)                                                              \
  do {                                                                                                    \
    uint32_t t1 = (h) + (KALIT_ROR(e, 6) ^ KALIT_ROR(e, 11) ^ KALIT_ROR(e, 25)) + (((e) & (f)) ^ (~(e) & (g))) + \
                  kK[i] + w[i];                                                                           \
    uint32_t t2 = (KALIT_ROR(a, 2) ^ KALIT_ROR(a, 13) ^ KALIT_ROR(a, 22)) +                               \
                  (((a) & (b)) ^ ((a) & (c)) ^ ((b) & (c)));                                              \
    (d) += t1;                                                                                            \
    (h) = t1 + t2;                                                                                        \
  } while (0)

/// SHA-256 siqish: st[8] += compress(w16). w16 = blok, big-endian so'zlarga ajratilgan. 8 raund ochilgan (unrolled).
KALIT_FAST inline void compress(uint32_t st[8], const uint32_t blk[16]) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++) w[i] = blk[i];
  for (int i = 16; i < 64; i++) {
    const uint32_t a = w[i - 15], b = w[i - 2];
    const uint32_t s0 = KALIT_ROR(a, 7) ^ KALIT_ROR(a, 18) ^ (a >> 3);
    const uint32_t s1 = KALIT_ROR(b, 17) ^ KALIT_ROR(b, 19) ^ (b >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = st[0], b = st[1], c = st[2], d = st[3], e = st[4], f = st[5], g = st[6], h = st[7];
  for (int i = 0; i < 64; i += 8) {
    KALIT_RND(a, b, c, d, e, f, g, h, i + 0);
    KALIT_RND(h, a, b, c, d, e, f, g, i + 1);
    KALIT_RND(g, h, a, b, c, d, e, f, i + 2);
    KALIT_RND(f, g, h, a, b, c, d, e, i + 3);
    KALIT_RND(e, f, g, h, a, b, c, d, i + 4);
    KALIT_RND(d, e, f, g, h, a, b, c, i + 5);
    KALIT_RND(c, d, e, f, g, h, a, b, i + 6);
    KALIT_RND(b, c, d, e, f, g, h, a, i + 7);
  }
  st[0] += a; st[1] += b; st[2] += c; st[3] += d; st[4] += e; st[5] += f; st[6] += g; st[7] += h;
}

inline void compress_bytes(uint32_t st[8], const uint8_t blk[64]) {
  uint32_t w[16];
  for (int i = 0; i < 16; i++) w[i] = load_be32(blk + 4 * i);
  compress(st, w);
}

/// Oddiy ketma-ket SHA-256 (faqat bir martalik ishlar uchun: kalit xeshi, birinchi blok).
struct Sha256Inc {
  uint32_t st[8];
  uint8_t buf[64];
  size_t n;       // buf'dagi bayt
  uint64_t total;  // jami bayt (kirish boshlang'ich prefiks bilan)
  void init(const uint32_t from[8], uint64_t prefix_bytes) {
    memcpy(st, from, sizeof st);
    n = 0;
    total = prefix_bytes;
  }
  void update(const uint8_t* p, size_t len) {
    total += len;
    while (len) {
      size_t take = 64 - n < len ? 64 - n : len;
      memcpy(buf + n, p, take);
      n += take;
      p += take;
      len -= take;
      if (n == 64) {
        compress_bytes(st, buf);
        n = 0;
      }
    }
  }
  void finish(uint32_t out[8]) {
    const uint64_t bits = total * 8;
    buf[n++] = 0x80;
    if (n > 56) {
      memset(buf + n, 0, 64 - n);
      compress_bytes(st, buf);
      n = 0;
    }
    memset(buf + n, 0, 56 - n);
    for (int i = 0; i < 8; i++) buf[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
    compress_bytes(st, buf);
    memcpy(out, st, sizeof st);
  }
};

/// Dasturiy PRF: HMAC-SHA256(pw, .) midstate'lar bilan.
struct SwPrf {
  uint32_t ist[8];  // SHA256 holati ipad blokidan keyin
  uint32_t ost[8];  // ... opad blokidan keyin
  alignas(4) uint8_t ipad[64];
  alignas(4) uint8_t opad[64];

  void set_key(const uint8_t* pw, size_t npw) {
    uint8_t k[64];
    memset(k, 0, sizeof k);
    if (npw > 64) {
      Sha256Inc h;
      h.init(kIV, 0);
      h.update(pw, npw);
      uint32_t d[8];
      h.finish(d);
      for (int i = 0; i < 8; i++) store_be32(k + 4 * i, d[i]);
    } else if (npw) {
      memcpy(k, pw, npw);
    }
    for (int i = 0; i < 64; i++) {
      ipad[i] = (uint8_t)(k[i] ^ 0x36);
      opad[i] = (uint8_t)(k[i] ^ 0x5c);
    }
    memcpy(ist, kIV, sizeof ist);
    compress_bytes(ist, ipad);
    memcpy(ost, kIV, sizeof ost);
    compress_bytes(ost, opad);
    memset(k, 0, sizeof k);
  }

  /// U1 = HMAC(pw, salt || be32(counter)).
  void first(const uint8_t* salt, size_t nsalt, uint32_t counter, uint32_t out[8]) {
    uint8_t c[4];
    store_be32(c, counter);
    Sha256Inc h;
    h.init(ist, 64);
    h.update(salt, nsalt);
    h.update(c, 4);
    uint32_t inner[8];
    h.finish(inner);
    outer(inner, out);
  }

  /// HMAC(pw, in[32 bayt]) so'z ko'rinishida; in == out mumkin. Aynan 2 compress.
  KALIT_FAST void iter(const uint32_t in[8], uint32_t out[8]) {
    uint32_t w[16];
    uint32_t s[8];
    for (int i = 0; i < 8; i++) w[i] = in[i];
    w[8] = 0x80000000u;
    for (int i = 9; i < 15; i++) w[i] = 0;
    w[15] = (64 + 32) * 8;
    for (int i = 0; i < 8; i++) s[i] = ist[i];
    compress(s, w);
    for (int i = 0; i < 8; i++) w[i] = s[i];
    for (int i = 0; i < 8; i++) s[i] = ost[i];
    compress(s, w);
    for (int i = 0; i < 8; i++) out[i] = s[i];
  }

  /// Chaqiruvchi har ~8192 iteratsiyada chaqiriladigan ixtiyoriy ilgak (ESP32'da taskYIELD).
  void tick() {}

  void wipe() {
    memset(ist, 0, sizeof ist);
    memset(ost, 0, sizeof ost);
    memset(ipad, 0, sizeof ipad);
    memset(opad, 0, sizeof opad);
  }

 private:
  void outer(const uint32_t inner[8], uint32_t out[8]) {
    uint32_t w[16];
    uint32_t s[8];
    for (int i = 0; i < 8; i++) w[i] = inner[i];
    w[8] = 0x80000000u;
    for (int i = 9; i < 15; i++) w[i] = 0;
    w[15] = (64 + 32) * 8;
    for (int i = 0; i < 8; i++) s[i] = ost[i];
    compress(s, w);
    for (int i = 0; i < 8; i++) out[i] = s[i];
  }
};

/// PBKDF2 (RFC 8018) HMAC-SHA256 bilan. false = noto'g'ri argument (iterations == 0, nout == 0).
template <class Prf>
bool pbkdf2(Prf& prf, const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t iterations,
            uint8_t* out, size_t nout) {
  if (iterations == 0 || nout == 0 || !out) return false;
  prf.set_key(pw, npw);
  const size_t blocks = (nout + 31) / 32;
  for (size_t bi = 1; bi <= blocks; bi++) {
    uint32_t u[8], t[8];
    prf.first(salt, nsalt, (uint32_t)bi, u);
    for (int i = 0; i < 8; i++) t[i] = u[i];
    for (uint32_t j = 1; j < iterations; j++) {
      prf.iter(u, u);
      for (int i = 0; i < 8; i++) t[i] ^= u[i];
      if ((j & 0x1fff) == 0) prf.tick();
    }
    uint8_t blk[32];
    for (int i = 0; i < 8; i++) store_be32(blk + 4 * i, t[i]);
    const size_t off = (bi - 1) * 32;
    const size_t take = nout - off < 32 ? nout - off : 32;
    memcpy(out + off, blk, take);
    memset(blk, 0, sizeof blk);
    memset(u, 0, sizeof u);
    memset(t, 0, sizeof t);
  }
  prf.wipe();
  return true;
}

}  // namespace pbkdf2ms
}  // namespace kalit
