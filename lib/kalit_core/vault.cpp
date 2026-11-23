#include "vault.h"
#include <stdio.h>
#include <string.h>
#include "crypto.h"

#ifndef KALIT_KDF_ITER
#define KALIT_KDF_ITER 100000
#endif

namespace kalit {

namespace {
const char kCharset[] = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789!@#$%^&*-_=+";
constexpr size_t kCharsetLen = sizeof kCharset - 1;
constexpr size_t kSaltLen = 16;
constexpr size_t kBlobMax = 8 + 2 * 6 + 36 + kMaxSite + kMaxUser + kMaxTitle + kMaxPassword + 8 + crypto::kTagLen + 16;

void slot_key(int slot, char out[8]) { snprintf(out, 8, "e%02d", slot); }

bool ct_equal(const uint8_t* a, const uint8_t* b, size_t n) {
  uint8_t d = 0;
  for (size_t i = 0; i < n; i++) d |= (uint8_t)(a[i] ^ b[i]);
  return d == 0;
}

bool derive(const uint8_t* pw, size_t n, const uint8_t salt[kSaltLen], uint8_t enc[32], uint8_t chk[32]) {
  uint8_t mk[32];
  if (!crypto::pbkdf2_sha256(pw, n, salt, kSaltLen, KALIT_KDF_ITER, mk, 32)) return false;
  crypto::hmac_sha256(mk, 32, reinterpret_cast<const uint8_t*>("kalit/enc"), 9, enc);
  crypto::hmac_sha256(mk, 32, reinterpret_cast<const uint8_t*>("kalit/chk"), 9, chk);
  memset(mk, 0, sizeof mk);
  return true;
}

void make_uuid(Rng& rng, char out[37]) {
  uint8_t b[16];
  rng.fill(b, 16);
  b[6] = (uint8_t)((b[6] & 0x0f) | 0x40);
  b[8] = (uint8_t)((b[8] & 0x3f) | 0x80);
  static const char hexd[] = "0123456789abcdef";
  size_t o = 0;
  for (int i = 0; i < 16; i++) {
    if (i == 4 || i == 6 || i == 8 || i == 10) out[o++] = '-';
    out[o++] = hexd[b[i] >> 4];
    out[o++] = hexd[b[i] & 15];
  }
  out[o] = 0;
}

void generate_password(Rng& rng, size_t len, char* out) {
  const uint8_t limit = (uint8_t)(256 - (256 % kCharsetLen));  // modulo bias'siz
  size_t n = 0;
  uint8_t buf[32];
  while (n < len) {
    rng.fill(buf, sizeof buf);
    for (size_t i = 0; i < sizeof buf && n < len; i++)
      if (buf[i] < limit) out[n++] = kCharset[buf[i] % kCharsetLen];
  }
  out[len] = 0;
}
}  // namespace

struct Vault::Plain {
  EntryMeta meta;
  char password[kMaxPassword + 1];
};

Vault::Vault(Store& store, Rng& rng) : store_(store), rng_(rng) {}

void Vault::load() {
  occupied_ = 0;
  uint8_t tmp[kBlobMax];
  size_t n = 0;
  state_ = store_.get("chk", tmp, sizeof tmp, &n) ? State::Locked : State::Factory;
  for (int i = 0; i < (int)kMaxEntries; i++) {
    char k[8];
    slot_key(i, k);
    if (store_.get(k, tmp, sizeof tmp, &n)) occupied_ |= (1u << i);
  }
}

int Vault::attempts_left() const {
  uint8_t a;
  size_t n;
  if (state_ == State::Factory) return kMaxAttempts;
  return store_.get("att", &a, 1, &n) && n == 1 ? a : 0;  // chk bor, att yo'q = wipe yarim qolgan: 0
}

size_t Vault::count() const {
  size_t c = 0;
  for (uint32_t m = occupied_; m; m &= m - 1) c++;
  return c;
}

Err Vault::onboard(const char* pw, size_t n) {
  if (state_ != State::Factory || n < kMinMaster || n > kMaxMaster) return Err::InvalidState;
  uint8_t salt[kSaltLen], chk[32];
  rng_.fill(salt, kSaltLen);
  if (!derive(reinterpret_cast<const uint8_t*>(pw), n, salt, enc_, chk)) return Err::Internal;
  const uint8_t att = kMaxAttempts;
  if (!store_.put("salt", salt, kSaltLen) || !store_.put("att", &att, 1) || !store_.put("chk", chk, 32))
    return Err::Internal;
  state_ = State::Unlocked;
  return Err::Ok;
}

Err Vault::wipe() {
  // Tekshiruv qiymati va tuz birinchi o'chadi: eraseAll o'rtasida elektr uzilsa ham parol tekshirib bo'lmaydi.
  store_.erase("chk");
  store_.erase("salt");
  store_.eraseAll();  // zavod holati: vault, pin'lar, qurilma kaliti
  occupied_ = 0;
  state_ = State::Factory;
  memset(enc_, 0, sizeof enc_);
  return Err::Wiped;
}

Err Vault::unlock(const char* pw, size_t n) {
  if (state_ == State::Factory) return Err::InvalidState;
  if (state_ == State::Unlocked) return Err::Ok;
  uint8_t att = 0;
  size_t got = 0;
  if (!store_.get("att", &att, 1, &got) || got != 1) att = 0;  // fail-closed
  if (att == 0) return wipe();
  // Hisoblagich tekshiruvdan OLDIN kamayadi va yoziladi (elektr o'chirish hujumiga qarshi).
  att--;
  if (!store_.put("att", &att, 1)) return Err::Internal;

  uint8_t salt[kSaltLen], want[32], enc[32], chk[32];
  const bool have = store_.get("salt", salt, kSaltLen, &got) && got == kSaltLen && store_.get("chk", want, 32, &got);
  bool derived = false;
  if (have && n <= kMaxMaster) {
    derived = derive(reinterpret_cast<const uint8_t*>(pw), n, salt, enc, chk);
    if (!derived) return Err::Internal;
  }
  if (!have || !derived || !ct_equal(chk, want, 32)) {
    return att == 0 ? wipe() : Err::BadPassword;
  }
  const uint8_t full = kMaxAttempts;
  if (!store_.put("att", &full, 1)) return Err::Internal;
  memcpy(enc_, enc, 32);
  state_ = State::Unlocked;
  return Err::Ok;
}

void Vault::lock() {
  if (state_ == State::Unlocked) state_ = State::Locked;
  memset(enc_, 0, sizeof enc_);
}

bool Vault::read_slot(int slot, Plain* out) {
  char key[8];
  slot_key(slot, key);
  uint8_t blob[kBlobMax];
  size_t n = 0;
  if (!store_.get(key, blob, sizeof blob, &n) || n < 8 + crypto::kTagLen) return false;
  uint64_t nonce = 0;
  for (int i = 0; i < 8; i++) nonce |= (uint64_t)blob[i] << (8 * i);
  uint8_t pt[kBlobMax];
  size_t pl = 0;
  if (!crypto::aead_decrypt(enc_, nonce, reinterpret_cast<const uint8_t*>(key), strlen(key), blob + 8, n - 8, pt,
                            sizeof pt, &pl))
    return false;
  // pt: id(36) | up to 8 | u16-prefiksli: site, username, title, password
  size_t o = 0;
  if (pl < 36 + 8) return false;
  memset(out, 0, sizeof *out);
  memcpy(out->meta.id, pt, 36);
  o = 36;
  for (int i = 0; i < 8; i++) out->meta.updated_at |= (uint64_t)pt[o + i] << (8 * i);
  o += 8;
  char* dst[4] = {out->meta.site, out->meta.username, out->meta.title, out->password};
  const size_t cap[4] = {kMaxSite, kMaxUser, kMaxTitle, kMaxPassword};
  for (int f = 0; f < 4; f++) {
    if (o + 2 > pl) return false;
    const size_t len = pt[o] | ((size_t)pt[o + 1] << 8);
    o += 2;
    if (len > cap[f] || o + len > pl) return false;
    memcpy(dst[f], pt + o, len);
    o += len;
  }
  memset(pt, 0, sizeof pt);
  return true;
}

bool Vault::write_slot(int slot, const Plain& p) {
  char key[8];
  slot_key(slot, key);
  uint8_t pt[kBlobMax], blob[kBlobMax];
  size_t o = 0;
  memcpy(pt, p.meta.id, 36);
  o = 36;
  for (int i = 0; i < 8; i++) pt[o++] = (uint8_t)(p.meta.updated_at >> (8 * i));
  const char* src[4] = {p.meta.site, p.meta.username, p.meta.title, p.password};
  for (int f = 0; f < 4; f++) {
    const size_t len = strlen(src[f]);
    pt[o++] = (uint8_t)(len & 0xff);
    pt[o++] = (uint8_t)(len >> 8);
    memcpy(pt + o, src[f], len);
    o += len;
  }
  uint8_t nonce_bytes[8];
  rng_.fill(nonce_bytes, 8);
  uint64_t nonce = 0;
  for (int i = 0; i < 8; i++) nonce |= (uint64_t)nonce_bytes[i] << (8 * i);
  memcpy(blob, nonce_bytes, 8);
  const size_t r = crypto::aead_encrypt(enc_, nonce, reinterpret_cast<const uint8_t*>(key), strlen(key), pt, o,
                                        blob + 8, sizeof blob - 8);
  memset(pt, 0, sizeof pt);
  return r != 0 && store_.put(key, blob, 8 + r);
}

bool Vault::next(size_t* cursor, EntryMeta* out) {
  if (state_ != State::Unlocked) return false;
  while (*cursor < kMaxEntries) {
    const int slot = (int)(*cursor)++;
    if (!(occupied_ & (1u << slot))) continue;
    Plain p;
    if (read_slot(slot, &p)) {
      *out = p.meta;
      memset(p.password, 0, sizeof p.password);
      return true;
    }
  }
  return false;
}

Err Vault::locate(const char* id, size_t n, int* slot) {
  if (state_ != State::Unlocked) return Err::Locked;
  if (n != 36) return Err::NotFound;
  for (int i = 0; i < (int)kMaxEntries; i++) {
    if (!(occupied_ & (1u << i))) continue;
    Plain p;
    if (read_slot(i, &p) && memcmp(p.meta.id, id, 36) == 0) {
      memset(p.password, 0, sizeof p.password);
      *slot = i;
      return Err::Ok;
    }
  }
  return Err::NotFound;
}

Err Vault::find(const char* id, size_t n, EntryMeta* out) {
  int slot;
  Err e = locate(id, n, &slot);
  if (e != Err::Ok) return e;
  Plain p;
  if (!read_slot(slot, &p)) return Err::Internal;
  *out = p.meta;
  memset(p.password, 0, sizeof p.password);
  return Err::Ok;
}

Err Vault::check_add(const AddParams& a) const {
  if (state_ != State::Unlocked) return Err::Locked;
  const size_t ns = strlen(a.site), nu = strlen(a.username), nt = a.title ? strlen(a.title) : 0;
  if (count() >= kMaxEntries || ns == 0 || nu == 0 || ns > kMaxSite || nu > kMaxUser || nt > kMaxTitle ||
      ns + nu + nt > kMetaBudget)
    return Err::InvalidState;
  const size_t np = a.password ? strlen(a.password) : 0;
  if (a.password && (np == 0 || np > kMaxPassword)) return Err::InvalidState;
  if (!a.password && (a.generate_length < 12 || a.generate_length > 64)) return Err::InvalidState;
  return Err::Ok;
}

Err Vault::add(const AddParams& a, EntryMeta* out) {
  const Err check = check_add(a);
  if (check != Err::Ok) return check;
  const size_t ns = strlen(a.site), nu = strlen(a.username), nt = a.title ? strlen(a.title) : 0;
  const size_t np = a.password ? strlen(a.password) : 0;

  int slot = 0;
  while (occupied_ & (1u << slot)) slot++;
  Plain p;
  memset(&p, 0, sizeof p);
  make_uuid(rng_, p.meta.id);
  memcpy(p.meta.site, a.site, ns);
  memcpy(p.meta.username, a.username, nu);
  if (nt) memcpy(p.meta.title, a.title, nt);
  if (a.password) memcpy(p.password, a.password, np);
  else generate_password(rng_, a.generate_length, p.password);
  const bool ok = write_slot(slot, p);
  memset(p.password, 0, sizeof p.password);
  if (!ok) return Err::Internal;
  occupied_ |= (1u << slot);
  *out = p.meta;
  return Err::Ok;
}

Err Vault::credential(const char* id, size_t n, char* user, size_t ucap, char* pass, size_t pcap) {
  int slot;
  Err e = locate(id, n, &slot);
  if (e != Err::Ok) return e;
  Plain p;
  if (!read_slot(slot, &p)) return Err::Internal;
  if (strlen(p.meta.username) + 1 > ucap || strlen(p.password) + 1 > pcap) {
    memset(p.password, 0, sizeof p.password);
    return Err::Internal;
  }
  strcpy(user, p.meta.username);
  strcpy(pass, p.password);
  memset(p.password, 0, sizeof p.password);
  return Err::Ok;
}

Err Vault::remove(const char* id, size_t n) {
  int slot;
  Err e = locate(id, n, &slot);
  if (e != Err::Ok) return e;
  char key[8];
  slot_key(slot, key);
  store_.erase(key);
  occupied_ &= ~(1u << slot);
  return Err::Ok;
}

}  // namespace kalit
