#include "vault.h"
#include <stdio.h>
#include <string.h>
#include "crypto.h"
#include "strength.h"

#ifndef KALIT_KDF_ITER
#define KALIT_KDF_ITER 100000
#endif

namespace kalit {

namespace {
GenSpec gen_spec(const AddParams& a) {
  GenSpec g;
  g.charset = a.gen_charset;
  g.length = a.generate_length;
  g.words = a.gen_words;
  return g;
}

constexpr size_t kSaltLen = 16;
constexpr size_t kBlobMax = 8 + 2 * 6 + 36 + kMaxSite + kMaxUser + kMaxTitle + kMaxPassword + 2 + kMaxNote + 1 + totp::kMaxSeed + 1 + 8 + crypto::kTagLen + 16;

// "%02d": 0..99 avvalgi "eNN" kalitlari bilan bir xil (orqaga moslik), 100..255 uch xonali ("e100").
void slot_key(int slot, char out[8]) { snprintf(out, 8, "e%02d", slot); }
// Master parol almashtirishda yangi kalit bilan shifrlangan nusxalar shu kalitlarda tayyorlanadi (AAD esa baribir "eNN").
void stage_key(int slot, char out[8]) { snprintf(out, 8, "n%02d", slot); }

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
}  // namespace

struct Vault::Plain {
  EntryMeta meta;
  char password[kMaxPassword + 1];
  char note[kMaxNote + 1];
  uint8_t totp[totp::kMaxSeed];  // meta.has_totp bo'lsa totp_len bayt amal qiladi
  size_t totp_len;
  void scrub() {
    memset(password, 0, sizeof password);
    memset(note, 0, sizeof note);
    memset(totp, 0, sizeof totp);
    totp_len = 0;
  }
};

Vault::Vault(Store& store, Rng& rng) : store_(store), rng_(rng) {}

void Vault::mark(int slot, bool on) {
  if (on) occupied_[slot >> 3] |= (uint8_t)(1u << (slot & 7));
  else occupied_[slot >> 3] &= (uint8_t)~(1u << (slot & 7));
}

void Vault::load() {
  memset(occupied_, 0, sizeof occupied_);
  uint8_t tmp[kBlobMax];
  size_t n = 0;
  recover_migration();
  state_ = store_.get("chk", tmp, sizeof tmp, &n) ? State::Locked : State::Factory;
  for (int i = 0; i < (int)kMaxEntries; i++) {
    char k[8];
    slot_key(i, k);
    if (store_.get(k, tmp, sizeof tmp, &n)) mark(i, true);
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
  for (size_t i = 0; i < kMaxEntries; i++) c += used((int)i) ? 1 : 0;
  return c;
}

Err Vault::onboard(const char* pw, size_t n) {
  if (state_ != State::Factory || n < kMinMaster || n > kMaxMaster) return Err::InvalidState;
  uint8_t salt[kSaltLen], chk[32];
  rng_.fill(salt, kSaltLen);
  if (!derive(reinterpret_cast<const uint8_t*>(pw), n, salt, enc_, chk)) return Err::Internal;
  // Yarim qolgan wipe (chk/salt o'chgan, eNN qolgan) qoldiqlari yangi vault'ning o'rnini egallamasin:
  // eski yozuvlar baribir o'qib bo'lmaydi (tuz yo'q), lekin sig'imni yeydi va flash'da yotadi.
  for (int i = 0; i < (int)kMaxEntries; i++) {
    char k[8];
    uint8_t tmp[kBlobMax];
    size_t got = 0;
    slot_key(i, k);
    if (store_.get(k, tmp, sizeof tmp, &got)) store_.erase(k);  // faqat bor bo'lsa: flash'ni bekorga eskirtirmaymiz
  }
  memset(occupied_, 0, sizeof occupied_);
  discard_staging();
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
  memset(occupied_, 0, sizeof occupied_);
  state_ = State::Factory;
  memset(enc_, 0, sizeof enc_);
  return Err::Wiped;
}

Err Vault::check_password(const char* pw, size_t n, uint8_t enc[32]) {
  uint8_t att = 0;
  size_t got = 0;
  if (!store_.get("att", &att, 1, &got) || got != 1) att = 0;  // fail-closed
  if (att == 0) return wipe();
  // Hisoblagich tekshiruvdan OLDIN kamayadi va yoziladi (elektr o'chirish hujumiga qarshi).
  att--;
  if (!store_.put("att", &att, 1)) return Err::Internal;

  uint8_t salt[kSaltLen], want[32], chk[32];
  const bool have = store_.get("salt", salt, kSaltLen, &got) && got == kSaltLen && store_.get("chk", want, 32, &got);
  bool derived = false;
  if (have && n <= kMaxMaster) {
    derived = derive(reinterpret_cast<const uint8_t*>(pw), n, salt, enc, chk);
    if (!derived) return Err::Internal;
  }
  if (!have || !derived || !ct_equal(chk, want, 32)) {
    memset(enc, 0, 32);
    return att == 0 ? wipe() : Err::BadPassword;
  }
  const uint8_t full = kMaxAttempts;
  if (!store_.put("att", &full, 1)) {
    memset(enc, 0, 32);
    return Err::Internal;
  }
  return Err::Ok;
}

Err Vault::unlock(const char* pw, size_t n) {
  if (state_ == State::Factory) return Err::InvalidState;
  if (state_ == State::Unlocked) return Err::Ok;
  uint8_t enc[32];
  const Err e = check_password(pw, n, enc);
  if (e != Err::Ok) return e;
  memcpy(enc_, enc, 32);
  memset(enc, 0, sizeof enc);
  state_ = State::Unlocked;
  return Err::Ok;
}

Err Vault::verify_master(const char* pw, size_t n) {
  if (state_ != State::Unlocked) return Err::Locked;
  uint8_t enc[32];
  const Err e = check_password(pw, n, enc);  // UNLOCK bilan bir xil hisoblagich / zavod holati qoidasi
  memset(enc, 0, sizeof enc);
  return e;
}

// Master parolni almashtirish: elektr uzilishiga chidamli, ikki bosqichli.
//  1) Tayyorlash: yangi tuz + yangi kalit; BARCHA yozuvlar eski kalit bilan o'qilib, yangi kalit bilan "nNN" kalitlariga
//     yoziladi, so'ng "nsalt"/"nchk". Bu vaqtda haqiqiy ma'lumotlar (eNN, salt, chk) tegilmagan: uzilsa recover_migration()
//     tayyorlangan nusxalarni o'chiradi va vault eski holatda qoladi.
//  2) Commit belgisi "mig" yoziladi (shundan keyin yangi holat haqiqat). So'ng nNN->eNN, nsalt->salt, nchk->chk nusxalanadi
//     va har biri nusxadan keyin o'chiriladi; oxirida "mig" o'chadi. Har qadam idempotent: uzilsa keyingi load()
//     recover_migration() orqali shu joydan davom ettiradi. Aralash (yarim ko'chgan) holat hech qachon ko'rinmaydi:
//     "mig" bor ekan load() har doim avval commit'ni tugatadi.
Err Vault::change_master(const char* new_pw, size_t n) {
  if (state_ != State::Unlocked) return Err::Locked;
  if (n < kMinMaster || n > kMaxMaster) return Err::InvalidState;
  uint8_t salt[kSaltLen], chk[32], new_enc[32];
  rng_.fill(salt, kSaltLen);
  if (!derive(reinterpret_cast<const uint8_t*>(new_pw), n, salt, new_enc, chk)) return Err::Internal;

  bool ok = true;
  for (int i = 0; ok && i < (int)kMaxEntries; i++) {
    if (!used(i)) continue;
    Plain p;
    ok = read_slot(i, &p) && write_slot(i, p, new_enc, true);
    p.scrub();
  }
  const uint8_t one = 1;
  ok = ok && store_.put("nsalt", salt, kSaltLen) && store_.put("nchk", chk, 32) && store_.put("mig", &one, 1);
  if (!ok) {
    discard_staging();
    memset(new_enc, 0, sizeof new_enc);
    return Err::Internal;
  }
  if (!commit_migration()) {
    // Commit yarim qoldi (NVS xatosi): RAM'dagi kalit endi ishonchsiz. Qulflaymiz; keyingi load() tugatadi.
    lock();
    memset(new_enc, 0, sizeof new_enc);
    return Err::Internal;
  }
  memset(enc_, 0, sizeof enc_);  // eski kalit RAM'dan o'chadi
  memcpy(enc_, new_enc, 32);
  memset(new_enc, 0, sizeof new_enc);
  return Err::Ok;
}

bool Vault::commit_migration() {
  uint8_t blob[kBlobMax];
  size_t n = 0;
  for (int i = 0; i < (int)kMaxEntries; i++) {
    char sk[8], ek[8];
    stage_key(i, sk);
    slot_key(i, ek);
    if (!store_.get(sk, blob, sizeof blob, &n)) continue;
    if (!store_.put(ek, blob, n)) return false;
    store_.erase(sk);
  }
  if (store_.get("nsalt", blob, kSaltLen, &n)) {
    if (!store_.put("salt", blob, n)) return false;
    store_.erase("nsalt");
  }
  if (store_.get("nchk", blob, 32, &n)) {
    if (!store_.put("chk", blob, n)) return false;
    store_.erase("nchk");
  }
  store_.erase("mig");
  return true;
}

void Vault::discard_staging() {
  uint8_t blob[kBlobMax];
  size_t n = 0;
  for (int i = 0; i < (int)kMaxEntries; i++) {
    char sk[8];
    stage_key(i, sk);
    if (store_.get(sk, blob, sizeof blob, &n)) store_.erase(sk);
  }
  if (store_.get("nsalt", blob, sizeof blob, &n)) store_.erase("nsalt");
  if (store_.get("nchk", blob, sizeof blob, &n)) store_.erase("nchk");
  if (store_.get("mig", blob, sizeof blob, &n)) store_.erase("mig");
}

void Vault::recover_migration() {
  uint8_t flag[4];
  size_t n = 0;
  if (store_.get("mig", flag, sizeof flag, &n)) {
    commit_migration();  // yangi holat haqiqat: tugatamiz (xato bo'lsa "mig" qoladi, keyingi yuklashda yana urinadi)
  } else {
    discard_staging();  // commit'gacha uzilgan: eski vault butun, yarim nusxalar o'chadi
  }
}

void Vault::lock() {
  if (state_ == State::Unlocked) state_ = State::Locked;
  memset(enc_, 0, sizeof enc_);
}

bool Vault::read_slot(int slot, Plain* out) {
  char key[8];
  slot_key(slot, key);
  static uint8_t blob[kBlobMax], pt[kBlobMax];  // statik: stack'ni tejaydi (bitta oqim); pt har chiqishda nollanadi
  size_t n = 0;
  if (!store_.get(key, blob, sizeof blob, &n) || n < 8 + crypto::kTagLen) return false;
  uint64_t nonce = 0;
  for (int i = 0; i < 8; i++) nonce |= (uint64_t)blob[i] << (8 * i);
  size_t pl = 0;
  if (!crypto::aead_decrypt(enc_, nonce, reinterpret_cast<const uint8_t*>(key), strlen(key), blob + 8, n - 8, pt,
                            sizeof pt, &pl))
    return false;
  // pt: id(36) | up to 8 | u16-prefiksli: site, username, title, password
  size_t o = 0;
  if (pl < 36 + 8) {
    memset(pt, 0, sizeof pt);
    return false;
  }
  memset(out, 0, sizeof *out);
  memcpy(out->meta.id, pt, 36);
  o = 36;
  for (int i = 0; i < 8; i++) out->meta.updated_at |= (uint64_t)pt[o + i] << (8 * i);
  o += 8;
  char* dst[4] = {out->meta.site, out->meta.username, out->meta.title, out->password};
  const size_t cap[4] = {kMaxSite, kMaxUser, kMaxTitle, kMaxPassword};
  for (int f = 0; f < 4; f++) {
    if (o + 2 > pl) {
      memset(pt, 0, sizeof pt);
      return false;
    }
    const size_t len = pt[o] | ((size_t)pt[o + 1] << 8);
    o += 2;
    if (len > cap[f] || o + len > pl) {
      memset(pt, 0, sizeof pt);
      return false;
    }
    memcpy(dst[f], pt + o, len);
    o += len;
  }
  // Ixtiyoriy oxirgi bayt: kind (0 web, 1 secret). Eski yozuvlarda yo'q = web (orqaga moslik).
  out->meta.kind = EntryKind::Web;
  bool ok = true;
  if (o < pl) {
    if (pt[o] > 1) ok = false;
    out->meta.kind = pt[o] == 1 ? EntryKind::Secret : EntryKind::Web;
    o++;
  }
  // Ixtiyoriy eslatma (v0.8): u16 uzunlik + matn, kind'dan keyin. Eski yozuvlarda yo'q = bo'sh.
  if (ok && o < pl) {
    if (o + 2 > pl) ok = false;
    else {
      const size_t len = pt[o] | ((size_t)pt[o + 1] << 8);
      o += 2;
      if (len > kMaxNote || o + len > pl) ok = false;
      else {
        memcpy(out->note, pt + o, len);
        out->meta.has_note = len > 0;
        o += len;
      }
    }
  }
  // Ixtiyoriy TOTP seed (v0.9): u8 uzunlik + xom baytlar, eslatmadan keyin (eslatma bo'sh bo'lsa ham uzunlik 0 yoziladi).
  // Uzunlik 0 faqat ortidan bayroq bayti kelsa yaroqli.
  if (ok && o < pl) {
    const size_t len = pt[o++];
    if (len == 0) ok = o < pl;
    else if (len < totp::kMinSeed || len > totp::kMaxSeed || o + len > pl) ok = false;
    else {
      memcpy(out->totp, pt + o, len);
      out->totp_len = len;
      out->meta.has_totp = true;
      o += len;
    }
  }
  // Ixtiyoriy bayroq bayti (v0.12): faqat bitta va faqat 1 = autofill tasdig'i o'chirilgan. Boshqasi: yozuv rad.
  if (ok && o < pl) {
    if (o + 1 != pl || pt[o] != 1) ok = false;
    else out->meta.no_fill_confirm = true;
  }
  memset(pt, 0, sizeof pt);
  return ok;
}

bool Vault::write_slot(int slot, const Plain& p, const uint8_t* key_enc, bool staged) {
  char key[8], skey[8];
  slot_key(slot, key);  // AAD doim "eNN"
  stage_key(slot, skey);
  static uint8_t pt[kBlobMax], blob[kBlobMax];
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
  pt[o++] = (uint8_t)p.meta.kind;
  const size_t nn = strlen(p.note);
  const bool flag = p.meta.no_fill_confirm;
  if (nn > 0 || p.totp_len > 0 || flag) {  // uchalasi ham yo'q bo'lsa baytlar yozilmaydi: eski format bilan bir xil
    pt[o++] = (uint8_t)(nn & 0xff);
    pt[o++] = (uint8_t)(nn >> 8);
    memcpy(pt + o, p.note, nn);
    o += nn;
  }
  if (p.totp_len > 0 || flag) {
    pt[o++] = (uint8_t)p.totp_len;
    memcpy(pt + o, p.totp, p.totp_len);
    o += p.totp_len;
  }
  if (flag) pt[o++] = 1;
  uint8_t nonce_bytes[8];
  rng_.fill(nonce_bytes, 8);
  uint64_t nonce = 0;
  for (int i = 0; i < 8; i++) nonce |= (uint64_t)nonce_bytes[i] << (8 * i);
  memcpy(blob, nonce_bytes, 8);
  const size_t r = crypto::aead_encrypt(key_enc, nonce, reinterpret_cast<const uint8_t*>(key), strlen(key), pt, o,
                                        blob + 8, sizeof blob - 8);
  memset(pt, 0, sizeof pt);
  const bool stored = r != 0 && store_.put(staged ? skey : key, blob, 8 + r);
  memset(blob, 0, sizeof blob);
  return stored;
}

bool Vault::next(size_t* cursor, EntryMeta* out) {
  if (state_ != State::Unlocked) return false;
  while (*cursor < kMaxEntries) {
    const int slot = (int)(*cursor)++;
    if (!used(slot)) continue;
    Plain p;
    if (read_slot(slot, &p)) {
      *out = p.meta;
      p.scrub();
      return true;
    }
  }
  return false;
}

Err Vault::locate(const char* id, size_t n, int* slot) {
  if (state_ != State::Unlocked) return Err::Locked;
  if (n != 36) return Err::NotFound;
  for (int i = 0; i < (int)kMaxEntries; i++) {
    if (!used(i)) continue;
    Plain p;
    if (read_slot(i, &p) && memcmp(p.meta.id, id, 36) == 0) {
      p.scrub();
      *slot = i;
      return Err::Ok;
    }
  }
  return Err::NotFound;
}

Err Vault::audit(size_t cursor, AuditItem* items, size_t max, size_t* n_items, size_t* next_cursor, bool* more,
                 AuditSummary* summary) {
  *n_items = 0;
  *more = false;
  *summary = AuditSummary();
  if (state_ != State::Unlocked) return Err::Locked;
  // Parollar RAMda yalpi saqlanmaydi: har yozuv uchun faqat 8 baytlik kalitli xesh (kalit shu chaqiruvga xos, tashlanadi)
  // va "zaif" biti. Statik: stack'ni tejaydi (bitta oqim); chiqishda nollanadi.
  static uint8_t tags[kMaxEntries][8];
  static uint8_t weak[kMaxEntries], dup[kMaxEntries];
  uint8_t key[16];
  rng_.fill(key, sizeof key);
  Err result = Err::Ok;
  for (size_t i = 0; i < kMaxEntries; i++) {
    weak[i] = dup[i] = 0;
    if (!used((int)i)) continue;
    Plain p;
    if (!read_slot((int)i, &p)) {
      result = Err::Internal;  // shifrlangan yozuv o'qilmadi: to'liq bo'lmagan natijani "toza" deb bermaymiz
      break;
    }
    const size_t n = strlen(p.password);
    uint8_t mac[crypto::kHashLen];
    crypto::hmac_sha256(key, sizeof key, reinterpret_cast<const uint8_t*>(p.password), n, mac);
    memcpy(tags[i], mac, sizeof tags[i]);
    weak[i] = password_is_weak(p.password, n) ? 1 : 0;
    p.scrub();
    memset(mac, 0, sizeof mac);
  }
  memset(key, 0, sizeof key);
  if (result == Err::Ok) {
    for (size_t i = 0; i < kMaxEntries; i++) {
      if (!used((int)i)) continue;
      summary->total++;
      for (size_t j = i + 1; j < kMaxEntries; j++)
        if (used((int)j) && memcmp(tags[i], tags[j], sizeof tags[i]) == 0) dup[i] = dup[j] = 1;
    }
    size_t n = 0;
    for (size_t i = 0; i < kMaxEntries; i++) {
      if (!used((int)i)) continue;
      if (dup[i]) summary->duplicates++;
      if (weak[i]) summary->weak++;
      if (i < cursor || !(dup[i] || weak[i])) continue;
      if (n == max) {
        if (!*more) {
          *more = true;
          *next_cursor = i;
        }
        continue;
      }
      Plain p;
      if (!read_slot((int)i, &p)) {
        result = Err::Internal;
        break;
      }
      memcpy(items[n].id, p.meta.id, sizeof items[n].id);
      items[n].duplicate = dup[i] != 0;
      items[n].weak = weak[i] != 0;
      p.scrub();
      n++;
    }
    *n_items = n;
  }
  memset(tags, 0, sizeof tags);
  memset(weak, 0, sizeof weak);
  memset(dup, 0, sizeof dup);
  if (result != Err::Ok) {
    *n_items = 0;
    *more = false;
    *summary = AuditSummary();
  }
  return result;
}

Err Vault::find(const char* id, size_t n, EntryMeta* out) {
  int slot;
  Err e = locate(id, n, &slot);
  if (e != Err::Ok) return e;
  Plain p;
  if (!read_slot(slot, &p)) return Err::Internal;
  *out = p.meta;
  p.scrub();
  return Err::Ok;
}

Err Vault::check_add(const AddParams& a) const {
  if (state_ != State::Unlocked) return Err::Locked;
  const size_t ns = strlen(a.site), nu = strlen(a.username), nt = a.title ? strlen(a.title) : 0;
  const bool secret = a.kind == EntryKind::Secret;
  if (count() >= kMaxEntries || ns > kMaxSite || nu > kMaxUser || nt > kMaxTitle || ns + nu + nt > kMetaBudget)
    return Err::InvalidState;
  if (secret ? (ns != 0 || nt == 0) : (ns == 0 || nu == 0)) return Err::InvalidState;
  if (secret && a.no_fill_confirm) return Err::InvalidState;  // sirlarda autofill yo'q
  const size_t np = a.password ? strlen(a.password) : 0;
  if (a.password && (np == 0 || np > kMaxPassword)) return Err::InvalidState;
  if (a.note && strlen(a.note) > kMaxNote) return Err::InvalidState;
  if (a.totp && (a.totp_len < totp::kMinSeed || a.totp_len > totp::kMaxSeed)) return Err::InvalidState;
  if (!a.password && !gen_valid(gen_spec(a))) return Err::InvalidState;
  return Err::Ok;
}

Err Vault::add(const AddParams& a, EntryMeta* out) {
  const Err check = check_add(a);
  if (check != Err::Ok) return check;
  const size_t ns = strlen(a.site), nu = strlen(a.username), nt = a.title ? strlen(a.title) : 0;
  const size_t np = a.password ? strlen(a.password) : 0;

  int slot = 0;
  while (used(slot)) slot++;
  Plain p;
  memset(&p, 0, sizeof p);
  p.meta.kind = a.kind;
  p.meta.updated_at = a.now;
  p.meta.no_fill_confirm = a.no_fill_confirm;
  make_uuid(rng_, p.meta.id);
  memcpy(p.meta.site, a.site, ns);
  memcpy(p.meta.username, a.username, nu);
  if (nt) memcpy(p.meta.title, a.title, nt);
  if (a.password) memcpy(p.password, a.password, np);
  else if (gen_password(rng_, gen_spec(a), p.password, sizeof p.password) == 0) return Err::Internal;
  if (a.note) {
    snprintf(p.note, sizeof p.note, "%s", a.note);
    p.meta.has_note = p.note[0] != 0;
  }
  if (a.totp) {
    memcpy(p.totp, a.totp, a.totp_len);
    p.totp_len = a.totp_len;
    p.meta.has_totp = true;
  }
  const bool ok = write_slot(slot, p, enc_, false);
  p.scrub();
  if (!ok) return Err::Internal;
  mark(slot, true);
  *out = p.meta;
  return Err::Ok;
}

Err Vault::check_update(const char* id, size_t n, const UpdateParams& u, EntryMeta* cur) {
  int slot;
  Err e = locate(id, n, &slot);
  if (e != Err::Ok) return e;
  Plain p;
  if (!read_slot(slot, &p)) return Err::Internal;
  *cur = p.meta;
  p.scrub();
  const bool edits = u.title || u.username || u.password || u.note || u.has_totp;
  if (!edits && !u.has_fill_confirm) return Err::InvalidState;
  const size_t nu = u.username ? strlen(u.username) : strlen(cur->username);
  const size_t nt = u.title ? strlen(u.title) : strlen(cur->title);
  const bool secret = cur->kind == EntryKind::Secret;
  const bool wants_off = u.has_fill_confirm && !u.fill_confirm;
  if (wants_off && secret) return Err::InvalidState;
  // Tasdiqni o'chirish yolg'iz keladi: nom/login almashtirib, tasdiq ekranida boshqa yozuvdek ko'rsatib bo'lmasin.
  if (wants_off && !cur->no_fill_confirm && edits) return Err::InvalidState;
  if (u.username && ((nu == 0 && !secret) || nu > kMaxUser)) return Err::InvalidState;
  if (u.title && (nt > kMaxTitle || (secret && nt == 0))) return Err::InvalidState;
  if (u.password && (strlen(u.password) == 0 || strlen(u.password) > kMaxPassword)) return Err::InvalidState;
  if (u.note && strlen(u.note) > kMaxNote) return Err::InvalidState;
  if (u.has_totp && u.totp_len != 0 && (!u.totp || u.totp_len < totp::kMinSeed || u.totp_len > totp::kMaxSeed))
    return Err::InvalidState;
  if (strlen(cur->site) + nu + nt > kMetaBudget) return Err::InvalidState;
  return Err::Ok;
}

Err Vault::update(const char* id, size_t n, const UpdateParams& u, EntryMeta* out) {
  EntryMeta cur;
  Err e = check_update(id, n, u, &cur);
  if (e != Err::Ok) return e;
  int slot;
  e = locate(id, n, &slot);
  if (e != Err::Ok) return e;
  Plain p;
  if (!read_slot(slot, &p)) return Err::Internal;
  if (u.username) snprintf(p.meta.username, sizeof p.meta.username, "%s", u.username);
  if (u.title) snprintf(p.meta.title, sizeof p.meta.title, "%s", u.title);
  if (u.password) snprintf(p.password, sizeof p.password, "%s", u.password);
  if (u.note) {
    snprintf(p.note, sizeof p.note, "%s", u.note);
    p.meta.has_note = p.note[0] != 0;
  }
  if (u.has_totp) {
    memset(p.totp, 0, sizeof p.totp);
    p.totp_len = u.totp_len;
    if (u.totp_len) memcpy(p.totp, u.totp, u.totp_len);
    p.meta.has_totp = u.totp_len > 0;
  }
  if (u.has_fill_confirm) p.meta.no_fill_confirm = !u.fill_confirm;
  if (u.has_now) p.meta.updated_at = u.now;
  const bool ok = write_slot(slot, p, enc_, false);  // bitta kalitga atomik put: eskisi yoki yangisi
  p.scrub();
  if (!ok) return Err::Internal;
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
    p.scrub();
    return Err::Internal;
  }
  strcpy(user, p.meta.username);
  strcpy(pass, p.password);
  p.scrub();
  return Err::Ok;
}

Err Vault::note(const char* id, size_t n, char* out, size_t cap) {
  int slot;
  Err e = locate(id, n, &slot);
  if (e != Err::Ok) return e;
  Plain p;
  if (!read_slot(slot, &p)) return Err::Internal;
  if (!p.meta.has_note) {
    p.scrub();
    return Err::InvalidState;
  }
  if (strlen(p.note) + 1 > cap) {
    p.scrub();
    return Err::Internal;
  }
  strcpy(out, p.note);
  p.scrub();
  return Err::Ok;
}

Err Vault::totp_seed(const char* id, size_t n, uint8_t seed[totp::kMaxSeed], size_t* seed_len, EntryMeta* meta) {
  int slot;
  Err e = locate(id, n, &slot);
  if (e != Err::Ok) return e;
  Plain p;
  if (!read_slot(slot, &p)) return Err::Internal;
  if (!p.meta.has_totp) {
    p.scrub();
    return Err::InvalidState;
  }
  memcpy(seed, p.totp, p.totp_len);
  *seed_len = p.totp_len;
  if (meta) *meta = p.meta;
  p.scrub();
  return Err::Ok;
}

Err Vault::remove(const char* id, size_t n) {
  int slot;
  Err e = locate(id, n, &slot);
  if (e != Err::Ok) return e;
  char key[8];
  slot_key(slot, key);
  store_.erase(key);
  mark(slot, false);
  return Err::Ok;
}

}  // namespace kalit
