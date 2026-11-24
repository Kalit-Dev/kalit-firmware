#pragma once
// Noise_XX_25519_ChaChaPoly_SHA256 — faqat RESPONDER tomoni (qurilma). TS: src/device/noise.ts.
#include <stddef.h>
#include <stdint.h>
#include "crypto.h"
#include "hal.h"

namespace kalit {

struct KeyPair {
  uint8_t priv[32];
  uint8_t pub[32];
};

/// Yangi tasodifiy kalit juftligi.
bool generate_keypair(Rng& rng, KeyPair* out);

class CipherState {
 public:
  void init(const uint8_t key[32]);
  bool has_key() const { return has_; }
  /// out = ct || tag. Sig'masa yoki nonce tugasa 0.
  size_t encrypt(const uint8_t* pt, size_t n, uint8_t* out, size_t cap, const uint8_t* ad = nullptr, size_t nad = 0);
  /// Xatoda nonce OLDINGA SURILMAYDI (qayta uriniladigan holat yo'q: chaqiruvchi kanalni yopadi).
  bool decrypt(const uint8_t* ct, size_t n, uint8_t* out, size_t cap, size_t* out_len, const uint8_t* ad = nullptr,
               size_t nad = 0);

 private:
  uint8_t k_[32] = {0};
  uint64_t n_ = 0;
  bool has_ = false;
};

class NoiseResponder {
 public:
  /// e = nullptr bo'lsa efemer kalit rng'dan yaratiladi (faqat testlarda belgilanadi).
  /// prologue = nullptr -> "kalit/0.2".
  NoiseResponder(const KeyPair& s, Rng& rng, const KeyPair* e = nullptr, const uint8_t* prologue = nullptr,
                 size_t nprologue = 0);

  bool read_message(const uint8_t* msg, size_t n, uint8_t* payload, size_t cap, size_t* payload_len);
  /// 0 = xato (tartib buzilgan yoki sig'maydi).
  size_t write_message(const uint8_t* payload, size_t n, uint8_t* out, size_t cap);

  bool complete() const { return step_ == 3; }
  const uint8_t* remote_static() const { return rs_; }
  const uint8_t* handshake_hash() const { return h_; }
  /// Handshake tugagach: send = responder -> initiator (c2), recv = initiator -> responder (c1).
  bool split(CipherState& send, CipherState& recv);

 private:
  void mix_hash(const uint8_t* d, size_t n);
  bool mix_key(const uint8_t* dh32);
  size_t encrypt_and_hash(const uint8_t* pt, size_t n, uint8_t* out, size_t cap);
  bool decrypt_and_hash(const uint8_t* ct, size_t n, uint8_t* out, size_t cap, size_t* out_len);

  KeyPair s_, e_;
  Rng& rng_;
  bool have_e_;
  uint8_t ck_[32], h_[32];
  CipherState cipher_;
  uint8_t re_[32] = {0}, rs_[32] = {0};
  int step_ = 0;
};

/// SAS: 2 xonali kod ("07" kabi nol bilan to'ldirilgan, + '\0'; bufer 5 bayt qoladi).
/// SHA-256(h || "kalit/pair") ning dastlabki 4 bayti (big-endian uint32) mod 100.
/// Ogohlantirish: 2 xona (~6.6 bit) zaif; himoya foydalanuvchi kodni solishtirishiga tayanadi.
void pairing_code(const uint8_t h[32], char out[5]);

}  // namespace kalit
