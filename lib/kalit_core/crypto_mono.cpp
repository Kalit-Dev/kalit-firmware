// X25519 + ChaCha20-Poly1305 (RFC 8439) Monocypher bilan. ESP32'da ishlatiladi (prebuilt mbedtls'da
// ChaCha20/Poly1305 o'chirilgan) va native'da -DKALIT_MONOCYPHER bilan xuddi shu kod testlanadi.
#if defined(KALIT_MONOCYPHER) || defined(ARDUINO)
#include <string.h>
#include "crypto.h"
#include "monocypher.h"

namespace kalit {
namespace crypto {

bool x25519_public(const uint8_t priv[32], uint8_t pub[32]) {
  crypto_x25519_public_key(pub, priv);
  return true;
}

bool x25519(const uint8_t priv[32], const uint8_t pub[32], uint8_t out[32]) {
  crypto_x25519(out, priv, pub);
  uint8_t acc = 0;
  for (int i = 0; i < 32; i++) acc |= out[i];
  return acc != 0;  // butunlay nol = kichik tartibli nuqta
}

namespace {
void make_nonce(uint64_t counter, uint8_t nonce[12]) {
  memset(nonce, 0, 12);
  for (int i = 0; i < 8; i++) nonce[4 + i] = (uint8_t)(counter >> (8 * i));
}

void le64(uint8_t out[8], uint64_t v) {
  for (int i = 0; i < 8; i++) out[i] = (uint8_t)(v >> (8 * i));
}

// RFC 8439 §2.8: tag = Poly1305(otk, aad || pad16 || ct || pad16 || le64(aad_len) || le64(ct_len))
void compute_tag(const uint8_t otk[32], const uint8_t* ad, size_t nad, const uint8_t* ct, size_t nct, uint8_t tag[16]) {
  static const uint8_t zeros[16] = {0};
  crypto_poly1305_ctx ctx;
  crypto_poly1305_init(&ctx, otk);
  if (nad) crypto_poly1305_update(&ctx, ad, nad);
  if (nad % 16) crypto_poly1305_update(&ctx, zeros, 16 - nad % 16);
  if (nct) crypto_poly1305_update(&ctx, ct, nct);
  if (nct % 16) crypto_poly1305_update(&ctx, zeros, 16 - nct % 16);
  uint8_t lens[16];
  le64(lens, nad);
  le64(lens + 8, nct);
  crypto_poly1305_update(&ctx, lens, 16);
  crypto_poly1305_final(&ctx, tag);
}

void one_time_key(const uint8_t key[32], const uint8_t nonce[12], uint8_t otk[32]) {
  uint8_t zeros[32] = {0};
  crypto_chacha20_ietf(otk, zeros, 32, key, nonce, 0);
}
}  // namespace

size_t aead_encrypt(const uint8_t key[32], uint64_t counter, const uint8_t* ad, size_t nad, const uint8_t* pt,
                    size_t npt, uint8_t* out, size_t cap) {
  if (cap < npt + kTagLen) return 0;
  uint8_t nonce[12], otk[32];
  make_nonce(counter, nonce);
  one_time_key(key, nonce, otk);
  if (npt) crypto_chacha20_ietf(out, pt, npt, key, nonce, 1);
  compute_tag(otk, ad, nad, out, npt, out + npt);
  crypto_wipe(otk, sizeof otk);
  return npt + kTagLen;
}

bool aead_decrypt(const uint8_t key[32], uint64_t counter, const uint8_t* ad, size_t nad, const uint8_t* ct,
                  size_t nct, uint8_t* out, size_t cap, size_t* out_len) {
  if (nct < kTagLen) return false;
  const size_t n = nct - kTagLen;
  if (cap < n) return false;
  uint8_t nonce[12], otk[32], tag[16];
  make_nonce(counter, nonce);
  one_time_key(key, nonce, otk);
  compute_tag(otk, ad, nad, ct, n, tag);
  crypto_wipe(otk, sizeof otk);
  if (crypto_verify16(tag, ct + n) != 0) return false;
  if (n) crypto_chacha20_ietf(out, ct, n, key, nonce, 1);
  *out_len = n;
  return true;
}

}  // namespace crypto
}  // namespace kalit
#endif
