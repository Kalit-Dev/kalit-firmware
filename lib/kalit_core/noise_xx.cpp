#include "noise_xx.h"
#include <string.h>

namespace kalit {

namespace {
const char kProtocolName[] = "Noise_XX_25519_ChaChaPoly_SHA256";  // aynan 32 bayt
const uint8_t kDefaultPrologue[] = {'k', 'a', 'l', 'i', 't', '/', '0', '.', '2'};

void hkdf2(const uint8_t ck[32], const uint8_t* ikm, size_t n, uint8_t o1[32], uint8_t o2[32]) {
  uint8_t temp[32], buf[33];
  crypto::hmac_sha256(ck, 32, ikm, n, temp);
  const uint8_t one = 1;
  crypto::hmac_sha256(temp, 32, &one, 1, o1);
  memcpy(buf, o1, 32);
  buf[32] = 2;
  crypto::hmac_sha256(temp, 32, buf, 33, o2);
}
}  // namespace

bool generate_keypair(Rng& rng, KeyPair* out) {
  rng.fill(out->priv, 32);
  return crypto::x25519_public(out->priv, out->pub);
}

void CipherState::init(const uint8_t key[32]) {
  memcpy(k_, key, 32);
  n_ = 0;
  has_ = true;
}

size_t CipherState::encrypt(const uint8_t* pt, size_t n, uint8_t* out, size_t cap, const uint8_t* ad, size_t nad) {
  if (!has_ || n_ == UINT64_MAX) return 0;
  const size_t r = crypto::aead_encrypt(k_, n_, ad, nad, pt, n, out, cap);
  if (r) n_++;
  return r;
}

bool CipherState::decrypt(const uint8_t* ct, size_t n, uint8_t* out, size_t cap, size_t* out_len, const uint8_t* ad,
                          size_t nad) {
  if (!has_ || n_ == UINT64_MAX) return false;
  if (!crypto::aead_decrypt(k_, n_, ad, nad, ct, n, out, cap, out_len)) return false;
  n_++;
  return true;
}

NoiseResponder::NoiseResponder(const KeyPair& s, Rng& rng, const KeyPair* e, const uint8_t* prologue,
                               size_t nprologue)
    : s_(s), rng_(rng), have_e_(e != nullptr) {
  if (e) e_ = *e;
  memcpy(h_, kProtocolName, 32);
  memcpy(ck_, h_, 32);
  if (!prologue) {
    prologue = kDefaultPrologue;
    nprologue = sizeof kDefaultPrologue;
  }
  mix_hash(prologue, nprologue);
}

void NoiseResponder::mix_hash(const uint8_t* d, size_t n) {
  // h = SHA256(h || d); d <= ~300 bayt, shuning uchun stack buferi yetadi.
  uint8_t buf[32 + 512];
  if (n > 512) return;  // chaqiruvchilar buni oldindan cheklaydi
  memcpy(buf, h_, 32);
  if (n) memcpy(buf + 32, d, n);
  crypto::sha256(buf, 32 + n, h_);
}

bool NoiseResponder::mix_key(const uint8_t* dh32) {
  uint8_t ck[32], k[32];
  hkdf2(ck_, dh32, 32, ck, k);
  memcpy(ck_, ck, 32);
  cipher_.init(k);
  return true;
}

size_t NoiseResponder::encrypt_and_hash(const uint8_t* pt, size_t n, uint8_t* out, size_t cap) {
  size_t r;
  if (cipher_.has_key()) {
    r = cipher_.encrypt(pt, n, out, cap, h_, 32);
  } else {
    if (cap < n) return 0;
    if (n) memcpy(out, pt, n);
    r = n;
  }
  if (r == 0 && n != 0) return 0;
  mix_hash(out, r);
  return r;
}

bool NoiseResponder::decrypt_and_hash(const uint8_t* ct, size_t n, uint8_t* out, size_t cap, size_t* out_len) {
  if (n > 512) return false;
  if (cipher_.has_key()) {
    if (!cipher_.decrypt(ct, n, out, cap, out_len, h_, 32)) return false;
  } else {
    if (cap < n) return false;
    if (n) memcpy(out, ct, n);
    *out_len = n;
  }
  mix_hash(ct, n);
  return true;
}

bool NoiseResponder::read_message(const uint8_t* msg, size_t n, uint8_t* payload, size_t cap, size_t* payload_len) {
  if (step_ != 0 && step_ != 2) return false;
  size_t off = 0;
  uint8_t dh[32];
  uint8_t scratch[48];
  size_t sl;
  if (step_ == 0) {
    if (n < 32) return false;
    memcpy(re_, msg, 32);
    mix_hash(re_, 32);
    off = 32;
  } else {
    if (n < 48) return false;
    if (!decrypt_and_hash(msg, 48, scratch, sizeof scratch, &sl) || sl != 32) return false;  // s
    memcpy(rs_, scratch, 32);
    if (!crypto::x25519(e_.priv, rs_, dh)) return false;  // se (responder: DH(e, rs))
    mix_key(dh);
    off = 48;
  }
  if (!decrypt_and_hash(msg + off, n - off, payload, cap, payload_len)) return false;
  step_++;
  return true;
}

size_t NoiseResponder::write_message(const uint8_t* payload, size_t n, uint8_t* out, size_t cap) {
  if (step_ != 1) return 0;
  if (cap < 32 + 48 + n + crypto::kTagLen) return 0;
  uint8_t dh[32];
  if (!have_e_) {
    if (!generate_keypair(rng_, &e_)) return 0;
    have_e_ = true;
  }
  size_t o = 0;
  memcpy(out, e_.pub, 32);  // e
  mix_hash(e_.pub, 32);
  o = 32;
  if (!crypto::x25519(e_.priv, re_, dh)) return 0;  // ee
  mix_key(dh);
  size_t r = encrypt_and_hash(s_.pub, 32, out + o, cap - o);  // s
  if (r != 48) return 0;
  o += r;
  if (!crypto::x25519(s_.priv, re_, dh)) return 0;  // es (responder: DH(s, re))
  mix_key(dh);
  r = encrypt_and_hash(payload, n, out + o, cap - o);
  if (r == 0 && n != 0) return 0;
  step_++;
  return o + r;
}

bool NoiseResponder::split(CipherState& send, CipherState& recv) {
  if (!complete()) return false;
  uint8_t k1[32], k2[32];
  hkdf2(ck_, nullptr, 0, k1, k2);
  recv.init(k1);  // initiator -> responder
  send.init(k2);  // responder -> initiator
  return true;
}

void pairing_code(const uint8_t h[32], char out[5]) {
  uint8_t buf[32 + 10], d[32];
  memcpy(buf, h, 32);
  memcpy(buf + 32, "kalit/pair", 10);
  crypto::sha256(buf, sizeof buf, d);
  const uint32_t v = ((uint32_t)d[0] << 24 | (uint32_t)d[1] << 16 | (uint32_t)d[2] << 8 | d[3]) % 10000u;
  out[0] = (char)('0' + v / 1000);
  out[1] = (char)('0' + (v / 100) % 10);
  out[2] = (char)('0' + (v / 10) % 10);
  out[3] = (char)('0' + v % 10);
  out[4] = 0;
}

}  // namespace kalit
