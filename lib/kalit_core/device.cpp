#include "device.h"
#include <stdio.h>
#include <string.h>
#include "domain.h"

namespace kalit {

namespace {

// Handshake'dan keyingi so'rov parametrlari NUL bilan tugaydigan nusxalar sifatida saqlanadi
// (so'rov bufer'i javob va hodisalar yuborilganda qayta ishlatiladi).
struct Params {
  char cmd[24];
  char origin[2049];
  char site[kMaxSite + 1];
  char username[kMaxUser + 1];
  char title[kMaxTitle + 1];
  char password[kMaxPassword + 1];
  char master[kMaxMaster + 1];
  char entry_id[64];
  char old_master[kMaxMaster + 1];
  char new_master[kMaxMaster + 1];
  char kind[16];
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

const char* state_name(Vault::State s) {
  switch (s) {
    case Vault::State::Factory: return "FACTORY";
    case Vault::State::Locked: return "LOCKED";
    case Vault::State::Unlocked: return "UNLOCKED";
  }
  return "FACTORY";
}

const char* kind_name(EntryKind k) { return k == EntryKind::Secret ? "secret" : "web"; }

/// Yozuv metasi: {id, kind, site, username, title?, updatedAt}. Secret uchun site = "".
void write_meta(CborWriter& w, const EntryMeta& m) {
  w.map(m.title[0] ? 6 : 5);
  w.text("id"); w.text(m.id);
  w.text("kind"); w.text(kind_name(m.kind));
  w.text("site"); w.text(m.site);
  w.text("username"); w.text(m.username);
  if (m.title[0]) { w.text("title"); w.text(m.title); }
  w.text("updatedAt"); w.uint(m.updated_at);
}

/// Tugma tasdig'idagi "site" qatori: web = domen, secret = nom.
const char* confirm_site(const EntryMeta& m) { return m.kind == EntryKind::Secret ? m.title : m.site; }

constexpr uint32_t kImportWindowMs = 120000;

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
  uint8_t chunk[256];
  const size_t n = link_.read(chunk, sizeof chunk);
  if (n) assembler_.push(chunk, n, &Device::frame_thunk, this);
  if (import_expired()) end_import(false);
  if (display_) {
    if (notice_until_ && (int32_t)(clock_.ms() - notice_until_) >= 0) {
      notice_until_ = 0;
      display_->idle();
    }
    display_->tick(clock_.ms());
  }
}

void Device::frame_thunk(const uint8_t* data, size_t n, void* self) {
  static_cast<Device*>(self)->on_frame(data, n);
}

void Device::end_import(bool notify) {
  if (!import_active_) return;
  import_active_ = false;
  import_left_ = 0;
  if (notify) show_notice("Import tugadi", Notice::Ok);
  else if (display_) display_->idle();
}

void Device::reset_conn() {
  end_import(false);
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

void Device::factory_reset() {
  end_import(false);
  store_.eraseAll();
  generate_keypair(rng_, &device_key_);
  store_.put("dkey", device_key_.priv, 32);
  for (size_t i = 0; i < kMaxHosts; i++) host_used_[i] = false;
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
  Params& p = g_params;
  const bool ok = r.cmd.n < sizeof p.cmd && copy_str(r.cmd, p.cmd, sizeof p.cmd) &&
                  copy_str(r.origin, p.origin, sizeof p.origin) && copy_str(r.site, p.site, sizeof p.site) &&
                  copy_str(r.username, p.username, sizeof p.username) && copy_str(r.title, p.title, sizeof p.title) &&
                  copy_str(r.password, p.password, sizeof p.password) &&
                  copy_str(r.master_password, p.master, sizeof p.master) &&
                  copy_str(r.entry_id, p.entry_id, sizeof p.entry_id) &&
                  copy_str(r.old_password, p.old_master, sizeof p.old_master) &&
                  copy_str(r.new_password, p.new_master, sizeof p.new_master) &&
                  copy_str(r.kind, p.kind, sizeof p.kind);
  if (!ok) {
    respond_error(r.id, Err::InvalidState);
  } else {
    dispatch(r);
  }
  memset(p.password, 0, sizeof p.password);
  memset(p.master, 0, sizeof p.master);
  memset(p.old_master, 0, sizeof p.old_master);
  memset(p.new_master, 0, sizeof p.new_master);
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
  const ConfirmResult r = confirm_wait(button_, clock_, led_, display_);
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

static Err confirm_err(ConfirmResult r) {
  return r == ConfirmResult::Reject ? Err::UserRejected : Err::Timeout;
}

void Device::dispatch(const Request& r) {
  Params& p = g_params;
  const uint32_t id = r.id;
  const bool is_status = strcmp(p.cmd, "GET_STATUS") == 0;
  const bool is_pair = strcmp(p.cmd, "PAIR_HOST") == 0;

  if (!trusted() && !is_status && !is_pair) return respond_error(id, Err::NotTrusted);
  if (import_expired()) end_import(false);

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
    int slot;
    const bool evict = !host_slot_free(&slot);  // to'lgan bo'lsa tugma tasdig'idan keyin eng eskisi chiqariladi
    char line[32];
    snprintf(line, sizeof line, "PAIR CODE %s", sas_);
    log_.line(line);
    const ConfirmResult c = confirm("pair", nullptr, nullptr, sas_);
    if (c != ConfirmResult::Accept) return respond_error(id, confirm_err(c));
    if (evict) {
      for (size_t i = 0; i + 1 < kMaxHosts; i++) {
        memcpy(hosts_[i], hosts_[i + 1], 32);
        save_host((int)i);
      }
      slot = (int)kMaxHosts - 1;
    }
    memcpy(hosts_[slot], host_key_, 32);
    host_used_[slot] = true;
    save_host(slot);
    return respond_empty(id);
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

  if (strcmp(p.cmd, "IMPORT_BEGIN") == 0) {
    const size_t free_slots = kMaxEntries - vault_.count();
    if (import_active_ || !r.has_count || r.count < 1 || r.count > kMaxEntries || r.count > free_slots)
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
    EntryMeta cur;
    Err e = vault_.check_update(p.entry_id, strlen(p.entry_id), u, &cur);
    if (e != Err::Ok) return respond_error(id, e);
    const ConfirmResult c = confirm("update", confirm_site(cur), u.username ? u.username : cur.username, nullptr);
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

  if (strcmp(p.cmd, "LIST") == 0) {
    size_t cursor = 0, count = 0;
    EntryMeta m;
    while (vault_.next(&cursor, &m)) count++;
    CborWriter w(out_, sizeof out_);
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("ok"); w.boolean(true);
    w.text("r"); w.map(1);
    w.text("entries"); w.array(count);
    cursor = 0;
    while (vault_.next(&cursor, &m)) {
      write_meta(w, m);
    }
    if (!w.ok()) return respond_error(id, Err::Internal);
    return send_cbor(w);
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
    const ConfirmResult c = confirm("fill", m.site, m.username, nullptr);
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
    memset(out_, 0, sizeof out_);  // CBOR bufer'ida ochiq parol qolmasin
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
    a.generate_length = r.has_generate_length ? r.generate_length : 20;
    EntryMeta m;
    Err e;
    if (import_active_) {  // tasdiq va ekran yo'q; vault.add o'zi check_add qiladi. Muvaffaqiyatsizlik hisobga olinmaydi.
      e = vault_.add(a, &m);
      if (e != Err::Ok) return respond_error(id, e);
      import_added_++;
      if (--import_left_ == 0) end_import(true);
    } else {
      e = vault_.check_add(a);
      if (e != Err::Ok) return respond_error(id, e);
      const ConfirmResult c = confirm("save", kind == EntryKind::Secret ? p.title : p.site, p.username, nullptr);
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
