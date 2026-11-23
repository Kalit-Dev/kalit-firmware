// Native default: X25519 + ChaCha20-Poly1305 OpenSSL bilan. -DKALIT_MONOCYPHER bo'lsa Monocypher ishlatiladi.
#if defined(KALIT_NATIVE) && !defined(KALIT_MONOCYPHER)
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <string.h>
#include "crypto.h"

namespace kalit {
namespace crypto {

bool x25519_public(const uint8_t priv[32], uint8_t pub[32]) {
  EVP_PKEY* k = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, priv, 32);
  if (!k) return false;
  size_t len = 32;
  const bool ok = EVP_PKEY_get_raw_public_key(k, pub, &len) == 1 && len == 32;
  EVP_PKEY_free(k);
  return ok;
}

bool x25519(const uint8_t priv[32], const uint8_t pub[32], uint8_t out[32]) {
  EVP_PKEY* a = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, priv, 32);
  EVP_PKEY* b = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, pub, 32);
  EVP_PKEY_CTX* ctx = a ? EVP_PKEY_CTX_new(a, nullptr) : nullptr;
  size_t len = 32;
  bool ok = ctx && b && EVP_PKEY_derive_init(ctx) == 1 && EVP_PKEY_derive_set_peer(ctx, b) == 1 &&
            EVP_PKEY_derive(ctx, out, &len) == 1 && len == 32;
  if (ok) {
    uint8_t acc = 0;
    for (int i = 0; i < 32; i++) acc |= out[i];
    ok = acc != 0;
  }
  EVP_PKEY_CTX_free(ctx);
  EVP_PKEY_free(a);
  EVP_PKEY_free(b);
  return ok;
}

static void make_nonce(uint64_t counter, uint8_t nonce[12]) {
  memset(nonce, 0, 12);
  for (int i = 0; i < 8; i++) nonce[4 + i] = (uint8_t)(counter >> (8 * i));
}

size_t aead_encrypt(const uint8_t key[32], uint64_t counter, const uint8_t* ad, size_t nad,
                    const uint8_t* pt, size_t npt, uint8_t* out, size_t cap) {
  if (cap < npt + kTagLen) return 0;
  uint8_t nonce[12];
  make_nonce(counter, nonce);
  EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
  int len = 0;
  size_t total = 0;
  bool ok = c && EVP_EncryptInit_ex(c, EVP_chacha20_poly1305(), nullptr, key, nonce) == 1;
  if (ok && nad) ok = EVP_EncryptUpdate(c, nullptr, &len, ad, (int)nad) == 1;
  if (ok && npt) {
    ok = EVP_EncryptUpdate(c, out, &len, pt, (int)npt) == 1;
    total = (size_t)len;
  }
  if (ok) {
    ok = EVP_EncryptFinal_ex(c, out + total, &len) == 1;
    total += (size_t)len;
  }
  if (ok) ok = EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_AEAD_GET_TAG, kTagLen, out + total) == 1;
  EVP_CIPHER_CTX_free(c);
  return ok ? total + kTagLen : 0;
}

bool aead_decrypt(const uint8_t key[32], uint64_t counter, const uint8_t* ad, size_t nad,
                  const uint8_t* ct, size_t nct, uint8_t* out, size_t cap, size_t* out_len) {
  if (nct < kTagLen) return false;
  const size_t n = nct - kTagLen;
  if (cap < n) return false;
  uint8_t nonce[12], tag[kTagLen];
  make_nonce(counter, nonce);
  memcpy(tag, ct + n, kTagLen);
  EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
  int len = 0;
  size_t total = 0;
  bool ok = c && EVP_DecryptInit_ex(c, EVP_chacha20_poly1305(), nullptr, key, nonce) == 1;
  if (ok && nad) ok = EVP_DecryptUpdate(c, nullptr, &len, ad, (int)nad) == 1;
  if (ok && n) {
    ok = EVP_DecryptUpdate(c, out, &len, ct, (int)n) == 1;
    total = (size_t)len;
  }
  if (ok) ok = EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_AEAD_SET_TAG, kTagLen, tag) == 1;
  if (ok) {
    ok = EVP_DecryptFinal_ex(c, out + total, &len) == 1;
    total += (size_t)len;
  }
  EVP_CIPHER_CTX_free(c);
  if (!ok) return false;
  *out_len = total;
  return true;
}

}  // namespace crypto
}  // namespace kalit
#endif
