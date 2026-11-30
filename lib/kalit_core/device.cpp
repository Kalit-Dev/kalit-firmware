#include "device.h"
#include <stdio.h>
#include <string.h>
#include "domain.h"
#include "textfit.h"
#include "totp.h"

namespace kalit {

namespace {

// ---- Shifrlangan zaxira (protokol v0.6) ----
constexpr size_t kMinPassphrase = 10, kMaxPassphrase = 128;
constexpr uint32_t kBackupIter = 200000;  // EXPORT_BEGIN; RESTORE_BEGIN 100000..1000000 ni qabul qiladi
constexpr uint32_t kMinRestoreIter = 100000, kMaxRestoreIter = 1000000;
constexpr size_t kBackupSalt = 16;
/// Ochiq yozuv CBOR'i eng ko'pi: map(1) + "s"/"u" (2+3+256 har biri) + "p" (2+3+512) + "t" (2+2+64) + "k" (2+1)
/// + "n" (2+3+1024, v0.8) + "o" (2+2+64, v0.9) + "c" (2+1, v0.12) = 2211 bayt.
constexpr size_t kBackupPlainMax = 1 + 2 * (2 + 3 + kMaxSite) + (2 + 3 + kMaxPassword) + (2 + 2 + kMaxTitle) + 3 +
                                   (2 + 3 + kMaxNote) + (2 + 2 + totp::kMaxSeed) + 3;
constexpr size_t kBackupBlobMax = kBackupPlainMax + crypto::kTagLen;  // 2227

uint8_t g_plain[kBackupPlainMax + 8];  // ochiq yozuv: har ishlatilgandan keyin nolga yoziladi
uint8_t g_blob[kBackupBlobMax + 8];
struct Rec {
  char site[kMaxSite + 1], user[kMaxUser + 1], pass[kMaxPassword + 1], title[kMaxTitle + 1], note[kMaxNote + 1];
  uint8_t totp[totp::kMaxSeed];  // zaxiradagi seed (v0.9)
};
Rec g_rec;

void wipe_scratch() {
  memset(g_plain, 0, sizeof g_plain);
  memset(g_blob, 0, sizeof g_blob);
  memset(&g_rec, 0, sizeof g_rec);
}

/// Nonce = 4 nol bayt || u64 big-endian index. crypto API counter'ni little-endian yozadi, shuning uchun bayt tartibi teskarilanadi.
uint64_t nonce_counter(uint32_t index) {
  uint64_t r = 0;
  for (int i = 0; i < 8; i++) r |= (uint64_t)((uint8_t)((uint64_t)index >> (8 * (7 - i)))) << (8 * i);
  return r;
}

/// AAD = "KALITBK1" || u32 BE count || u32 BE index.
void backup_aad(uint32_t count, uint32_t index, uint8_t aad[16]) {
  memcpy(aad, "KALITBK1", 8);
  for (int i = 0; i < 4; i++) {
    aad[8 + i] = (uint8_t)(count >> (8 * (3 - i)));
    aad[12 + i] = (uint8_t)(index >> (8 * (3 - i)));
  }
}

bool no_nul_copy(const Str& s, char* dst, size_t cap) {
  if (!s.set() || s.n >= cap || memchr(s.p, 0, s.n)) return false;
  memcpy(dst, s.p, s.n);
  dst[s.n] = 0;
  return true;
}

// Handshake'dan keyingi so'rov parametrlari NUL bilan tugaydigan nusxalar sifatida saqlanadi
// (so'rov bufer'i javob va hodisalar yuborilganda qayta ishlatiladi).
struct Params {
  char cmd[24];
  char origin[2049];
  char site[kMaxSite + 1];
  char username[kMaxUser + 1];
  char title[kMaxTitle + 1];
  char password[kMaxPassword + 1];
  char note[kMaxNote + 1];
  char master[kMaxMaster + 1];
  char entry_id[64];
  char old_master[kMaxMaster + 1];
  char new_master[kMaxMaster + 1];
  char kind[16];
  char passphrase[kMaxPassphrase + 1];
};

bool copy_str(const Str& s, char* dst, size_t cap) {
  if (!s.set()) {
    dst[0] = 0;
    return true;
  }
  if (s.n >= cap || memchr(s.p, 0, s.n)) return false;
  memcpy(dst, s.p, s.n);
  dst[s.n] = 0;
  return true;
}

/// TOTP seed'ning mahalliy nusxasi: r.totp so'rov bufer'iga (ct_) qaraydi, confirm() esa uni bosib ketadi.
/// kMaxSeed dan uzun seed ko'chirilmaydi: chaqiruvchi asl uzunlikni uzatadi, vault uni o'qimasdan rad etadi.
/// Destruktor har qanday chiqishda nolga yozadi (volatile: kompilyator o'chirib yubormasin).
struct SeedCopy {
  uint8_t b[totp::kMaxSeed] = {};
  explicit SeedCopy(const Str& s) {
    if (s.set() && s.n <= sizeof b) memcpy(b, s.p, s.n);
  }
  ~SeedCopy() {
    volatile uint8_t* v = b;
    for (size_t i = 0; i < sizeof b; i++) v[i] = 0;
  }
};

const char* state_name(Vault::State s) {
  switch (s) {
    case Vault::State::Factory: return "FACTORY";
    case Vault::State::Locked: return "LOCKED";
    case Vault::State::Unlocked: return "UNLOCKED";
  }
  return "FACTORY";
}

const char* kind_name(EntryKind k) { return k == EntryKind::Secret ? "secret" : "web"; }

/// Yozuv metasi: {id, kind, site, username, title?, updatedAt, hasNote?, hasTotp?, fillConfirm?}. Secret uchun site = "".
/// fillConfirm faqat false sifatida (tasdiq o'chirilgan) yuboriladi; yo'q = tasdiq so'raladi.
void write_meta(CborWriter& w, const EntryMeta& m) {
  w.map(5 + (m.title[0] ? 1 : 0) + (m.has_note ? 1 : 0) + (m.has_totp ? 1 : 0) + (m.no_fill_confirm ? 1 : 0));
  w.text("id"); w.text(m.id);
  w.text("kind"); w.text(kind_name(m.kind));
  w.text("site"); w.text(m.site);
  w.text("username"); w.text(m.username);
  if (m.title[0]) { w.text("title"); w.text(m.title); }
  w.text("updatedAt"); w.uint(m.updated_at);
  if (m.has_note) { w.text("hasNote"); w.boolean(true); }
  if (m.has_totp) { w.text("hasTotp"); w.boolean(true); }
  if (m.no_fill_confirm) { w.text("fillConfirm"); w.boolean(false); }
}

/// Tugma tasdig'idagi "site" qatori: web = domen, secret = nom.
const char* confirm_site(const EntryMeta& m) { return m.kind == EntryKind::Secret ? m.title : m.site; }

constexpr uint64_t kMinPlausibleUnix = 1700000000ULL;  // 2023-11-14: undan oldingi host vaqti noto'g'ri deb hisoblanadi
constexpr uint64_t kTimeFloorSaveEveryS = 3600;

constexpr uint32_t kImportWindowMs = 120000;
constexpr uint32_t kBackupWindowMs = 120000;

// Qurilma o'zi qulflaydi: shu vaqt hech qanday so'rov bo'lmasa vault yopiladi (host ishonchsiz bo'lsa ham ishlaydi).
// 0 = o'chirilgan. platformio.ini: -DKALIT_AUTOLOCK_MS=...
#ifndef KALIT_AUTOLOCK_MS
#define KALIT_AUTOLOCK_MS 300000  // 5 daqiqa
#endif
constexpr uint32_t kAutoLockMs = KALIT_AUTOLOCK_MS;

Params g_params;  // bitta oqim, bitta so'rov — static, stack emas

}  // namespace

Device::Device(Link& link, Rng& rng, Store& store, Button& button, Clock& clock, Led& led, Log& log)
    : link_(link), rng_(rng), store_(store), button_(button), clock_(clock), led_(led), log_(log), vault_(store, rng) {}

void Device::begin() {
  if (display_) display_->boot("Kalit kaliti", 15);
  uint8_t priv[32];
  size_t n = 0;
  if (store_.get("dkey", priv, sizeof priv, &n) && n == 32 && (memcpy(device_key_.priv, priv, 32), true) &&
      crypto::x25519_public(device_key_.priv, device_key_.pub)) {
    // mavjud kalit
  } else {
    generate_keypair(rng_, &device_key_);
    store_.put("dkey", device_key_.priv, 32);
  }
  if (display_) display_->boot("Hostlar", 50);
  load_hosts();
  if (display_) display_->boot("Vault", 80);
  vault_.load();  // NVS tayyor bo'lgandan keyin (konstruktorda emas)
  if (display_) display_->boot("Tayyor", 100);
  if (display_) display_->idle();
}

void Device::load_hosts() {
  for (size_t i = 0; i < kMaxHosts; i++) {
    char key[4] = {'h', (char)('0' + i), 0, 0};
    size_t n = 0;
    host_used_[i] = store_.get(key, hosts_[i], 32, &n) && n == 32;
  }
}

void Device::save_host(int slot) {
  char key[4] = {'h', (char)('0' + slot), 0, 0};
  store_.put(key, hosts_[slot], 32);
}

void Device::loop() {
  if (pair_expired()) cancel_pair(Err::Timeout);  // kadrlardan oldin: kech PAIR_VERIFY = INVALID_STATE
  uint8_t chunk[256];
  const size_t n = link_.read(chunk, sizeof chunk);
  if (n) assembler_.push(chunk, n, &Device::frame_thunk, this);
  if (import_expired()) end_import(false);
  if (backup_expired()) end_backup(nullptr);
  if (kAutoLockMs && vault_.state() == Vault::State::Unlocked && (uint32_t)(clock_.ms() - last_activity_) >= kAutoLockMs)
    auto_lock();
  if (af_until_ && !autofill_active()) forget_autofill();  // oyna tugadi: meta RAM'da qolmaydi
  if (display_) {
    if (notice_until_ && (int32_t)(clock_.ms() - notice_until_) >= 0) {
      notice_until_ = 0;
      go_idle();
    }
    display_->tick(clock_.ms());
  }
  if (gesture_.update(button_.down(), clock_.ms())) offer_factory_reset();
}

void Device::offer_factory_reset() {
  if (pair_pending_) cancel_pair(Err::UserRejected);  // qurilma oldidagi odam ustun: kutilayotgan ulash bekor
  forget_autofill();
  notice_until_ = 0;
  if (display_) display_->ask("factory", nullptr, nullptr, nullptr);
  const ConfirmResult r = factory_confirm_wait(button_, clock_, led_, display_, buzzer_);
  gesture_.reset();
  if (r != ConfirmResult::Accept) {
    show_notice(r == ConfirmResult::Reject ? "Rad etildi" : "Vaqt tugadi",
                r == ConfirmResult::Reject ? Notice::Reject : Notice::Timeout);
    return;
  }
  if (display_) display_->notice("Tozalanmoqda...", Notice::Info);
  vault_.wipe();  // avval tekshiruv qiymati va tuz: o'chirish o'rtasida tok uzilsa ham parol tekshirib bo'lmaydi
  const bool erased = factory_reset();
  if (conn_ == Conn::Open) send_event_simple("CLOSED");
  reset_conn();  // eski kalit bilan sessiya davom etmasin
  show_notice(erased ? "Tozalandi" : "Tozalashda xato", erased ? Notice::Ok : Notice::Reject);
}

void Device::auto_lock() {
  end_import(false);
  end_backup(nullptr);
  vault_.lock();
  if (conn_ == Conn::Open) send_event_simple("LOCKED");  // host UI qulflangan holatga o'tadi
  show_event_notice("Qulflandi", Notice::Info);
}

void Device::frame_thunk(const uint8_t* data, size_t n, void* self) {
  static_cast<Device*>(self)->on_frame(data, n);
}

void Device::end_import(bool notify) {
  if (!import_active_) return;
  import_active_ = false;
  import_left_ = 0;
  if (notify) show_event_notice("Import tugadi", Notice::Ok);
  else go_idle();
}

void Device::end_backup(const char* notice) {
  memset(backup_key_, 0, sizeof backup_key_);
  wipe_scratch();
  if (backup_ == Backup::None) return;
  backup_ = Backup::None;
  backup_count_ = restore_done_ = restore_added_ = restore_skipped_ = 0;
  memset(restore_seen_, 0, sizeof restore_seen_);
  if (notice) show_event_notice(notice, Notice::Ok);
  else go_idle();
}

void Device::reset_conn() {
  drop_pair();  // kanal yo'q: kutilayotgan PAIR_HOST javobsiz bekor qilinadi
  end_import(false);
  end_backup(nullptr);
  hs_.reset();
  conn_ = Conn::Idle;
  send_ = CipherState();
  recv_ = CipherState();
  memset(host_key_, 0, sizeof host_key_);
}

void Device::on_frame(const uint8_t* data, size_t n) {
  switch (conn_) {
    case Conn::Idle:
      if (n == 32) start_handshake(data, n);  // msg1 aynan 32 bayt; qolgani tashlanadi
      return;
    case Conn::Handshake:
      if (n == 32) {  // host qayta urinmoqda (msg2 yo'qolgan)
        start_handshake(data, n);
        return;
      }
      if (!finish_handshake(data, n)) reset_conn();
      return;
    case Conn::Open:
      handle_request(data, n);
      return;
  }
}

bool Device::start_handshake(const uint8_t* msg, size_t n) {
  reset_conn();
  hs_.emplace(device_key_, rng_);
  uint8_t payload[8];
  size_t pn = 0;
  if (!hs_->read_message(msg, n, payload, sizeof payload, &pn) || pn != 0) {
    reset_conn();
    return false;
  }
  uint8_t hello[48];
  CborWriter w(hello, sizeof hello);
  w.map(3);
  w.text("v"); w.uint(1);
  w.text("fw"); w.text(kFirmware);
  w.text("name"); w.text("Kalit");
  const size_t cn = hs_->write_message(hello, w.size(), ct_, sizeof ct_);
  if (!w.ok() || cn == 0) {
    reset_conn();
    return false;
  }
  const size_t fn = encode_frame(ct_, cn, out_, sizeof out_);
  if (fn == 0) {
    reset_conn();
    return false;
  }
  link_.write(out_, fn);
  conn_ = Conn::Handshake;
  return true;
}

bool Device::finish_handshake(const uint8_t* msg, size_t n) {
  uint8_t payload[160];
  size_t pn = 0;
  if (!hs_->read_message(msg, n, payload, sizeof payload, &pn) || !hs_->complete()) return false;
  uint64_t v = 0;
  Str name;
  if (!parse_hello(payload, pn, &v, &name) || v != 1 || name.n > 64) return false;
  memcpy(host_key_, hs_->remote_static(), 32);
  if (!hs_->split(send_, recv_)) return false;
  pairing_code(hs_->handshake_hash(), sas_);
  hs_.reset();
  conn_ = Conn::Open;
  return true;
}

bool Device::trusted() const {
  for (size_t i = 0; i < kMaxHosts; i++)
    if (host_used_[i] && memcmp(hosts_[i], host_key_, 32) == 0) return true;
  return false;
}

bool Device::host_slot_free(int* slot) const {
  for (size_t i = 0; i < kMaxHosts; i++)
    if (!host_used_[i]) {
      *slot = (int)i;
      return true;
    }
  return false;
}

void Device::load_time_floor() {
  if (time_floor_loaded_) return;
  uint8_t b[8];
  size_t n = 0;
  uint64_t v = 0;
  if (store_.get("tfl", b, sizeof b, &n) && n == 8)
    for (int i = 0; i < 8; i++) v |= (uint64_t)b[i] << (8 * i);
  time_floor_ = time_floor_saved_ = v;
  time_floor_loaded_ = true;
}

void Device::accept_time(uint64_t now) {
  if (now <= time_floor_) return;
  time_floor_ = now;
  if (now - time_floor_saved_ < kTimeFloorSaveEveryS) return;  // flash eskirishini cheklaydi: soatiga bir marta
  uint8_t b[8];
  for (int i = 0; i < 8; i++) b[i] = (uint8_t)(now >> (8 * i));
  if (store_.put("tfl", b, sizeof b)) time_floor_saved_ = now;
}

bool Device::factory_reset() {
  forget_autofill();  // o'chirilgan vault'ning sayt/login'i qayta chizilmasin
  drop_pair();
  end_import(false);
  end_backup(nullptr);
  const bool erased = store_.purge();
  generate_keypair(rng_, &device_key_);
  store_.put("dkey", device_key_.priv, 32);
  for (size_t i = 0; i < kMaxHosts; i++) host_used_[i] = false;
  time_floor_ = time_floor_saved_ = 0;
  time_floor_loaded_ = true;  // purge() "tfl" ni o'chirdi
  return erased;
}

void Device::handle_request(const uint8_t* data, size_t n) {
  size_t pl = 0;
  if (!recv_.decrypt(data, n, ct_, sizeof ct_, &pl)) {
    if (n == 32) {
      start_handshake(data, n);  // yangi host handshake boshlamoqda
    } else {
      send_event_simple("CLOSED");  // host kanal yopilganini bilsin (aks holda so'rovlar timeout bo'ladi)
      reset_conn();                 // AEAD xatosi: kanal yopiladi
    }
    return;
  }
  Request r;
  if (!parse_request(ct_, pl, &r)) return;  // id yo'q — javob berib bo'lmaydi
  last_activity_ = clock_.ms();
  Params& p = g_params;
  const bool ok = r.cmd.n < sizeof p.cmd && copy_str(r.cmd, p.cmd, sizeof p.cmd) &&
                  copy_str(r.origin, p.origin, sizeof p.origin) && copy_str(r.site, p.site, sizeof p.site) &&
                  copy_str(r.username, p.username, sizeof p.username) && copy_str(r.title, p.title, sizeof p.title) &&
                  copy_str(r.password, p.password, sizeof p.password) && copy_str(r.note, p.note, sizeof p.note) &&
                  copy_str(r.master_password, p.master, sizeof p.master) &&
                  copy_str(r.entry_id, p.entry_id, sizeof p.entry_id) &&
                  copy_str(r.old_password, p.old_master, sizeof p.old_master) &&
                  copy_str(r.new_password, p.new_master, sizeof p.new_master) &&
                  copy_str(r.kind, p.kind, sizeof p.kind) &&
                  copy_str(r.passphrase, p.passphrase, sizeof p.passphrase);
  if (!ok) {
    respond_error(r.id, Err::InvalidState);
  } else {
    dispatch(r);
  }
  memset(p.password, 0, sizeof p.password);
  memset(p.note, 0, sizeof p.note);
  memset(p.master, 0, sizeof p.master);
  memset(p.old_master, 0, sizeof p.old_master);
  memset(p.new_master, 0, sizeof p.new_master);
  memset(p.passphrase, 0, sizeof p.passphrase);
  memset(ct_, 0, sizeof ct_);  // ochiqlangan so'rov (parol/passphrase) bufer'da qolmasin
}

void Device::send_cbor(const CborWriter& w) {
  if (!w.ok()) return;
  const size_t cn = send_.encrypt(out_, w.size(), ct_, sizeof ct_);
  if (cn == 0 || cn > KALIT_MAX_FRAME) return;
  const size_t fn = encode_frame(ct_, cn, out_, sizeof out_);
  if (fn) link_.write(out_, fn);
}

void Device::respond_error(uint32_t id, Err e) {
  CborWriter w(out_, sizeof out_);
  w.map(3);
  w.text("i"); w.uint(id);
  w.text("ok"); w.boolean(false);
  w.text("e"); w.text(err_name(e));
  send_cbor(w);
}

void Device::respond_empty(uint32_t id) {
  CborWriter w(out_, sizeof out_);
  w.map(3);
  w.text("i"); w.uint(id);
  w.text("ok"); w.boolean(true);
  w.text("r"); w.map(0);
  send_cbor(w);
}

void Device::send_event_simple(const char* name) {
  CborWriter w(out_, sizeof out_);
  w.map(1);
  w.text("ev"); w.text(name);
  send_cbor(w);
}

ConfirmResult Device::confirm(const char* action, const char* site, const char* username, const char* code) {
  CborWriter w(out_, sizeof out_);
  w.map(2);
  w.text("ev"); w.text("CONFIRM_PENDING");
  w.text("d");
  w.map(2 + (site ? 1 : 0) + (username ? 1 : 0) + (code ? 1 : 0));
  w.text("action"); w.text(action);
  if (site) { w.text("site"); w.text(site); }
  if (username) { w.text("username"); w.text(username); }
  if (code) { w.text("code"); w.text(code); }
  w.text("timeoutMs"); w.uint(kConfirmTimeoutMs);
  send_cbor(w);
  if (display_) display_->ask(action, site, username, code);
  const ConfirmResult r = confirm_wait(button_, clock_, led_, display_, buzzer_);
  gesture_.reset();  // tasdiqdagi bosishlar zavod holati harakatiga qo'shilmaydi
  last_activity_ = clock_.ms();
  send_event_simple("CONFIRM_DONE");
  show_notice(r == ConfirmResult::Accept   ? "Qabul qilindi"
              : r == ConfirmResult::Reject ? "Rad etildi"
                                           : "Vaqt tugadi",
              r == ConfirmResult::Accept   ? Notice::Ok
              : r == ConfirmResult::Reject ? Notice::Reject
                                           : Notice::Timeout);
  return r;
}

void Device::show_notice(const char* text, Notice kind) {
  if (!display_) return;
  display_->notice(text, kind);
  notice_until_ = clock_.ms() + 1500;
  if (notice_until_ == 0) notice_until_ = 1;
}

void Device::signal_autofill(const char* site, const char* username) {
  led_.set(true);
  if (buzzer_) buzzer_->chirp();
  else clock_.delay_ms(kChirpMs);  // buzzer'siz ham LED ko'zga tashlanadigan muddat yonadi
  led_.set(false);
  silent_used_ = true;
  silent_at_ = clock_.ms();  // signaldan keyin: keyingi tugmasiz fill bu xabarni muddatidan oldin almashtirmaydi
  if (!display_) return;
  snprintf(af_site_, sizeof af_site_, "%s", site);
  snprintf(af_user_, sizeof af_user_, "%s", username);
  af_until_ = silent_at_ + kSilentNoticeMs;
  if (af_until_ == 0) af_until_ = 1;
  go_idle();  // oyna ochiq: signal ekranini chizadi va notice_until_ ni oyna oxiriga qo'yadi
}

void Device::forget_autofill() {
  af_until_ = 0;
  memset(af_site_, 0, sizeof af_site_);
  memset(af_user_, 0, sizeof af_user_);
}

void Device::go_idle() {
  if (!display_) return;
  if (autofill_active()) {
    display_->autofill(af_site_, af_user_);
    notice_until_ = af_until_;
  } else {
    forget_autofill();
    display_->idle();
  }
}

void Device::show_event_notice(const char* text, Notice kind) {
  if (autofill_active()) go_idle();
  else show_notice(text, kind);
}

static Err confirm_err(ConfirmResult r) {
  return r == ConfirmResult::Reject ? Err::UserRejected : Err::Timeout;
}

void Device::drop_pair() {
  if (!pair_pending_) return;
  pair_pending_ = false;
  memset(pair_key_, 0, sizeof pair_key_);
  go_idle();
}

void Device::cancel_pair(Err e) {
  if (!pair_pending_) return;
  const uint32_t host_id = pair_id_;
  pair_pending_ = false;
  memset(pair_key_, 0, sizeof pair_key_);
  send_event_simple("CONFIRM_DONE");
  respond_error(host_id, e);
  show_event_notice(e == Err::Timeout ? "Vaqt tugadi" : "Rad etildi",
                    e == Err::Timeout ? Notice::Timeout : Notice::Reject);
}

void Device::finish_pair(bool match, uint32_t verify_id) {
  // Hostning "match" xabari yetarli emas: yangi host faqat qurilmadagi qisqa bosish bilan pin qilinadi
  // (begona yoki buzilgan dastur jismoniy ishtiroksiz o'zini ulay olmaydi). Rad / timeout: hech narsa saqlanmaydi.
  const uint32_t host_id = pair_id_;
  pair_pending_ = false;  // bir martalik: ikkinchi PAIR_VERIFY = INVALID_STATE
  // PAIR_HOST paytidagi kanal bo'lishi shart (reset_conn kutishni baribir tozalaydi; bu qo'shimcha himoya).
  const bool same_conn = conn_ == Conn::Open && memcmp(pair_key_, host_key_, 32) == 0;
  if (!match || !same_conn) {
    memset(pair_key_, 0, sizeof pair_key_);
    send_event_simple("CONFIRM_DONE");
    show_event_notice("Rad etildi", Notice::Reject);
    respond_empty(verify_id);  // protokol v0.11: PAIR_VERIFY javobi avval, PAIR_HOST natijasi keyin
    return respond_error(host_id, match ? Err::InvalidState : Err::UserRejected);
  }
  respond_empty(verify_id);  // PAIR_VERIFY javobi avval: host tugma bosqichiga o'tadi
  const ConfirmResult c = confirm("pair", nullptr, nullptr, sas_);  // bloklaydi
  if (c != ConfirmResult::Accept) {
    memset(pair_key_, 0, sizeof pair_key_);
    return respond_error(host_id, confirm_err(c));
  }
  int slot;
  if (!host_slot_free(&slot)) {  // to'lgan: eng eskisi chiqariladi
    for (size_t i = 0; i + 1 < kMaxHosts; i++) {
      memcpy(hosts_[i], hosts_[i + 1], 32);
      save_host((int)i);
    }
    slot = (int)kMaxHosts - 1;
  }
  memcpy(hosts_[slot], pair_key_, 32);
  memset(pair_key_, 0, sizeof pair_key_);
  host_used_[slot] = true;
  save_host(slot);
  show_notice("Ulandi", Notice::Ok);
  respond_empty(host_id);
}

void Device::dispatch(const Request& r) {
  Params& p = g_params;
  const uint32_t id = r.id;
  const bool is_status = strcmp(p.cmd, "GET_STATUS") == 0;
  const bool is_pair = strcmp(p.cmd, "PAIR_HOST") == 0;
  const bool is_verify = strcmp(p.cmd, "PAIR_VERIFY") == 0;
  // r.purpose so'rov bufer'iga (ct_) qaraydi: har qanday kadr yuborilishidan oldin o'qiladi.
  const bool for_fill = r.purpose.eq("fill");

  if (pair_expired()) cancel_pair(Err::Timeout);
  // v0.11: kod tanlovi kutilayotganda faqat GET_STATUS va PAIR_VERIFY.
  if (pair_pending_ && !is_status && !is_verify) return respond_error(id, Err::Busy);
  if (!trusted() && !is_status && !is_pair && !is_verify) return respond_error(id, Err::NotTrusted);
  if (import_expired()) end_import(false);
  if (backup_expired()) end_backup(nullptr);

  if (strcmp(p.cmd, "IMPORT_END") == 0) {  // idempotent, tasdiqsiz; qulflangan vaultda ham ishlaydi
    const uint32_t added = import_active_ ? import_added_ : 0;
    end_import(false);
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(1);
    w.text("added"); w.uint(added);
    return send_cbor(w);
  }

  if (strcmp(p.cmd, "EXPORT_END") == 0) {  // idempotent, tasdiqsiz; qulflangan vaultda ham ishlaydi
    if (backup_ == Backup::Export) end_backup("Zaxira tayyor");
    return respond_empty(id);
  }

  if (strcmp(p.cmd, "RESTORE_END") == 0) {  // sessiyasiz = {0,0}
    const bool active = backup_ == Backup::Restore;
    const uint32_t added = active ? restore_added_ : 0, skipped = active ? restore_skipped_ : 0;
    if (active) end_backup(nullptr);
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(2);
    w.text("added"); w.uint(added);
    w.text("skipped"); w.uint(skipped);
    return send_cbor(w);
  }

  if (is_status) {
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(4);
    w.text("state"); w.text(state_name(vault_.state()));
    w.text("firmware"); w.text(kFirmware);
    w.text("hostTrusted"); w.boolean(trusted());
    w.text("attemptsLeft"); w.uint((uint64_t)vault_.attempts_left());
    return send_cbor(w);
  }

  if (is_pair) {
    if (trusted()) return respond_empty(id);
    // v0.11: bloklamaydi. Javob PAIR_VERIFY dan (yoki 30 s verify taymeridan) keyin yuboriladi.
    char line[32];
    snprintf(line, sizeof line, "PAIR CODE %s", sas_);
    log_.line(line);
    pair_pending_ = true;
    pair_id_ = id;
    pair_deadline_ = clock_.ms() + kPairVerifyTimeoutMs;
    memcpy(pair_key_, host_key_, 32);
    CborWriter w(out_, sizeof out_);
    w.map(2);
    w.text("ev"); w.text("CONFIRM_PENDING");
    w.text("d"); w.map(4);
    w.text("action"); w.text("pair");
    w.text("code"); w.text(sas_);
    w.text("phase"); w.text("verify");
    w.text("timeoutMs"); w.uint(kPairVerifyTimeoutMs);
    send_cbor(w);
    notice_until_ = 0;  // eski xabar taymeri verify ekranini idle() bilan almashtirmasin
    if (display_) display_->ask("pairverify", nullptr, nullptr, sas_);
    return;
  }

  if (is_verify) {
    // Bir martalik: PAIR_HOST kutilmayotgan bo'lsa (tanlangan, taymer tugagan, kanal almashgan) INVALID_STATE.
    if (!pair_pending_ || !r.has_match) return respond_error(id, Err::InvalidState);
    return finish_pair(r.match, id);
  }

  if (strcmp(p.cmd, "ONBOARD") == 0) {
    if (!r.master_password.set()) return respond_error(id, Err::InvalidState);
    const Err e = vault_.onboard(p.master, strlen(p.master));
    return e == Err::Ok ? respond_empty(id) : respond_error(id, e);
  }

  if (strcmp(p.cmd, "UNLOCK") == 0) {
    if (!r.master_password.set() || p.master[0] == 0) return respond_error(id, Err::InvalidState);
    const Err e = vault_.unlock(p.master, strlen(p.master));
    if (e == Err::Wiped) {
      factory_reset();
      respond_error(id, e);
      send_event_simple("CLOSED");  // host sessiya o'lganini bilsin (aks holda keyingi so'rovlar timeout bo'ladi)
      reset_conn();  // eski kalit bilan sessiya davom etmasin: host qayta ulanib yangi kalitni ko'radi
      return;
    }
    return e == Err::Ok ? respond_empty(id) : respond_error(id, e);
  }

  if (strcmp(p.cmd, "LOCK") == 0) {
    end_import(false);
    end_backup(nullptr);
    vault_.lock();
    return respond_empty(id);
  }

  if (strcmp(p.cmd, "LIST_HOSTS") == 0) {  // vault holatidan mustaqil
    size_t count = 0;
    for (size_t i = 0; i < kMaxHosts; i++) count += host_used_[i] ? 1 : 0;
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(1);
    w.text("hosts"); w.array(count);
    for (size_t i = 0; i < kMaxHosts; i++) {
      if (!host_used_[i]) continue;
      uint8_t h[crypto::kHashLen];
      crypto::sha256(hosts_[i], 32, h);
      char fp[17];
      static const char hexd[] = "0123456789abcdef";
      for (int k = 0; k < 8; k++) {
        fp[2 * k] = hexd[h[k] >> 4];
        fp[2 * k + 1] = hexd[h[k] & 15];
      }
      fp[16] = 0;
      w.map(3);
      w.text("slot"); w.uint(i);
      w.text("fp"); w.text(fp);
      w.text("current"); w.boolean(memcmp(hosts_[i], host_key_, 32) == 0);
    }
    return send_cbor(w);
  }

  if (strcmp(p.cmd, "REVOKE_HOST") == 0) {
    if (!r.has_slot || r.slot >= kMaxHosts) return respond_error(id, Err::InvalidState);
    const size_t slot = r.slot;
    if (!host_used_[slot]) return respond_error(id, Err::NotFound);
    uint8_t h[crypto::kHashLen];
    crypto::sha256(hosts_[slot], 32, h);
    char label[24], fp[9];
    static const char hexd[] = "0123456789abcdef";
    for (int k = 0; k < 4; k++) {
      fp[2 * k] = hexd[h[k] >> 4];
      fp[2 * k + 1] = hexd[h[k] & 15];
    }
    fp[8] = 0;
    snprintf(label, sizeof label, "Slot %u", (unsigned)slot);
    const ConfirmResult c = confirm("revoke", label, fp, nullptr);
    if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
    const bool self = memcmp(hosts_[slot], host_key_, 32) == 0;
    char key[4] = {'h', (char)('0' + slot), 0, 0};
    store_.erase(key);
    memset(hosts_[slot], 0, 32);
    host_used_[slot] = false;
    respond_empty(id);
    if (self) {  // o'zini o'chirgan host: javobdan keyin kanal yopiladi
      send_event_simple("CLOSED");
      reset_conn();
    }
    return;
  }

  if (vault_.state() != Vault::State::Unlocked) return respond_error(id, Err::Locked);

  // Eksport sessiyasi paytida yozuvlar ro'yxati o'zgarmaydi (count/index snapshot'i buzilmasin).
  if (backup_ == Backup::Export && (strcmp(p.cmd, "ADD_ENTRY") == 0 || strcmp(p.cmd, "DELETE_ENTRY") == 0 ||
                                    strcmp(p.cmd, "UPDATE_ENTRY") == 0 || strcmp(p.cmd, "CHANGE_MASTER") == 0))
    return respond_error(id, Err::Busy);

  if (strcmp(p.cmd, "EXPORT_BEGIN") == 0) {
    const size_t np = strlen(p.passphrase);
    if (!r.passphrase.set() || np < kMinPassphrase || np > kMaxPassphrase || vault_.count() == 0 || import_active_ ||
        backup_ != Backup::None)
      return respond_error(id, Err::InvalidState);
    // Bitta tugma tasdig'i butun zaxirani (web + secret) qamraydi; ochiq parollar qurilmadan chiqmaydi, faqat muhrlangan bloblar.
    char label[24];
    snprintf(label, sizeof label, "%u ta yozuv", (unsigned)vault_.count());
    const ConfirmResult c = confirm("export", label, nullptr, nullptr);
    if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
    uint8_t salt[kBackupSalt];
    rng_.fill(salt, sizeof salt);
    if (!crypto::pbkdf2_sha256(reinterpret_cast<const uint8_t*>(p.passphrase), np, salt, sizeof salt, kBackupIter,
                               backup_key_, sizeof backup_key_)) {
      memset(backup_key_, 0, sizeof backup_key_);
      return respond_error(id, Err::Internal);
    }
    backup_ = Backup::Export;
    backup_count_ = (uint32_t)vault_.count();
    backup_deadline_ = clock_.ms() + kBackupWindowMs;
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(3);
    w.text("count"); w.uint(backup_count_);
    w.text("salt"); w.bytes(salt, sizeof salt);
    w.text("iter"); w.uint(kBackupIter);
    return send_cbor(w);
  }

  if (strcmp(p.cmd, "EXPORT_GET") == 0) {
    if (backup_ != Backup::Export || !r.has_index || r.index >= backup_count_)
      return respond_error(id, Err::InvalidState);
    size_t cursor = 0;
    uint32_t i = 0;
    EntryMeta m;
    bool found = false;
    while (vault_.next(&cursor, &m)) {
      if (i++ == r.index) {
        found = true;
        break;
      }
    }
    if (!found) return respond_error(id, Err::Internal);
    char user[kMaxUser + 1], pass[kMaxPassword + 1];
    const Err e = vault_.credential(m.id, strlen(m.id), user, sizeof user, pass, sizeof pass);
    if (e != Err::Ok) return respond_error(id, e);
    if (m.has_note) {
      const Err ne = vault_.note(m.id, strlen(m.id), g_rec.note, sizeof g_rec.note);
      if (ne != Err::Ok) {
        memset(pass, 0, sizeof pass);
        wipe_scratch();
        return respond_error(id, ne);
      }
    }
    size_t seed_len = 0;
    if (m.has_totp) {
      const Err te = vault_.totp_seed(m.id, strlen(m.id), g_rec.totp, &seed_len, nullptr);
      if (te != Err::Ok) {
        memset(pass, 0, sizeof pass);
        wipe_scratch();
        return respond_error(id, te);
      }
    }
    CborWriter pw(g_plain, sizeof g_plain);
    pw.map(5 + (m.has_note ? 1 : 0) + (m.has_totp ? 1 : 0) + (m.no_fill_confirm ? 1 : 0));
    pw.text("s"); pw.text(m.site);
    pw.text("u"); pw.text(user);
    pw.text("p"); pw.text(pass);
    pw.text("t"); pw.text(m.title);
    pw.text("k"); pw.uint(m.kind == EntryKind::Secret ? 1 : 0);
    if (m.has_note) { pw.text("n"); pw.text(g_rec.note); }
    if (m.has_totp) { pw.text("o"); pw.bytes(g_rec.totp, seed_len); }
    if (m.no_fill_confirm) { pw.text("c"); pw.uint(0); }  // faqat o'chirilgan bo'lsa: boshqa yozuvlar formati o'zgarmaydi
    memset(pass, 0, sizeof pass);
    memset(g_rec.note, 0, sizeof g_rec.note);
    memset(g_rec.totp, 0, sizeof g_rec.totp);
    uint8_t aad[16];
    backup_aad(backup_count_, r.index, aad);
    const size_t bn = pw.ok() ? crypto::aead_encrypt(backup_key_, nonce_counter(r.index), aad, sizeof aad, g_plain,
                                                     pw.size(), g_blob, sizeof g_blob)
                              : 0;
    memset(g_plain, 0, sizeof g_plain);
    if (bn == 0) return respond_error(id, Err::Internal);
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(1);
    w.text("blob"); w.bytes(g_blob, bn);
    send_cbor(w);
    memset(g_blob, 0, sizeof g_blob);
    memset(out_, 0, sizeof out_);
    return;
  }

  if (strcmp(p.cmd, "RESTORE_BEGIN") == 0) {
    const size_t np = strlen(p.passphrase);
    if (!r.passphrase.set() || np < kMinPassphrase || np > kMaxPassphrase || !r.salt.set() || r.salt.n != kBackupSalt ||
        !r.has_iter || r.iter < kMinRestoreIter || r.iter > kMaxRestoreIter || !r.has_count || r.count < 1 ||
        r.count > kMaxEntries || import_active_ || backup_ != Backup::None)
      return respond_error(id, Err::InvalidState);
    uint8_t salt[kBackupSalt];
    memcpy(salt, r.salt.p, sizeof salt);  // confirm() so'rov bufer'ini bosib ketadi
    const uint32_t iter = r.iter, count = r.count;
    char label[24];
    snprintf(label, sizeof label, "%u ta yozuv", (unsigned)count);
    const ConfirmResult c = confirm("restore", label, nullptr, nullptr);
    if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
    if (!crypto::pbkdf2_sha256(reinterpret_cast<const uint8_t*>(p.passphrase), np, salt, sizeof salt, iter, backup_key_,
                               sizeof backup_key_)) {
      memset(backup_key_, 0, sizeof backup_key_);
      return respond_error(id, Err::Internal);
    }
    backup_ = Backup::Restore;
    backup_count_ = count;
    restore_done_ = restore_added_ = restore_skipped_ = 0;
    memset(restore_seen_, 0, sizeof restore_seen_);
    backup_deadline_ = clock_.ms() + kBackupWindowMs;
    return respond_empty(id);
  }

  if (strcmp(p.cmd, "RESTORE_ENTRY") == 0) {
    if (backup_ != Backup::Restore || !r.has_index || !r.blob.set() || r.index >= backup_count_ ||
        (restore_seen_[r.index >> 3] & (1u << (r.index & 7))))
      return respond_error(id, Err::InvalidState);
    uint8_t aad[16];
    backup_aad(backup_count_, r.index, aad);
    size_t pn = 0;
    // Autentifikatsiya xatosi (noto'g'ri parol YOKI buzilgan blob/index/count): sessiya tugaydi. Master urinish hisoblagichi tegilmaydi.
    if (!crypto::aead_decrypt(backup_key_, nonce_counter(r.index), aad, sizeof aad, r.blob.p, r.blob.n, g_plain,
                              sizeof g_plain, &pn)) {
      end_backup(nullptr);
      return respond_error(id, Err::BadPassword);
    }
    BackupRecord rec;
    bool valid = parse_backup_record(g_plain, pn, &rec) && rec.k <= 1 &&
                 no_nul_copy(rec.s, g_rec.site, sizeof g_rec.site) && no_nul_copy(rec.u, g_rec.user, sizeof g_rec.user) &&
                 no_nul_copy(rec.p, g_rec.pass, sizeof g_rec.pass) && no_nul_copy(rec.t, g_rec.title, sizeof g_rec.title) &&
                 (!rec.n.set() || no_nul_copy(rec.n, g_rec.note, sizeof g_rec.note)) &&
                 (!rec.o.set() || (rec.o.n >= totp::kMinSeed && rec.o.n <= totp::kMaxSeed));
    if (valid && rec.o.set()) memcpy(g_rec.totp, rec.o.p, rec.o.n);
    const bool secret = rec.k == 1;
    if (valid) {
      // ADD_ENTRY bilan bir xil qoidalar (domen: site o'zi host sifatida; kichik harf; secret: site bo'sh, title majburiy).
      if (secret) {
        // "c" sirda bo'lmaydi: takror tekshiruvidan oldin rad etiladi.
        valid = g_rec.site[0] == 0 && g_rec.title[0] != 0 && !rec.has_c;
      } else {
        valid = site_valid(g_rec.site, g_rec.site) && g_rec.user[0] != 0;
        for (const char* q = g_rec.site; valid && *q; q++)
          if (*q >= 'A' && *q <= 'Z') valid = false;
      }
      const size_t np = strlen(g_rec.pass);
      if (np == 0 || np > kMaxPassword) valid = false;
    }
    if (!valid) {
      wipe_scratch();
      return respond_error(id, Err::InvalidState);  // sessiya ochiq qoladi, indeks sarflanmaydi
    }
    bool dup = false;
    size_t cursor = 0;
    EntryMeta m;
    while (!dup && vault_.next(&cursor, &m)) {
      dup = m.kind == (secret ? EntryKind::Secret : EntryKind::Web) && strcmp(m.site, g_rec.site) == 0 &&
            strcmp(m.username, g_rec.user) == 0 && (!secret || strcmp(m.title, g_rec.title) == 0);
    }
    if (!dup) {
      AddParams a;
      a.kind = secret ? EntryKind::Secret : EntryKind::Web;
      a.site = g_rec.site;
      a.username = g_rec.user;
      a.title = g_rec.title;
      a.password = g_rec.pass;
      a.note = g_rec.note;
      if (rec.o.set()) {
        a.totp = g_rec.totp;
        a.totp_len = rec.o.n;
      }
      a.no_fill_confirm = rec.has_c;  // faqat yangi yozuvga; "restore" tugmasi bilan tasdiqlangan
      a.now = r.has_now ? r.now : 0;
      const Err e = vault_.add(a, &m);  // to'la vault / limitlar: InvalidState (import bilan bir xil), sessiya ochiq
      if (e != Err::Ok) {
        wipe_scratch();
        return respond_error(id, e);
      }
      restore_added_++;
    } else {
      restore_skipped_++;
    }
    wipe_scratch();
    restore_seen_[r.index >> 3] |= (uint8_t)(1u << (r.index & 7));
    const bool done = ++restore_done_ >= backup_count_;
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(1);
    w.text("result"); w.text(dup ? "duplicate" : "added");
    if (done) end_backup("Tiklandi");
    return send_cbor(w);
  }

  if (strcmp(p.cmd, "IMPORT_BEGIN") == 0) {
    const size_t free_slots = kMaxEntries - vault_.count();
    if (import_active_ || backup_ != Backup::None || !r.has_count || r.count < 1 || r.count > kMaxEntries || r.count > free_slots)
      return respond_error(id, Err::InvalidState);
    char label[24];
    snprintf(label, sizeof label, "%u ta yozuv", (unsigned)r.count);
    const ConfirmResult c = confirm("import", label, nullptr, nullptr);
    if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
    import_active_ = true;
    import_left_ = r.count;
    import_added_ = 0;
    import_deadline_ = clock_.ms() + kImportWindowMs;
    return respond_empty(id);
  }

  if (strcmp(p.cmd, "CHANGE_MASTER") == 0) {
    const size_t no = strlen(p.old_master), nn = strlen(p.new_master);
    if (!r.old_password.set() || !r.new_password.set() || no < 1 || no > kMaxMaster || nn < kMinMaster ||
        nn > kMaxMaster)
      return respond_error(id, Err::InvalidState);
    Err e = vault_.verify_master(p.old_master, no);
    if (e == Err::Wiped) {
      factory_reset();
      respond_error(id, e);
      send_event_simple("CLOSED");
      reset_conn();
      return;
    }
    if (e != Err::Ok) return respond_error(id, e);
    const ConfirmResult c = confirm("master", nullptr, nullptr, nullptr);
    if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
    e = vault_.change_master(p.new_master, nn);
    return e == Err::Ok ? respond_empty(id) : respond_error(id, e);
  }

  if (strcmp(p.cmd, "UPDATE_ENTRY") == 0) {
    UpdateParams u;
    if (r.title.set()) u.title = p.title;
    if (r.username.set()) u.username = p.username;
    if (r.password.set()) u.password = p.password;
    if (r.note.set()) u.note = p.note;
    const SeedCopy seed(r.totp);  // confirm() dan oldin
    if (r.totp.set()) {  // bo'sh bytes = seed'ni o'chirish
      u.has_totp = true;
      u.totp = seed.b;
      u.totp_len = r.totp.n;
    }
    u.has_now = r.has_now;
    u.now = r.now;
    u.has_fill_confirm = r.has_fill_confirm;
    u.fill_confirm = r.fill_confirm;
    EntryMeta cur;
    Err e = vault_.check_update(p.entry_id, strlen(p.entry_id), u, &cur);
    if (e != Err::Ok) return respond_error(id, e);
    // Tasdiqni o'chirish alohida ekran bilan: sayt va yozuvda saqlangan login (check_update boshqa o'zgarishni rad etgan).
    const bool turns_off = u.has_fill_confirm && !u.fill_confirm && !cur.no_fill_confirm;
    const ConfirmResult c = confirm(turns_off ? "unconfirm" : "update", confirm_site(cur),
                                    u.username ? u.username : cur.username, nullptr);
    if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
    EntryMeta m;
    e = vault_.update(p.entry_id, strlen(p.entry_id), u, &m);
    if (e != Err::Ok) return respond_error(id, e);
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(1);
    w.text("entry");
    write_meta(w, m);
    return send_cbor(w);
  }

  if (strcmp(p.cmd, "AUDIT_PASSWORDS") == 0) {
    // v0.10: faqat bayroqlar. Tasdiq yo'q (LIST kabi); ochiq parol ham, xesh ham chiqmaydi. cursor = slot indeksi.
    static AuditItem items[kAuditPage];
    size_t n = 0, next = 0;
    bool more = false;
    AuditSummary sum;
    const Err e = vault_.audit(r.has_cursor ? r.cursor : 0, items, kAuditPage, &n, &next, &more, &sum);
    if (e != Err::Ok) return respond_error(id, e);
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(more ? 5 : 4);
    w.text("total"); w.uint(sum.total);
    w.text("duplicates"); w.uint(sum.duplicates);
    w.text("weak"); w.uint(sum.weak);
    w.text("items"); w.array(n);
    for (size_t k = 0; k < n; k++) {
      w.map(3);
      w.text("id"); w.text(items[k].id);
      w.text("duplicate"); w.boolean(items[k].duplicate);
      w.text("weak"); w.boolean(items[k].weak);
    }
    if (more) { w.text("next"); w.uint(next); }
    if (!w.ok()) return respond_error(id, Err::Internal);
    return send_cbor(w);
  }

  if (strcmp(p.cmd, "LIST") == 0) {
    // Sahifalash (v0.7): cursor = slot indeksi (shaffof), har javobda <= kListPage yozuv; `next` bor bo'lsa davomi bor.
    size_t cursor = r.has_cursor ? r.cursor : 0, count = 0;
    const size_t start = cursor;
    EntryMeta m;
    while (count < kListPage && vault_.next(&cursor, &m)) count++;
    const size_t after = cursor;  // oxirgi qaytarilgan yozuvdan keyingi slot
    size_t probe = after;
    const bool more = count == kListPage && vault_.next(&probe, &m);
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(more ? 2 : 1);
    w.text("entries"); w.array(count);
    cursor = start;
    for (size_t k = 0; k < count && vault_.next(&cursor, &m); k++) write_meta(w, m);
    if (more) { w.text("next"); w.uint(after); }
    if (!w.ok()) return respond_error(id, Err::Internal);
    return send_cbor(w);
  }

  if (strcmp(p.cmd, "GET_TOTP") == 0) {
    // Vaqtni host beradi (RTC yo'q). Himoya: (1) mantiqsiz vaqt (< 2023) rad; (2) vaqt orqaga ketmaydi (qurilma ko'rgan
    // eng katta tasdiqlangan vaqt, flash'da soatiga bir marta); (3) vaqt tasdiq ekranida ko'rinadi: foydalanuvchi noto'g'ri
    // soatni ko'rib rad etadi; (4) har kod tugma bilan tasdiqlanadi.
    if (!r.has_now || r.now < kMinPlausibleUnix) return respond_error(id, Err::InvalidState);
    load_time_floor();
    if (r.now < time_floor_) return respond_error(id, Err::InvalidState);
    EntryMeta m;
    uint8_t seed[totp::kMaxSeed];
    size_t seed_len = 0;
    Err e = vault_.totp_seed(p.entry_id, strlen(p.entry_id), seed, &seed_len, &m);
    if (e != Err::Ok) return respond_error(id, e);
    if (m.kind == EntryKind::Web && r.origin.set()) {  // origin berilsa qurilma domenni o'zi tekshiradi
      char host[256];
      if (!origin_host(p.origin, host, sizeof host) || !host_matches(host, m.site)) {
        memset(seed, 0, sizeof seed);
        return respond_error(id, Err::OriginMismatch);
      }
    }
    // Foydalanuvchi qatori: "<login> HH:MMZ" (21 belgi): vaqt xato bo'lsa ko'rinadi.
    char who[16];
    fit_text(m.username, who, sizeof who, 14);
    char line[kMaxUser + 24];
    snprintf(line, sizeof line, "%s %02u:%02uZ", who, (unsigned)((r.now / 3600) % 24), (unsigned)((r.now / 60) % 60));
    const ConfirmResult c = confirm("totp", confirm_site(m), line, nullptr);
    if (c != ConfirmResult::Accept) {
      memset(seed, 0, sizeof seed);
      return respond_error(id, confirm_err(c));
    }
    char code[totp::kDigits + 1];
    uint32_t valid_for = 0;
    totp::code(seed, seed_len, r.now, code, &valid_for);
    memset(seed, 0, sizeof seed);
    accept_time(r.now);
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(3);
    w.text("code"); w.text(code);
    w.text("validFor"); w.uint(valid_for);
    w.text("period"); w.uint(totp::kPeriod);
    memset(code, 0, sizeof code);
    send_cbor(w);
    memset(out_, 0, sizeof out_);
    return;
  }

  if (strcmp(p.cmd, "GET_CREDENTIAL") == 0) {
    EntryMeta m;
    Err e = vault_.find(p.entry_id, strlen(p.entry_id), &m);
    if (e != Err::Ok) return respond_error(id, e);
    char host[256];
    if (m.kind == EntryKind::Secret) return respond_error(id, Err::OriginMismatch);  // autofill sirlarni bermaydi
    // Qurilma domenni o'zi tekshiradi — extension'ga ishonmaydi.
    if (!origin_host(p.origin, host, sizeof host) || !host_matches(host, m.site))
      return respond_error(id, Err::OriginMismatch);
    // v0.12: parol qurilmadan tugmasiz chiqadigan yagona yo'l. Vault ochiqligi, host ishonchliligi, web yozuv va domen
    // yuqorida tekshirilgan; bu yerda: yozuvda tasdiq o'chirilgan, so'rov autofill uchun va oraliq o'tgan.
    // Bittasi bajarilmasa odatdagi tugma tasdig'i.
    const bool silent = m.no_fill_confirm && for_fill &&
                        (!silent_used_ || (uint32_t)(clock_.ms() - silent_at_) >= kSilentFillGapMs);
    if (!silent) {
      const ConfirmResult c = confirm("fill", m.site, m.username, nullptr);
      if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
    }
    char user[kMaxUser + 1], pass[kMaxPassword + 1];
    e = vault_.credential(p.entry_id, strlen(p.entry_id), user, sizeof user, pass, sizeof pass);
    if (e != Err::Ok) return respond_error(id, e);
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(2);
    w.text("username"); w.text(user);
    w.text("password"); w.text(pass);
    memset(pass, 0, sizeof pass);
    send_cbor(w);
    memset(out_, 0, sizeof out_);  // CBOR bufer'ida ochiq parol qolmasin
    if (silent) signal_autofill(m.site, m.username);
    return;
  }

  if (strcmp(p.cmd, "ADD_ENTRY") == 0) {
    EntryKind kind = EntryKind::Web;
    if (r.kind.set()) {
      if (strcmp(p.kind, "secret") == 0) kind = EntryKind::Secret;
      else if (strcmp(p.kind, "web") != 0) return respond_error(id, Err::InvalidState);
    }
    char host[256];
    // Secret: origin/site e'tiborsiz (domen yo'q); web: origin tekshiruvi o'zgarmagan.
    if (kind == EntryKind::Web && (!origin_host(p.origin, host, sizeof host) || !site_valid(p.site, host)))
      return respond_error(id, Err::OriginMismatch);
    AddParams a;
    a.kind = kind;
    a.site = kind == EntryKind::Secret ? "" : p.site;
    a.username = p.username;
    a.title = p.title;
    a.password = r.password.set() ? p.password : nullptr;
    a.note = r.note.set() ? p.note : "";
    const SeedCopy seed(r.totp);  // confirm() dan oldin
    if (r.totp.set()) {  // uzunlik vault.check_add'da tekshiriladi (tasdiqdan oldin)
      a.totp = seed.b;
      a.totp_len = r.totp.n;
    }
    a.generate_length = r.has_generate_length ? r.generate_length : 20;
    // v0.10 generator: passphrase (words) belgi parametrlari bilan aralashmaydi; qiymatlar vault.check_add'da tekshiriladi.
    if (r.has_words) {
      if (r.has_charset || r.has_generate_length) return respond_error(id, Err::InvalidState);
      a.gen_words = r.words;
    }
    if (r.has_charset) a.gen_charset = (uint8_t)(r.charset > 0xff ? 0xff : r.charset);
    a.now = r.has_now ? r.now : 0;
    a.no_fill_confirm = r.has_fill_confirm && !r.fill_confirm;
    EntryMeta m;
    Err e;
    if (import_active_) {  // tasdiq va ekran yo'q; vault.add o'zi check_add qiladi. Muvaffaqiyatsizlik hisobga olinmaydi.
      // Bitta import tasdig'i bilan yozuvlar tasdiqsiz bo'lib qolmasin.
      if (a.no_fill_confirm) return respond_error(id, Err::InvalidState);
      e = vault_.add(a, &m);
      if (e != Err::Ok) return respond_error(id, e);
      import_added_++;
      if (--import_left_ == 0) end_import(true);
    } else {
      e = vault_.check_add(a);
      if (e != Err::Ok) return respond_error(id, e);
      const ConfirmResult c = confirm(a.no_fill_confirm ? "unconfirm" : "save",
                                      kind == EntryKind::Secret ? p.title : p.site, p.username, nullptr);
      if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
      e = vault_.add(a, &m);
      if (e != Err::Ok) return respond_error(id, e);
    }
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(1);
    w.text("entry");
    write_meta(w, m);
    return send_cbor(w);
  }

  if (strcmp(p.cmd, "REVEAL_SECRET") == 0) {
    EntryMeta m;
    Err e = vault_.find(p.entry_id, strlen(p.entry_id), &m);
    if (e != Err::Ok) return respond_error(id, e);
    if (m.kind != EntryKind::Secret) return respond_error(id, Err::InvalidState);
    const ConfirmResult c = confirm("reveal", m.title, m.username, nullptr);
    if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
    char user[kMaxUser + 1], pass[kMaxPassword + 1];
    e = vault_.credential(p.entry_id, strlen(p.entry_id), user, sizeof user, pass, sizeof pass);
    if (e != Err::Ok) return respond_error(id, e);
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(2);
    w.text("username"); w.text(user);
    w.text("password"); w.text(pass);
    memset(pass, 0, sizeof pass);
    send_cbor(w);
    memset(out_, 0, sizeof out_);
    return;
  }

  if (strcmp(p.cmd, "GET_NOTE") == 0) {
    EntryMeta m;
    Err e = vault_.find(p.entry_id, strlen(p.entry_id), &m);
    if (e != Err::Ok) return respond_error(id, e);
    if (!m.has_note) return respond_error(id, Err::InvalidState);
    const ConfirmResult c = confirm("reveal", confirm_site(m), m.username, nullptr);  // parol ko'rsatish bilan bir xil tasdiq
    if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
    char note[kMaxNote + 1];
    e = vault_.note(p.entry_id, strlen(p.entry_id), note, sizeof note);
    if (e != Err::Ok) return respond_error(id, e);
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(1);
    w.text("note"); w.text(note);
    memset(note, 0, sizeof note);
    send_cbor(w);
    memset(out_, 0, sizeof out_);
    return;
  }

  if (strcmp(p.cmd, "DELETE_ENTRY") == 0) {
    EntryMeta m;
    Err e = vault_.find(p.entry_id, strlen(p.entry_id), &m);
    if (e != Err::Ok) return respond_error(id, e);
    const ConfirmResult c = confirm("delete", confirm_site(m), m.username, nullptr);
    if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
    e = vault_.remove(p.entry_id, strlen(p.entry_id));
    return e == Err::Ok ? respond_empty(id) : respond_error(id, e);
  }

  respond_error(id, Err::Internal);
}

}  // namespace kalit
