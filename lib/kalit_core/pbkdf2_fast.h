#pragma once
// PBKDF2-HMAC-SHA256: HMAC ichki/tashqi holatlari oldindan hisoblanadi, har iteratsiyada atigi 2 ta SHA-256 siqish.
// ESP32'da mbedtls_pkcs5_pbkdf2_hmac (har iteratsiyada to'liq HMAC init) ~5x sekin edi.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace kalit {
namespace fastkdf {

inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

inline void compress(uint32_t h[8], const uint8_t blk[64]) {
  static const uint32_t K[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
      0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
      0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
      0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
      0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
      0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
      0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  uint32_t w[64];
  for (int i = 0; i < 16; i++)
    w[i] = ((uint32_t)blk[4 * i] << 24) | ((uint32_t)blk[4 * i + 1] << 16) | ((uint32_t)blk[4 * i + 2] << 8) | blk[4 * i + 3];
  for (int i = 16; i < 64; i++) {
    const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
  for (int i = 0; i < 64; i++) {
    const uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
    const uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
    hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

inline void init_state(uint32_t h[8]) {
  static const uint32_t IV[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  memcpy(h, IV, sizeof IV);
}

/// out = H(state-after-64B-prefix || msg[nmsg]) ; prefix_len = 64 (ipad/opad bloki). nmsg <= 55.
inline void finish(const uint32_t state[8], const uint8_t* msg, size_t nmsg, uint8_t out[32]) {
  uint8_t blk[64] = {0};
  memcpy(blk, msg, nmsg);
  blk[nmsg] = 0x80;
  const uint64_t bits = (uint64_t)(64 + nmsg) * 8;
  for (int i = 0; i < 8; i++) blk[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
  uint32_t h[8];
  memcpy(h, state, 32);
  compress(h, blk);
  for (int i = 0; i < 8; i++) {
    out[4 * i] = (uint8_t)(h[i] >> 24);
    out[4 * i + 1] = (uint8_t)(h[i] >> 16);
    out[4 * i + 2] = (uint8_t)(h[i] >> 8);
    out[4 * i + 3] = (uint8_t)h[i];
  }
}

/// false = qo'llanilmaydi (parol > 64 bayt yoki salt > 51 bayt): chaqiruvchi zaxira usulga o'tadi.
inline bool pbkdf2_sha256(const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t iterations,
                          uint8_t* out, size_t nout) {
  if (npw > 64 || nsalt > 51 || iterations == 0) return false;
  uint8_t ipad[64], opad[64];
  memset(ipad, 0x36, 64);
  memset(opad, 0x5c, 64);
  for (size_t i = 0; i < npw; i++) {
    ipad[i] ^= pw[i];
    opad[i] ^= pw[i];
  }
  uint32_t istate[8], ostate[8];
  init_state(istate);
  compress(istate, ipad);
  init_state(ostate);
  compress(ostate, opad);

  for (uint32_t block = 1; nout > 0; block++) {
    uint8_t msg[55];
    memcpy(msg, salt, nsalt);
    msg[nsalt] = (uint8_t)(block >> 24);
    msg[nsalt + 1] = (uint8_t)(block >> 16);
    msg[nsalt + 2] = (uint8_t)(block >> 8);
    msg[nsalt + 3] = (uint8_t)block;
    uint8_t u[32], inner[32], t[32];
    finish(istate, msg, nsalt + 4, inner);
    finish(ostate, inner, 32, u);
    memcpy(t, u, 32);
    for (uint32_t it = 1; it < iterations; it++) {
      finish(istate, u, 32, inner);
      finish(ostate, inner, 32, u);
      for (int i = 0; i < 32; i++) t[i] ^= u[i];
    }
    const size_t take = nout < 32 ? nout : 32;
    memcpy(out, t, take);
    out += take;
    nout -= take;
  }
  return true;
}

}  // namespace fastkdf
}  // namespace kalit
