#pragma once
// Kripto primitivlar interfeysi. Backend'lar: crypto_openssl.cpp (native), crypto_mbedtls.cpp (ESP32).
// Ikkalasi ham rasmiy Noise vektoriga qarshi testlanadi.
#include <stddef.h>
#include <stdint.h>

namespace kalit {
namespace crypto {

constexpr size_t kHashLen = 32;
constexpr size_t kKeyLen = 32;
constexpr size_t kTagLen = 16;

void sha256(const uint8_t* in, size_t n, uint8_t out[kHashLen]);
void hmac_sha256(const uint8_t* key, size_t nkey, const uint8_t* msg, size_t nmsg, uint8_t out[kHashLen]);

/// priv (clamp ichkarida) -> pub. false = xato.
bool x25519_public(const uint8_t priv[32], uint8_t pub[32]);
/// DH. Natija butunlay nol bo'lsa (kichik tartibli nuqta) false.
bool x25519(const uint8_t priv[32], const uint8_t pub[32], uint8_t out[32]);

/// ChaCha20-Poly1305 (IETF, nonce = 4 nol bayt || 8 bayt little-endian counter).
/// out = ciphertext || tag (npt + 16 bayt). Sig'masa 0.
size_t aead_encrypt(const uint8_t key[32], uint64_t counter, const uint8_t* ad, size_t nad,
                    const uint8_t* pt, size_t npt, uint8_t* out, size_t cap);
/// true = autentifikatsiya o'tdi. out_len = npt.
bool aead_decrypt(const uint8_t key[32], uint64_t counter, const uint8_t* ad, size_t nad,
                  const uint8_t* ct, size_t nct, uint8_t* out, size_t cap, size_t* out_len);

bool pbkdf2_sha256(const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t iterations,
                   uint8_t* out, size_t nout);

}  // namespace crypto
}  // namespace kalit
