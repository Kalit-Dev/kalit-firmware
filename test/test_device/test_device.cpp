#include <unity.h>
#include "../support/test_host.h"

using namespace testhost;

static const char* kMaster = "correct horse battery";

static void params_master(CborWriter& w, const char* pw) {
  w.map(1);
  w.text("masterPassword"); w.text(pw);
}

static bool pair(Rig& rig, Host& host) {
  rig.press_after(700, Press::Short);
  return call(rig, host, "PAIR_HOST").ok();
}

static bool paired_and_unlocked(Rig& rig, Host& host) {
  if (!connect(rig, host) || !pair(rig, host)) return false;
  return call(rig, host, "ONBOARD", [](CborWriter& w) { params_master(w, kMaster); }).ok();
}

static std::string add_entry(Rig& rig, Host& host, const char* origin, const char* site, const char* user) {
  rig.press_after(700, Press::Short);
  Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(4);
    w.text("origin"); w.text(origin);
    w.text("site"); w.text(site);
    w.text("username"); w.text(user);
    w.text("generateLength"); w.uint(20);
  });
  if (!r.ok()) return "";
  return r.result()->get("entry")->get("id")->s;
}

void test_handshake_succeeds_and_sas_matches_device_log() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  TEST_ASSERT_TRUE(host.open);
  TEST_ASSERT_EQUAL(4, host.sas.size());
  rig.press_after(700, Press::Short);
  call(rig, host, "PAIR_HOST");
  TEST_ASSERT_EQUAL(1, rig.log.lines.size());
  TEST_ASSERT_EQUAL_STRING(("PAIR CODE " + host.sas).c_str(), rig.log.lines[0].c_str());
}

void test_display_shows_pair_code_then_notice_then_idle() {
  Rig rig;
  Host host(1);
  connect(rig, host);
  rig.press_after(700, Press::Short);
  call(rig, host, "PAIR_HOST");
  auto& ev = rig.display.events;
  TEST_ASSERT_EQUAL_STRING("idle", ev.front().c_str());  // begin()
  TEST_ASSERT_EQUAL_STRING(("ask:pair|||" + host.sas).c_str(), ev[1].c_str());
  TEST_ASSERT_EQUAL_STRING("notice:Qabul qilindi", ev[2].c_str());
  rig.clock.t += 2000;
  rig.dev->loop();  // xabar muddati tugagach idle'ga qaytadi
  TEST_ASSERT_EQUAL_STRING("idle", ev.back().c_str());
}

void test_display_shows_reject_and_timeout() {
  Rig rig;
  Host host(1);
  connect(rig, host);
  call(rig, host, "PAIR_HOST");  // bosilmadi
  TEST_ASSERT_EQUAL_STRING("notice:Vaqt tugadi", rig.display.events.back().c_str());
  rig.press_after(700, Press::Long);
  call(rig, host, "PAIR_HOST");
  TEST_ASSERT_EQUAL_STRING("notice:Rad etildi", rig.display.events.back().c_str());
}

void test_frames_before_handshake_are_ignored() {
  Rig rig;
  Bytes junk(40, 0xab);
  TEST_ASSERT_EQUAL(0, rig.exchange(junk).size());
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));  // keyin ham normal ishlaydi
}

void test_wrong_protocol_version_closes_the_session() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host, /*hello_v=*/2));
  Reply r = call(rig, host, "GET_STATUS");
  TEST_ASSERT_EQUAL(0, r.response.m.size());  // qurilma javob bermaydi (Idle)
}

void test_unknown_host_gets_status_but_everything_else_is_not_trusted() {
  Rig rig;
  Host host(1);
  connect(rig, host);
  Reply st = call(rig, host, "GET_STATUS");
  TEST_ASSERT_TRUE(st.ok());
  TEST_ASSERT_EQUAL_STRING("FACTORY", st.result()->get("state")->s.c_str());
  TEST_ASSERT_FALSE(st.result()->get("hostTrusted")->b);
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", call(rig, host, "LIST").error().c_str());
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", call(rig, host, "ONBOARD", [](CborWriter& w) { params_master(w, kMaster); }).error().c_str());
}

void test_pair_host_accepts_on_short_press_and_emits_confirm_events() {
  Rig rig;
  Host host(1);
  connect(rig, host);
  rig.press_after(700, Press::Short);
  Reply r = call(rig, host, "PAIR_HOST");
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL(2, r.events.size());
  TEST_ASSERT_EQUAL_STRING("CONFIRM_PENDING", r.events[0].get("ev")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("pair", r.events[0].get("d")->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING(host.sas.c_str(), r.events[0].get("d")->get("code")->s.c_str());
  TEST_ASSERT_EQUAL_UINT64(10000, r.events[0].get("d")->get("timeoutMs")->u);
  TEST_ASSERT_EQUAL_STRING("CONFIRM_DONE", r.events[1].get("ev")->s.c_str());
  TEST_ASSERT_TRUE(call(rig, host, "GET_STATUS").result()->get("hostTrusted")->b);
}

void test_pair_host_times_out_and_rejects_on_long_press() {
  Rig rig;
  Host host(1);
  connect(rig, host);
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "PAIR_HOST").error().c_str());  // bosilmadi
  rig.press_after(700, Press::Long);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", call(rig, host, "PAIR_HOST").error().c_str());
  TEST_ASSERT_FALSE(call(rig, host, "GET_STATUS").result()->get("hostTrusted")->b);
}

void test_press_during_guard_window_is_ignored() {
  Rig rig;
  Host host(1);
  connect(rig, host);
  rig.press_after(100, Press::Short);  // guard ichida
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "PAIR_HOST").error().c_str());
}

void test_fifth_host_evicts_the_oldest_after_button_confirmation() {
  Rig rig;
  for (uint8_t i = 1; i <= 4; i++) {
    Host h(i);
    TEST_ASSERT_TRUE(connect(rig, h));
    TEST_ASSERT_TRUE(pair(rig, h));
  }
  Host fifth(5);
  TEST_ASSERT_TRUE(connect(rig, fifth));
  TEST_ASSERT_TRUE(pair(rig, fifth));  // tugma bilan tasdiqlansa o'rin bo'shatiladi
  TEST_ASSERT_TRUE(call(rig, fifth, "GET_STATUS").result()->get("hostTrusted")->b);
  Host first(1);
  TEST_ASSERT_TRUE(connect(rig, first));
  TEST_ASSERT_FALSE(call(rig, first, "GET_STATUS").result()->get("hostTrusted")->b);  // eng eskisi chiqarildi
  Host second(2);
  TEST_ASSERT_TRUE(connect(rig, second));
  TEST_ASSERT_TRUE(call(rig, second, "GET_STATUS").result()->get("hostTrusted")->b);
  // rad etilsa hech narsa o'zgarmaydi
  Host sixth(6);
  connect(rig, sixth);
  rig.press_after(700, Press::Long);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", call(rig, sixth, "PAIR_HOST").error().c_str());
  Host again2(2);
  connect(rig, again2);
  TEST_ASSERT_TRUE(call(rig, again2, "GET_STATUS").result()->get("hostTrusted")->b);
}

void test_vault_is_loaded_in_begin_not_in_the_constructor() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  rig.store.ready = false;  // ESP32: NVS hali begin() qilinmagan paytda global Device quriladi
  rig.dev.reset(new Device(rig.link, rig.rng, rig.store, rig.button, rig.clock, rig.led, rig.log));
  rig.store.ready = true;
  rig.dev->begin();
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  Reply st = call(rig, again, "GET_STATUS");
  TEST_ASSERT_EQUAL_STRING("LOCKED", st.result()->get("state")->s.c_str());  // FACTORY emas
}

void test_full_flow_add_lock_unlock_fill() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_entry(rig, host, "https://accounts.example.com", "example.com", "ali");
  TEST_ASSERT_EQUAL(36, id.size());
  TEST_ASSERT_TRUE(call(rig, host, "LOCK").ok());
  TEST_ASSERT_EQUAL_STRING("LOCKED", call(rig, host, "LIST").error().c_str());
  TEST_ASSERT_TRUE(call(rig, host, "UNLOCK", [](CborWriter& w) { params_master(w, kMaster); }).ok());

  Reply list = call(rig, host, "LIST");
  TEST_ASSERT_TRUE(list.ok());
  TEST_ASSERT_EQUAL(1, list.result()->get("entries")->a.size());
  TEST_ASSERT_EQUAL_STRING("example.com", list.result()->get("entries")->a[0].get("site")->s.c_str());

  rig.press_after(700, Press::Short);
  Reply fill = call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
    w.map(2);
    w.text("id"); w.text(id.c_str());
    w.text("origin"); w.text("https://mail.example.com");
  });
  TEST_ASSERT_TRUE(fill.ok());
  TEST_ASSERT_EQUAL_STRING("ali", fill.result()->get("username")->s.c_str());
  TEST_ASSERT_EQUAL(20, fill.result()->get("password")->s.size());
  TEST_ASSERT_EQUAL_STRING("fill", fill.events[0].get("d")->get("action")->s.c_str());
}

void test_origin_checks_happen_on_the_device() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  std::string id = add_entry(rig, host, "https://example.com", "example.com", "ali");
  rig.press_after(700, Press::Short);
  Reply bad = call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
    w.map(2);
    w.text("id"); w.text(id.c_str());
    w.text("origin"); w.text("https://notexample.com");
  });
  TEST_ASSERT_EQUAL_STRING("ORIGIN_MISMATCH", bad.error().c_str());
  TEST_ASSERT_EQUAL(0, bad.events.size());  // tasdiq so'ralmagan
  TEST_ASSERT_EQUAL(0, add_entry(rig, host, "https://example.com", "evil.com", "x").size());
  TEST_ASSERT_EQUAL(0, add_entry(rig, host, "https://example.com", "com", "x").size());
}

void test_state_survives_reboot_including_host_pin_and_device_key() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  Bytes device_key_before = host.device_pub;
  rig.boot();  // qayta ishga tushish, xotira saqlanadi
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_TRUE(again.device_pub == device_key_before);
  Reply st = call(rig, again, "GET_STATUS");
  TEST_ASSERT_TRUE(st.result()->get("hostTrusted")->b);
  TEST_ASSERT_EQUAL_STRING("LOCKED", st.result()->get("state")->s.c_str());
}

void test_ten_bad_passwords_wipe_pins_vault_and_device_key() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  add_entry(rig, host, "https://example.com", "example.com", "ali");
  Bytes key_before = host.device_pub;
  call(rig, host, "LOCK");
  std::string last;
  for (int i = 0; i < 10; i++) last = call(rig, host, "UNLOCK", [](CborWriter& w) { params_master(w, "wrong wrong wrong"); }).error();
  TEST_ASSERT_EQUAL_STRING("WIPED", last.c_str());
  TEST_ASSERT_EQUAL(0, call(rig, host, "LIST").response.m.size());  // sessiya yopilgan (eski kalit bilan davom etib bo'lmaydi)

  Host again(1);  // xuddi shu host kaliti
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_TRUE(again.device_pub != key_before);  // qurilma kaliti yangi
  Reply st = call(rig, again, "GET_STATUS");
  TEST_ASSERT_EQUAL_STRING("FACTORY", st.result()->get("state")->s.c_str());
  TEST_ASSERT_FALSE(st.result()->get("hostTrusted")->b);
}

void test_tampered_frame_closes_session_but_new_handshake_works() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  Bytes req = host.request("GET_STATUS", [](CborWriter& w) { w.map(0); });
  req[0] ^= 1;
  auto closed = rig.exchange(req);
  TEST_ASSERT_EQUAL(1, closed.size());  // qurilma kanalni yopayotganini shifrlangan hodisa bilan bildiradi
  TEST_ASSERT_EQUAL_STRING("CLOSED", host.open_frame(closed[0]).get("ev")->s.c_str());
  // qurilma sessiyani yopdi: shifrlangan so'rovlarga javob yo'q
  TEST_ASSERT_EQUAL(0, call(rig, host, "GET_STATUS").response.m.size());
  Host fresh(1);
  TEST_ASSERT_TRUE(connect(rig, fresh));
  TEST_ASSERT_TRUE(call(rig, fresh, "GET_STATUS").result()->get("hostTrusted")->b);
}

void test_oversized_and_malformed_params_are_rejected_not_crashed() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  std::string huge(3000, 'a');
  Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(3);
    w.text("origin"); w.text("https://example.com");
    w.text("site"); w.text("example.com");
    w.text("username"); w.text(huge.c_str());
  });
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", r.error().c_str());
  TEST_ASSERT_EQUAL_STRING("INTERNAL", call(rig, host, "NO_SUCH_COMMAND").error().c_str());
}


static const char* kNewMaster = "brand new master pass";

static Reply change_master(Rig& rig, Host& host, const char* oldp, const char* newp, Press press = Press::Short) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "CHANGE_MASTER", [&](CborWriter& w) {
    w.map(2);
    w.text("oldPassword"); w.text(oldp);
    w.text("newPassword"); w.text(newp);
  });
  rig.button.events.clear();  // so'rov tasdiqqacha yetmagan bo'lsa, qolgan bosish keyingisiga o'tmasin
  return r;
}

static Reply update_entry(Rig& rig, Host& host, const std::string& id, const char* title, const char* user,
                          const char* pass, Press press = Press::Short) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) {
    w.map(1 + (title ? 1 : 0) + (user ? 1 : 0) + (pass ? 1 : 0));
    w.text("id"); w.text(id.c_str());
    if (title) { w.text("title"); w.text(title); }
    if (user) { w.text("username"); w.text(user); }
    if (pass) { w.text("password"); w.text(pass); }
  });
  rig.button.events.clear();
  return r;
}

static Reply get_cred(Rig& rig, Host& host, const std::string& id) {
  rig.press_after(700, Press::Short);
  return call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
    w.map(2);
    w.text("id"); w.text(id.c_str());
    w.text("origin"); w.text("https://example.com");
  });
}

void test_change_master_reencrypts_entries_and_old_password_dies() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_entry(rig, host, "https://example.com", "example.com", "ali");
  std::string pw_before = get_cred(rig, host, id).result()->get("password")->s;
  Reply r = change_master(rig, host, kMaster, kNewMaster);
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL_STRING("master", r.events[0].get("d")->get("action")->s.c_str());
  TEST_ASSERT_FALSE(rig.store.contains(kNewMaster));
  rig.boot();  // qayta ishga tushish: faqat yangi parol ochadi
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", call(rig, again, "UNLOCK", [](CborWriter& w) { params_master(w, kMaster); }).error().c_str());
  TEST_ASSERT_TRUE(call(rig, again, "UNLOCK", [](CborWriter& w) { params_master(w, kNewMaster); }).ok());
  Reply c = get_cred(rig, again, id);
  TEST_ASSERT_TRUE(c.ok());
  TEST_ASSERT_EQUAL_STRING(pw_before.c_str(), c.result()->get("password")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("ali", c.result()->get("username")->s.c_str());
}

void test_change_master_wrong_old_password_counts_toward_wipe() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  add_entry(rig, host, "https://example.com", "example.com", "ali");
  Reply r = change_master(rig, host, "wrong wrong wrong", kNewMaster);
  TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", r.error().c_str());
  TEST_ASSERT_EQUAL(0, r.events.size());  // tasdiq so'ralmagan
  TEST_ASSERT_EQUAL(9, call(rig, host, "GET_STATUS").result()->get("attemptsLeft")->u);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", change_master(rig, host, kMaster, kNewMaster, Press::Long).error().c_str());
  TEST_ASSERT_EQUAL(10, call(rig, host, "GET_STATUS").result()->get("attemptsLeft")->u);
  std::string last;
  for (int i = 0; i < 10; i++) last = change_master(rig, host, "wrong wrong wrong", kNewMaster).error();
  TEST_ASSERT_EQUAL_STRING("WIPED", last.c_str());
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_EQUAL_STRING("FACTORY", call(rig, again, "GET_STATUS").result()->get("state")->s.c_str());
}

void test_change_master_validation_reject_and_timeout_leave_state() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  std::string id = add_entry(rig, host, "https://example.com", "example.com", "ali");
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", change_master(rig, host, kMaster, "short").error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", change_master(rig, host, "", kNewMaster).error().c_str());
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", change_master(rig, host, kMaster, kNewMaster, Press::Long).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "CHANGE_MASTER", [](CborWriter& w) {
    w.map(2); w.text("oldPassword"); w.text(kMaster); w.text("newPassword"); w.text(kNewMaster);
  }).error().c_str());
  call(rig, host, "LOCK");
  TEST_ASSERT_EQUAL_STRING("LOCKED", change_master(rig, host, kMaster, kNewMaster).error().c_str());
  TEST_ASSERT_TRUE(call(rig, host, "UNLOCK", [](CborWriter& w) { params_master(w, kMaster); }).ok());
  TEST_ASSERT_TRUE(get_cred(rig, host, id).ok());
}

void test_update_entry_changes_fields_keeps_site() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  std::string id = add_entry(rig, host, "https://example.com", "example.com", "ali");
  Reply r = update_entry(rig, host, id, "Work", "vali", "new-secret-pw");
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL_STRING("update", r.events[0].get("d")->get("action")->s.c_str());
  const V* e = r.result()->get("entry");
  TEST_ASSERT_EQUAL_STRING(id.c_str(), e->get("id")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("example.com", e->get("site")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("vali", e->get("username")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("Work", e->get("title")->s.c_str());
  Reply c = get_cred(rig, host, id);
  TEST_ASSERT_EQUAL_STRING("vali", c.result()->get("username")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("new-secret-pw", c.result()->get("password")->s.c_str());
  // faqat sarlavha: boshqalar o'zgarmaydi; "" sarlavhani tozalaydi
  TEST_ASSERT_TRUE(update_entry(rig, host, id, "", nullptr, nullptr).ok());
  Reply l = call(rig, host, "LIST");
  TEST_ASSERT_TRUE(l.result()->get("entries")->a[0].get("title") == nullptr);
  TEST_ASSERT_EQUAL_STRING("vali", l.result()->get("entries")->a[0].get("username")->s.c_str());
}

void test_update_entry_errors_and_reject_leave_entry_unchanged() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  std::string id = add_entry(rig, host, "https://example.com", "example.com", "ali");
  std::string pw = get_cred(rig, host, id).result()->get("password")->s;
  TEST_ASSERT_EQUAL_STRING("NOT_FOUND", update_entry(rig, host, std::string(36, 'x'), nullptr, "u", nullptr).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", update_entry(rig, host, id, nullptr, nullptr, nullptr).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", update_entry(rig, host, id, nullptr, "", nullptr).error().c_str());
  std::string big(150, 'u');  // site(11)+150 > 160
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", update_entry(rig, host, id, nullptr, big.c_str(), nullptr).error().c_str());
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", update_entry(rig, host, id, "T", "zzz", "p", Press::Long).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) {
    w.map(2); w.text("id"); w.text(id.c_str()); w.text("username"); w.text("zzz");
  }).error().c_str());
  Reply c = get_cred(rig, host, id);
  TEST_ASSERT_EQUAL_STRING("ali", c.result()->get("username")->s.c_str());
  TEST_ASSERT_EQUAL_STRING(pw.c_str(), c.result()->get("password")->s.c_str());
}

static std::string fp_of(const Host& h) {
  uint8_t d[32];
  crypto::sha256(h.s.pub, 32, d);
  static const char hx[] = "0123456789abcdef";
  std::string s;
  for (int i = 0; i < 8; i++) { s += hx[d[i] >> 4]; s += hx[d[i] & 15]; }
  return s;
}

static Reply revoke(Rig& rig, Host& host, uint64_t slot, Press press = Press::Short) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "REVOKE_HOST", [&](CborWriter& w) { w.map(1); w.text("slot"); w.uint(slot); });
  rig.button.events.clear();
  return r;
}

void test_list_hosts_shows_fingerprints_and_current() {
  Rig rig;
  Host h1(1), h2(2);
  TEST_ASSERT_TRUE(connect(rig, h1));
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", call(rig, h1, "LIST_HOSTS").error().c_str());
  TEST_ASSERT_TRUE(pair(rig, h1));
  TEST_ASSERT_TRUE(connect(rig, h2));
  TEST_ASSERT_TRUE(pair(rig, h2));
  Reply r = call(rig, h2, "LIST_HOSTS");  // vault FACTORY: baribir ishlaydi
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL(0, r.events.size());
  auto& a = r.result()->get("hosts")->a;
  TEST_ASSERT_EQUAL(2, a.size());
  TEST_ASSERT_EQUAL(0, a[0].get("slot")->u);
  TEST_ASSERT_EQUAL_STRING(fp_of(h1).c_str(), a[0].get("fp")->s.c_str());
  TEST_ASSERT_FALSE(a[0].get("current")->b);
  TEST_ASSERT_EQUAL(1, a[1].get("slot")->u);
  TEST_ASSERT_EQUAL_STRING(fp_of(h2).c_str(), a[1].get("fp")->s.c_str());
  TEST_ASSERT_EQUAL(16, a[1].get("fp")->s.size());
  TEST_ASSERT_TRUE(a[1].get("current")->b);
}

void test_revoke_host_other_current_and_errors() {
  Rig rig;
  Host h1(1), h2(2);
  connect(rig, h1);
  pair(rig, h1);
  connect(rig, h2);
  pair(rig, h2);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", revoke(rig, h2, 4).error().c_str());
  TEST_ASSERT_EQUAL_STRING("NOT_FOUND", revoke(rig, h2, 3).error().c_str());
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", revoke(rig, h2, 0, Press::Long).error().c_str());
  TEST_ASSERT_EQUAL(2, call(rig, h2, "LIST_HOSTS").result()->get("hosts")->a.size());
  Reply r = revoke(rig, h2, 0);  // boshqa host
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL_STRING("revoke", r.events[0].get("d")->get("action")->s.c_str());
  Reply lh = call(rig, h2, "LIST_HOSTS");
  auto& a = lh.result()->get("hosts")->a;
  TEST_ASSERT_EQUAL(1, a.size());
  TEST_ASSERT_EQUAL(1, a[0].get("slot")->u);
  rig.boot();  // NVS'dan ham o'chgan
  Host h1b(1);
  connect(rig, h1b);
  TEST_ASSERT_FALSE(call(rig, h1b, "GET_STATUS").result()->get("hostTrusted")->b);
  Host h2b(2);
  connect(rig, h2b);
  // o'zini o'chirish: javob, keyin CLOSED, keyin sessiya yo'q
  rig.press_after(700, Press::Short);
  auto frames = rig.exchange(h2b.request("REVOKE_HOST", [](CborWriter& w) { w.map(1); w.text("slot"); w.uint(1); }));
  TEST_ASSERT_TRUE(frames.size() >= 3);
  std::vector<V> v;
  for (auto& f : frames) v.push_back(h2b.open_frame(f));
  TEST_ASSERT_TRUE(v[v.size() - 2].get("ok") && v[v.size() - 2].get("ok")->b);
  TEST_ASSERT_EQUAL_STRING("CLOSED", v.back().get("ev")->s.c_str());
  TEST_ASSERT_EQUAL(0, call(rig, h2b, "GET_STATUS").response.m.size());
  Host h2c(2);
  connect(rig, h2c);
  TEST_ASSERT_FALSE(call(rig, h2c, "GET_STATUS").result()->get("hostTrusted")->b);
}

static std::string add_secret(Rig& rig, Host& host, const char* title, const char* user, const char* pass,
                              Press press = Press::Short, Reply* out = nullptr) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(2 + (user ? 1 : 0) + (pass ? 1 : 0) + 1);
    w.text("kind"); w.text("secret");
    w.text("title"); w.text(title);
    if (user) { w.text("username"); w.text(user); }
    if (pass) { w.text("password"); w.text(pass); }
    w.text("origin"); w.text("https://ignored.example");  // e'tiborsiz
  });
  rig.button.events.clear();
  if (out) *out = r;
  if (!r.ok()) return "";
  return r.result()->get("entry")->get("id")->s;
}

static Reply reveal(Rig& rig, Host& host, const std::string& id, Press press = Press::Short) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "REVEAL_SECRET", [&](CborWriter& w) { w.map(1); w.text("id"); w.text(id.c_str()); });
  rig.button.events.clear();
  return r;
}

void test_secret_add_list_and_confirm_info() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  Reply r;
  std::string id = add_secret(rig, host, "Office WiFi", nullptr, "wifi-pass-1", Press::Short, &r);
  TEST_ASSERT_TRUE(r.ok());
  const V* d = r.events[0].get("d");
  TEST_ASSERT_EQUAL_STRING("save", d->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("Office WiFi", d->get("site")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("secret", r.result()->get("entry")->get("kind")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("", r.result()->get("entry")->get("site")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("Office WiFi", r.result()->get("entry")->get("title")->s.c_str());
  std::string web = add_entry(rig, host, "https://example.com", "example.com", "ali");
  Reply l = call(rig, host, "LIST");
  const auto& es = l.result()->get("entries")->a;
  TEST_ASSERT_EQUAL(2, es.size());
  TEST_ASSERT_EQUAL_STRING("secret", es[0].get("kind")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("", es[0].get("site")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("", es[0].get("username")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("web", es[1].get("kind")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("example.com", es[1].get("site")->s.c_str());
  // generateLength bilan ham, explicit kind=web ham ishlaydi
  rig.press_after(700, Press::Short);
  Reply g = call(rig, host, "ADD_ENTRY", [](CborWriter& w) {
    w.map(3); w.text("kind"); w.text("secret"); w.text("title"); w.text("Gen"); w.text("generateLength"); w.uint(24);
  });
  TEST_ASSERT_TRUE(g.ok());
  rig.press_after(700, Press::Short);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", call(rig, host, "ADD_ENTRY", [](CborWriter& w) {
    w.map(2); w.text("kind"); w.text("bogus"); w.text("title"); w.text("x");
  }).error().c_str());
  rig.button.events.clear();
}

void test_secret_add_validation_reject_timeout() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  TEST_ASSERT_EQUAL_STRING("", add_secret(rig, host, "", "u", "p").c_str());  // title majburiy
  std::string t65(65, 't');
  TEST_ASSERT_EQUAL_STRING("", add_secret(rig, host, t65.c_str(), "u", "p").c_str());
  std::string t64(64, 't'), u97(97, 'u'), u96(96, 'u');
  TEST_ASSERT_EQUAL_STRING("", add_secret(rig, host, t64.c_str(), u97.c_str(), "p").c_str());  // 161 > 160
  TEST_ASSERT_TRUE(add_secret(rig, host, t64.c_str(), u96.c_str(), "p") != "");
  Reply r;
  add_secret(rig, host, "T", "u", "p", Press::Long, &r);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", r.error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "ADD_ENTRY", [](CborWriter& w) {
    w.map(3); w.text("kind"); w.text("secret"); w.text("title"); w.text("T"); w.text("password"); w.text("p");
  }).error().c_str());
  TEST_ASSERT_EQUAL(1, call(rig, host, "LIST").result()->get("entries")->a.size());
}

void test_get_credential_on_secret_is_always_origin_mismatch() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  std::string id = add_secret(rig, host, "Srv", "root", "rootpw");
  for (const char* origin : {"https://example.com", "https://", "", "https://srv"}) {
    rig.press_after(700, Press::Short);
    Reply r = call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
      w.map(2); w.text("id"); w.text(id.c_str()); w.text("origin"); w.text(origin);
    });
    rig.button.events.clear();
    TEST_ASSERT_EQUAL_STRING("ORIGIN_MISMATCH", r.error().c_str());
    TEST_ASSERT_EQUAL(0, r.events.size());  // tugma so'ralmaydi
  }
}

void test_reveal_secret_flow() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  std::string id = add_secret(rig, host, "E-IMZO", "user1", "imzo-pass");
  Reply r = reveal(rig, host, id);
  TEST_ASSERT_TRUE(r.ok());
  const V* d = r.events[0].get("d");
  TEST_ASSERT_EQUAL_STRING("reveal", d->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("E-IMZO", d->get("site")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("user1", d->get("username")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("user1", r.result()->get("username")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("imzo-pass", r.result()->get("password")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("ask:reveal|E-IMZO|user1|", rig.display.events[rig.display.events.size() - 2].c_str());
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", reveal(rig, host, id, Press::Long).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "REVEAL_SECRET", [&](CborWriter& w) {
    w.map(1); w.text("id"); w.text(id.c_str());
  }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("NOT_FOUND", reveal(rig, host, std::string(36, 'x')).error().c_str());
}

void test_reveal_secret_wrong_kind_locked_untrusted() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  std::string web = add_entry(rig, host, "https://example.com", "example.com", "ali");
  std::string sec = add_secret(rig, host, "S", "u", "p");
  Reply r = reveal(rig, host, web);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", r.error().c_str());
  TEST_ASSERT_EQUAL(0, r.events.size());
  call(rig, host, "LOCK");
  TEST_ASSERT_EQUAL_STRING("LOCKED", reveal(rig, host, sec).error().c_str());
  Host other(2);
  TEST_ASSERT_TRUE(connect(rig, other));
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", reveal(rig, other, sec).error().c_str());
}

void test_update_and_delete_secret() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  std::string id = add_secret(rig, host, "Srv", "root", "rootpw");
  Reply r = update_entry(rig, host, id, "Server 2", "admin", "newpw");
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL_STRING("update", r.events[0].get("d")->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("Srv", r.events[0].get("d")->get("site")->s.c_str());  // joriy nom
  TEST_ASSERT_EQUAL_STRING("admin", r.events[0].get("d")->get("username")->s.c_str());
  const V* e = r.result()->get("entry");
  TEST_ASSERT_EQUAL_STRING("secret", e->get("kind")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("", e->get("site")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("Server 2", e->get("title")->s.c_str());
  Reply rv = reveal(rig, host, id);
  TEST_ASSERT_EQUAL_STRING("admin", rv.result()->get("username")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("newpw", rv.result()->get("password")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", update_entry(rig, host, id, "", nullptr, nullptr).error().c_str());
  TEST_ASSERT_TRUE(update_entry(rig, host, id, nullptr, "", nullptr).ok());  // bo'sh username mumkin
  // delete
  rig.press_after(700, Press::Short);
  Reply d = call(rig, host, "DELETE_ENTRY", [&](CborWriter& w) { w.map(1); w.text("id"); w.text(id.c_str()); });
  TEST_ASSERT_TRUE(d.ok());
  TEST_ASSERT_EQUAL_STRING("delete", d.events[0].get("d")->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("Server 2", d.events[0].get("d")->get("site")->s.c_str());
  TEST_ASSERT_EQUAL(0, call(rig, host, "LIST").result()->get("entries")->a.size());
}

void test_change_master_keeps_kind_and_capacity_counts_both() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  std::string sec = add_secret(rig, host, "S", "u", "secret-pw");
  std::string web = add_entry(rig, host, "https://example.com", "example.com", "ali");
  TEST_ASSERT_TRUE(change_master(rig, host, kMaster, kNewMaster).ok());
  rig.boot();
  Host again(1);
  connect(rig, again);
  TEST_ASSERT_TRUE(call(rig, again, "UNLOCK", [](CborWriter& w) { params_master(w, kNewMaster); }).ok());
  Reply l = call(rig, again, "LIST");
  TEST_ASSERT_EQUAL_STRING("secret", l.result()->get("entries")->a[0].get("kind")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("web", l.result()->get("entries")->a[1].get("kind")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("secret-pw", reveal(rig, again, sec).result()->get("password")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("ORIGIN_MISMATCH", get_cred(rig, again, sec).error().c_str());
  rig.button.events.clear();
  TEST_ASSERT_TRUE(get_cred(rig, again, web).ok());
  // sig'im: 30 ta yana (jami 32), 33-si rad
  for (int i = 0; i < 30; i++) {
    TEST_ASSERT_TRUE(add_secret(rig, again, ("n" + std::to_string(i)).c_str(), "u", "p") != "");
  }
  TEST_ASSERT_EQUAL_STRING("", add_secret(rig, again, "over", "u", "p").c_str());
  TEST_ASSERT_EQUAL_STRING("", add_entry(rig, again, "https://a.com", "a.com", "u").c_str());
}

// ---- v0.4.0: bitta tasdiq bilan import sessiyasi ----
static Reply import_begin(Rig& rig, Host& host, uint64_t count, Press press = Press::Short) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "IMPORT_BEGIN", [&](CborWriter& w) { w.map(1); w.text("count"); w.uint(count); });
  rig.button.events.clear();
  return r;
}

static Reply import_end(Rig& rig, Host& host) { return call(rig, host, "IMPORT_END"); }

// Tugmasiz ADD_ENTRY (web yoki secret).
static Reply quick_add(Rig& rig, Host& host, int i, bool secret = false) {
  const std::string n = "n" + std::to_string(i);
  return call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    if (secret) {
      w.map(3); w.text("kind"); w.text("secret"); w.text("title"); w.text(n.c_str()); w.text("password"); w.text("pw");
    } else {
      const std::string site = n + ".com", origin = "https://" + site;
      w.map(4); w.text("origin"); w.text(origin.c_str()); w.text("site"); w.text(site.c_str());
      w.text("username"); w.text("u"); w.text("password"); w.text("pw");
    }
  });
}

void test_import_begin_confirm_info_and_adds_without_events() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  Reply b = import_begin(rig, host, 3);
  // import_begin tozalaydi tugma hodisalarini, ammo javob hodisalari saqlanadi
  TEST_ASSERT_TRUE(b.ok());
  TEST_ASSERT_EQUAL(2, b.events.size());
  const V* d = b.events[0].get("d");
  TEST_ASSERT_EQUAL_STRING("import", d->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("3 ta yozuv", d->get("site")->s.c_str());
  TEST_ASSERT_NULL(d->get("username"));
  TEST_ASSERT_NULL(d->get("code"));
  for (int i = 0; i < 3; i++) {
    Reply r = quick_add(rig, host, i, i == 1);
    TEST_ASSERT_TRUE(r.ok());
    TEST_ASSERT_EQUAL(0, r.events.size());
  }
  TEST_ASSERT_EQUAL(0, rig.button.events.size());
  TEST_ASSERT_EQUAL(3, call(rig, host, "LIST").result()->get("entries")->a.size());
  // sessiya tugadi: IMPORT_END -> 0 (idempotent), keyingi add yana tasdiq talab qiladi
  TEST_ASSERT_EQUAL(0, import_end(rig, host).result()->get("added")->u);
  rig.press_after(700, Press::Short);
  Reply r = quick_add(rig, host, 9);
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL(2, r.events.size());
}

void test_import_count_exhaustion_ends_session_with_notice() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  import_begin(rig, host, 2);
  rig.display.events.clear();
  TEST_ASSERT_TRUE(quick_add(rig, host, 1).ok());
  TEST_ASSERT_EQUAL(0, rig.display.events.size());  // har yozuvga ekran chizilmaydi
  TEST_ASSERT_TRUE(quick_add(rig, host, 2).ok());
  TEST_ASSERT_EQUAL(1, rig.display.events.size());
  TEST_ASSERT_EQUAL_STRING("notice:Import tugadi", rig.display.events[0].c_str());
  // 3-chi: tasdiq kerak; bosish yo'q -> timeout
  Reply r = quick_add(rig, host, 3);
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", r.error().c_str());
}

void test_import_expires_after_120s() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  import_begin(rig, host, 5);
  TEST_ASSERT_TRUE(quick_add(rig, host, 1).ok());
  rig.clock.t += 119000;
  TEST_ASSERT_TRUE(quick_add(rig, host, 2).ok());
  rig.clock.t += 2000;
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", quick_add(rig, host, 3).error().c_str());
  TEST_ASSERT_EQUAL(0, import_end(rig, host).result()->get("added")->u);
  // loop() ham tugatadi
  import_begin(rig, host, 5);
  rig.clock.t += 121000;
  rig.dev->loop();
  TEST_ASSERT_EQUAL(0, import_end(rig, host).result()->get("added")->u);
}

void test_import_end_returns_added_and_is_idempotent() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  TEST_ASSERT_EQUAL(0, import_end(rig, host).result()->get("added")->u);  // sessiyasiz
  import_begin(rig, host, 5);
  quick_add(rig, host, 1);
  quick_add(rig, host, 2);
  TEST_ASSERT_EQUAL(2, import_end(rig, host).result()->get("added")->u);
  TEST_ASSERT_EQUAL(0, import_end(rig, host).result()->get("added")->u);
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", quick_add(rig, host, 3).error().c_str());
}

void test_import_end_needs_trusted_host() {
  Rig rig;
  Host host(1), other(2);
  paired_and_unlocked(rig, host);
  connect(rig, other);
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", import_end(rig, other).error().c_str());
  rig.press_after(700, Press::Short);
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", call(rig, other, "IMPORT_BEGIN", [](CborWriter& w) {
    w.map(1); w.text("count"); w.uint(1);
  }).error().c_str());
  rig.button.events.clear();
}

void test_import_ended_by_lock_and_connection_reset() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  import_begin(rig, host, 5);
  TEST_ASSERT_TRUE(quick_add(rig, host, 1).ok());
  TEST_ASSERT_TRUE(call(rig, host, "LOCK").ok());
  TEST_ASSERT_TRUE(call(rig, host, "UNLOCK", [](CborWriter& w) { params_master(w, kMaster); }).ok());
  TEST_ASSERT_EQUAL(0, import_end(rig, host).result()->get("added")->u);
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", quick_add(rig, host, 2).error().c_str());
  // ulanish uzilishi: yangi handshake sessiyani o'chiradi
  import_begin(rig, host, 5);
  TEST_ASSERT_TRUE(quick_add(rig, host, 3).ok());
  Host again(1);
  connect(rig, again);
  TEST_ASSERT_EQUAL(0, import_end(rig, again).result()->get("added")->u);
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", quick_add(rig, again, 4).error().c_str());
}

void test_import_reject_timeout_open_no_session() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", import_begin(rig, host, 2, Press::Long).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", quick_add(rig, host, 1).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", import_begin(rig, host, 2, Press::None).error().c_str());
  TEST_ASSERT_EQUAL(0, import_end(rig, host).result()->get("added")->u);
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", quick_add(rig, host, 1).error().c_str());
}

void test_import_count_validation_and_capacity() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", import_begin(rig, host, 0).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", import_begin(rig, host, 33).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", import_begin(rig, host, 1000000).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", call(rig, host, "IMPORT_BEGIN").error().c_str());
  // 2 ta band -> 31 sig'maydi, 30 sig'adi
  add_secret(rig, host, "A", "u", "p");
  add_entry(rig, host, "https://example.com", "example.com", "ali");
  Reply b = import_begin(rig, host, 31);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", b.error().c_str());
  TEST_ASSERT_EQUAL(0, b.events.size());  // tasdiq so'ralmadi
  TEST_ASSERT_TRUE(import_begin(rig, host, 30).ok());
  for (int i = 0; i < 30; i++) TEST_ASSERT_TRUE(quick_add(rig, host, i).ok());
  TEST_ASSERT_EQUAL(32, call(rig, host, "LIST").result()->get("entries")->a.size());
}

void test_import_second_begin_and_locked_vault() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  TEST_ASSERT_TRUE(import_begin(rig, host, 3).ok());
  Reply b = import_begin(rig, host, 3);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", b.error().c_str());
  TEST_ASSERT_EQUAL(0, b.events.size());
  TEST_ASSERT_TRUE(quick_add(rig, host, 1).ok());  // eski sessiya buzilmagan
  TEST_ASSERT_EQUAL(1, import_end(rig, host).result()->get("added")->u);
  call(rig, host, "LOCK");
  TEST_ASSERT_EQUAL_STRING("LOCKED", import_begin(rig, host, 1).error().c_str());
}

void test_import_failed_add_does_not_consume_or_end() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  import_begin(rig, host, 2);
  // origin mos emas, kind noto'g'ri, secret title yo'q
  TEST_ASSERT_EQUAL_STRING("ORIGIN_MISMATCH", call(rig, host, "ADD_ENTRY", [](CborWriter& w) {
    w.map(4); w.text("origin"); w.text("https://a.com"); w.text("site"); w.text("b.com");
    w.text("username"); w.text("u"); w.text("password"); w.text("p");
  }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", call(rig, host, "ADD_ENTRY", [](CborWriter& w) {
    w.map(2); w.text("kind"); w.text("bogus"); w.text("title"); w.text("x");
  }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", call(rig, host, "ADD_ENTRY", [](CborWriter& w) {
    w.map(2); w.text("kind"); w.text("secret"); w.text("password"); w.text("x");
  }).error().c_str());
  TEST_ASSERT_TRUE(quick_add(rig, host, 1).ok());
  TEST_ASSERT_TRUE(quick_add(rig, host, 2, true).ok());
  TEST_ASSERT_EQUAL(0, rig.button.events.size());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", quick_add(rig, host, 3).error().c_str());
}

void test_import_does_not_relax_other_commands() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  std::string web = add_entry(rig, host, "https://example.com", "example.com", "ali");
  std::string sec = add_secret(rig, host, "S", "u", "secret-pw");
  import_begin(rig, host, 5);
  // tugma bosilmasa hammasi TIMEOUT (tasdiq so'raladi) va hech narsa o'zgarmaydi
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
    w.map(2); w.text("id"); w.text(web.c_str()); w.text("origin"); w.text("https://example.com");
  }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "DELETE_ENTRY", [&](CborWriter& w) {
    w.map(1); w.text("id"); w.text(web.c_str());
  }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "REVEAL_SECRET", [&](CborWriter& w) {
    w.map(1); w.text("id"); w.text(sec.c_str());
  }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) {
    w.map(2); w.text("id"); w.text(web.c_str()); w.text("username"); w.text("evil");
  }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "CHANGE_MASTER", [](CborWriter& w) {
    w.map(2); w.text("oldPassword"); w.text(kMaster); w.text("newPassword"); w.text("brand new master pass");
  }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "REVOKE_HOST", [](CborWriter& w) {
    w.map(1); w.text("slot"); w.uint(0);
  }).error().c_str());
  TEST_ASSERT_EQUAL(2, call(rig, host, "LIST").result()->get("entries")->a.size());
  // sessiya hamon ochiq
  TEST_ASSERT_TRUE(quick_add(rig, host, 1).ok());
  TEST_ASSERT_EQUAL(1, import_end(rig, host).result()->get("added")->u);
}

// ---- Adversarial: wipe / attempts at device level ----
static Reply unlock_with(Rig& rig, Host& host, const char* pw) {
  return call(rig, host, "UNLOCK", [&](CborWriter& w) { params_master(w, pw); });
}
static uint64_t attempts_left(Rig& rig, Host& host) {
  return call(rig, host, "GET_STATUS").result()->get("attemptsLeft")->u;
}

void test_attempt_counter_is_shared_by_unlock_and_change_master() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  for (int i = 0; i < 6; i++) TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", change_master(rig, host, "wrong wrong wrong", kNewMaster).error().c_str());
  TEST_ASSERT_EQUAL(4, attempts_left(rig, host));
  call(rig, host, "LOCK");
  for (int i = 0; i < 3; i++) TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", unlock_with(rig, host, "wrong wrong wrong").error().c_str());
  TEST_ASSERT_EQUAL(1, attempts_left(rig, host));
  TEST_ASSERT_EQUAL_STRING("WIPED", unlock_with(rig, host, "wrong wrong wrong").error().c_str());  // 6 + 3 + 1 = 10
}

void test_nine_bad_then_good_resets_and_attempts_survive_reboot_and_reconnect() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  call(rig, host, "LOCK");
  for (int i = 0; i < 9; i++) unlock_with(rig, host, "wrong wrong wrong");
  TEST_ASSERT_EQUAL(1, attempts_left(rig, host));
  rig.boot();  // power cycle
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_EQUAL(1, attempts_left(rig, again));
  Host third(1);  // plain reconnect without reboot
  TEST_ASSERT_TRUE(connect(rig, third));
  TEST_ASSERT_EQUAL(1, attempts_left(rig, third));
  TEST_ASSERT_TRUE(unlock_with(rig, third, kMaster).ok());  // 10th attempt, correct: no wipe
  TEST_ASSERT_EQUAL(10, attempts_left(rig, third));
  call(rig, third, "LOCK");
  for (int i = 0; i < 9; i++) TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", unlock_with(rig, third, "wrong wrong wrong").error().c_str());
  TEST_ASSERT_EQUAL_STRING("WIPED", unlock_with(rig, third, "wrong wrong wrong").error().c_str());
}

void test_reconnecting_between_tries_does_not_slow_or_reset_the_counter() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  call(rig, host, "LOCK");
  std::string last;
  for (int i = 0; i < 10; i++) {
    Host h(1);  // fresh handshake for every guess
    TEST_ASSERT_TRUE(connect(rig, h));
    last = unlock_with(rig, h, "wrong wrong wrong").error();
    if (i < 9) TEST_ASSERT_EQUAL(9 - i, attempts_left(rig, h));
  }
  TEST_ASSERT_EQUAL_STRING("WIPED", last.c_str());
}

void test_unparseable_passwords_are_rejected_without_burning_or_verifying() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  call(rig, host, "LOCK");
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", call(rig, host, "UNLOCK").error().c_str());  // no masterPassword
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", unlock_with(rig, host, "").error().c_str());
  std::string big(200, 'a');
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", unlock_with(rig, host, big.c_str()).error().c_str());
  TEST_ASSERT_EQUAL(10, attempts_left(rig, host));
  TEST_ASSERT_TRUE(unlock_with(rig, host, kMaster).ok());
}

void test_wipe_leaves_only_a_fresh_device_key_and_closes_the_session() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  add_entry(rig, host, "https://example.com", "example.com", "ali");
  add_secret(rig, host, "Wi-Fi", "home", "secret-pw");
  Bytes old_key = host.device_pub;
  std::vector<uint8_t> old_priv = rig.store.data["dkey"];
  TEST_ASSERT_TRUE(rig.store.data.count("h0") == 1);
  call(rig, host, "LOCK");
  Reply wiped;
  for (int i = 0; i < 10; i++) wiped = unlock_with(rig, host, "wrong wrong wrong");
  TEST_ASSERT_EQUAL_STRING("WIPED", wiped.error().c_str());
  TEST_ASSERT_EQUAL(1, wiped.events.size());  // host is told the session is dead
  TEST_ASSERT_EQUAL_STRING("CLOSED", wiped.events[0].get("ev")->s.c_str());
  // the only thing in flash is the regenerated static key
  TEST_ASSERT_EQUAL(1, rig.store.data.size());
  TEST_ASSERT_TRUE(rig.store.data.count("dkey") == 1);
  TEST_ASSERT_TRUE(rig.store.data["dkey"] != old_priv);
  TEST_ASSERT_FALSE(rig.store.contains("example.com"));
  // the old session is dead: nothing more is answered on it
  TEST_ASSERT_EQUAL(0, rig.exchange(host.request("GET_STATUS", [](CborWriter& w) { w.map(0); })).size());
  // the same host key is a stranger now, vault is FACTORY, old pin (device key) differs
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_TRUE(again.device_pub != old_key);
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", call(rig, again, "LIST").error().c_str());
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", call(rig, again, "ONBOARD", [](CborWriter& w) { params_master(w, kMaster); }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", call(rig, again, "LIST_HOSTS").error().c_str());
  TEST_ASSERT_EQUAL(10, attempts_left(rig, again));
  // survives reboot as factory too
  rig.boot();
  Host after(1);
  TEST_ASSERT_TRUE(connect(rig, after));
  Reply st = call(rig, after, "GET_STATUS");
  TEST_ASSERT_EQUAL_STRING("FACTORY", st.result()->get("state")->s.c_str());
  TEST_ASSERT_FALSE(st.result()->get("hostTrusted")->b);
  // and can be onboarded from scratch: no old entries, old master is dead
  TEST_ASSERT_TRUE(pair(rig, after));
  TEST_ASSERT_TRUE(call(rig, after, "ONBOARD", [](CborWriter& w) { params_master(w, kNewMaster); }).ok());
  TEST_ASSERT_EQUAL(0, call(rig, after, "LIST").result()->get("entries")->a.size());
  call(rig, after, "LOCK");
  TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", unlock_with(rig, after, kMaster).error().c_str());
}

void test_wipe_via_change_master_removes_all_paired_hosts_and_closes_session() {
  Rig rig;
  Host a(1), b(2);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, a));
  TEST_ASSERT_TRUE(connect(rig, b));  // second host pairs while the vault is open
  TEST_ASSERT_TRUE(pair(rig, b));
  TEST_ASSERT_EQUAL(2, call(rig, b, "LIST_HOSTS").result()->get("hosts")->a.size());
  Reply wiped;
  for (int i = 0; i < 10; i++) wiped = change_master(rig, b, "wrong wrong wrong", kNewMaster);
  TEST_ASSERT_EQUAL_STRING("WIPED", wiped.error().c_str());
  TEST_ASSERT_EQUAL(1, wiped.events.size());
  TEST_ASSERT_EQUAL_STRING("CLOSED", wiped.events[0].get("ev")->s.c_str());
  TEST_ASSERT_EQUAL(1, rig.store.data.size());  // dkey only
  Host a2(1), b2(2);
  TEST_ASSERT_TRUE(connect(rig, a2));
  TEST_ASSERT_FALSE(call(rig, a2, "GET_STATUS").result()->get("hostTrusted")->b);
  TEST_ASSERT_TRUE(connect(rig, b2));
  TEST_ASSERT_FALSE(call(rig, b2, "GET_STATUS").result()->get("hostTrusted")->b);
}

void test_wipe_during_import_session_kills_the_session() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  import_begin(rig, host, 5);
  TEST_ASSERT_TRUE(quick_add(rig, host, 1).ok());
  std::string last;
  for (int i = 0; i < 10; i++) last = change_master(rig, host, "wrong wrong wrong", kNewMaster).error();
  TEST_ASSERT_EQUAL_STRING("WIPED", last.c_str());
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_TRUE(pair(rig, again));
  TEST_ASSERT_TRUE(call(rig, again, "ONBOARD", [](CborWriter& w) { params_master(w, kMaster); }).ok());
  // the old import window must not carry over: a button-less add is refused (waits for a press -> TIMEOUT)
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", quick_add(rig, again, 2).error().c_str());
  TEST_ASSERT_EQUAL(0, import_end(rig, again).result()->get("added")->u);
  TEST_ASSERT_EQUAL(0, call(rig, again, "LIST").result()->get("entries")->a.size());
}

// ---- Adversarial: origin checks on the device ----
struct DevOrigin { const char* origin; bool ok; };
static const DevOrigin kDevGetOrigins[] = {
    {"https://example.com", true},
    {"https://www.example.com", true},
    {"https://a.b.example.com:8443/x?y#z", true},
    {"HTTP://EXAMPLE.COM", true},
    {"https://notexample.com", false},
    {"https://example.com.evil.com", false},
    {"https://evil.com/example.com", false},
    {"https://evil.com?example.com", false},
    {"https://evil.com#example.com", false},
    {"https://example.com@evil.com", false},
    {"https://evil.com@example.com", false},
    {"https://example.com:443@evil.com", false},
    {"https://example.com:x@evil.com", false},
    {"https://example.com\\@evil.com", false},
    {"https://example.com.", false},
    {"https://.example.com", false},
    {"https://xn--xample-9ua.com", false},
    {"https://ex\xc3\xa4mple.com", false},
    {"ftp://example.com", false},
    {"example.com", false},
    {"https://", false},
    {"", false},
};

void test_get_credential_origin_table_on_the_device() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_entry(rig, host, "https://example.com", "example.com", "ali");
  TEST_ASSERT_TRUE(!id.empty());
  for (const DevOrigin& c : kDevGetOrigins) {
    rig.button.events.clear();
    rig.press_after(700, Press::Short);
    Reply r = call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
      w.map(2); w.text("id"); w.text(id.c_str()); w.text("origin"); w.text(c.origin);
    });
    char msg[200];
    snprintf(msg, sizeof msg, "GET_CREDENTIAL origin \"%s\"", c.origin);
    if (c.ok) {
      TEST_ASSERT_TRUE_MESSAGE(r.ok(), msg);
    } else {
      TEST_ASSERT_EQUAL_STRING_MESSAGE("ORIGIN_MISMATCH", r.error().c_str(), msg);
      TEST_ASSERT_EQUAL_MESSAGE(0, r.events.size(), msg);  // never even reaches the button
      TEST_ASSERT_FALSE_MESSAGE(r.response.get("r"), msg);  // no password in the response
    }
  }
  rig.button.events.clear();
  // origin missing entirely
  rig.press_after(700, Press::Short);
  Reply none = call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) { w.map(1); w.text("id"); w.text(id.c_str()); });
  TEST_ASSERT_EQUAL_STRING("ORIGIN_MISMATCH", none.error().c_str());
  // subdomain-scoped entry: parent / sibling hosts must not match
  rig.button.events.clear();
  std::string sub = add_entry(rig, host, "https://login.example.com", "login.example.com", "bob");
  TEST_ASSERT_TRUE(!sub.empty());
  for (const char* o : {"https://example.com", "https://www.example.com", "https://other.example.com"}) {
    rig.press_after(700, Press::Short);
    Reply r = call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
      w.map(2); w.text("id"); w.text(sub.c_str()); w.text("origin"); w.text(o);
    });
    rig.button.events.clear();
    TEST_ASSERT_EQUAL_STRING("ORIGIN_MISMATCH", r.error().c_str());
  }
}

struct DevAdd { const char* origin; const char* site; bool ok; };
static const DevAdd kDevAdds[] = {
    {"https://example.com", "example.com", true},
    {"https://login.example.com", "example.com", true},
    {"https://login.example.com", "login.example.com", true},
    {"https://example.com:8443", "example.com", true},
    {"https://1.2.3.4", "1.2.3.4", true},
    {"http://localhost:3000", "localhost", false},           // no dotless sites
    {"https://example.com", "com", false},
    {"https://example.com", "", false},
    {"https://example.com", ".com", false},
    {"https://example.com", "example.com.", false},
    {"https://example.com", "Example.com", false},
    {"https://example.com", "evil.com", false},
    {"https://example.com", "https://example.com", false},
    {"https://example.com", "example.com:443", false},
    {"https://example.com", "xample.com", false},
    {"https://example.com", "x.example.com", false},
    {"https://example.com@evil.com", "evil.com", false},
    {"https://example.com@evil.com", "example.com", false},
    {"https://example.com:x@evil.com", "example.com", false},
    {"https://evil.com", "example.com", false},
    {"https://example.com.", "example.com", false},
    {"https://example.com.", "example.com.", false},
    {"https://1.2.3.4", "3.4", false},
    {"https://1.2.3.4", "2.3.4", false},
    {"https://\xd0\xb0" "pple.com", "pple.com", false},
    {"https://\xd0\xb0" "pple.com", "apple.com", false},
    {"https://xn--pple-43d.com", "apple.com", false},
    {"ftp://example.com", "example.com", false},
    {"", "example.com", false},
};

void test_add_entry_origin_table_on_the_device() {
  for (const DevAdd& c : kDevAdds) {
    Rig rig;
    Host host(1);
    TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
    rig.press_after(700, Press::Short);
    Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
      w.map(4); w.text("origin"); w.text(c.origin); w.text("site"); w.text(c.site);
      w.text("username"); w.text("u"); w.text("generateLength"); w.uint(20);
    });
    char msg[300];
    snprintf(msg, sizeof msg, "ADD_ENTRY origin \"%s\" site \"%s\"", c.origin, c.site);
    if (c.ok) {
      TEST_ASSERT_TRUE_MESSAGE(r.ok(), msg);
    } else {
      TEST_ASSERT_EQUAL_STRING_MESSAGE("ORIGIN_MISMATCH", r.error().c_str(), msg);
      TEST_ASSERT_EQUAL_MESSAGE(0, r.events.size(), msg);  // refused before any confirmation prompt
      TEST_ASSERT_EQUAL_MESSAGE(0, call(rig, host, "LIST").result()->get("entries")->a.size(), msg);
    }
  }
}

void test_secret_entries_ignore_origin_and_never_autofill() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  // hostile origin/site on a secret ADD are ignored; stored site stays empty
  rig.press_after(700, Press::Short);
  Reply r = call(rig, host, "ADD_ENTRY", [](CborWriter& w) {
    w.map(5); w.text("kind"); w.text("secret"); w.text("title"); w.text("Server");
    w.text("origin"); w.text("https://example.com@evil.com"); w.text("site"); w.text("evil.com");
    w.text("password"); w.text("pw");
  });
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL_STRING("", r.result()->get("entry")->get("site")->s.c_str());
  std::string id = r.result()->get("entry")->get("id")->s;
  for (const char* o : {"https://evil.com", "https://server", "https://server.com", "https://example.com", ""}) {
    rig.press_after(700, Press::Short);
    Reply g = call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
      w.map(2); w.text("id"); w.text(id.c_str()); w.text("origin"); w.text(o);
    });
    rig.button.events.clear();
    TEST_ASSERT_EQUAL_STRING("ORIGIN_MISMATCH", g.error().c_str());
    TEST_ASSERT_EQUAL(0, g.events.size());
  }
}

void test_import_session_still_enforces_origin_per_entry() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  import_begin(rig, host, 5);
  for (const DevAdd& c : kDevAdds) {
    if (c.ok) continue;
    Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
      w.map(4); w.text("origin"); w.text(c.origin); w.text("site"); w.text(c.site);
      w.text("username"); w.text("u"); w.text("password"); w.text("pw");
    });
    TEST_ASSERT_EQUAL_STRING("ORIGIN_MISMATCH", r.error().c_str());
  }
  TEST_ASSERT_EQUAL(0, import_end(rig, host).result()->get("added")->u);  // none consumed/added
  TEST_ASSERT_EQUAL(0, call(rig, host, "LIST").result()->get("entries")->a.size());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_handshake_succeeds_and_sas_matches_device_log);
  RUN_TEST(test_display_shows_pair_code_then_notice_then_idle);
  RUN_TEST(test_display_shows_reject_and_timeout);
  RUN_TEST(test_frames_before_handshake_are_ignored);
  RUN_TEST(test_wrong_protocol_version_closes_the_session);
  RUN_TEST(test_unknown_host_gets_status_but_everything_else_is_not_trusted);
  RUN_TEST(test_pair_host_accepts_on_short_press_and_emits_confirm_events);
  RUN_TEST(test_pair_host_times_out_and_rejects_on_long_press);
  RUN_TEST(test_press_during_guard_window_is_ignored);
  RUN_TEST(test_fifth_host_evicts_the_oldest_after_button_confirmation);
  RUN_TEST(test_vault_is_loaded_in_begin_not_in_the_constructor);
  RUN_TEST(test_full_flow_add_lock_unlock_fill);
  RUN_TEST(test_origin_checks_happen_on_the_device);
  RUN_TEST(test_state_survives_reboot_including_host_pin_and_device_key);
  RUN_TEST(test_ten_bad_passwords_wipe_pins_vault_and_device_key);
  RUN_TEST(test_tampered_frame_closes_session_but_new_handshake_works);
  RUN_TEST(test_oversized_and_malformed_params_are_rejected_not_crashed);
  RUN_TEST(test_change_master_reencrypts_entries_and_old_password_dies);
  RUN_TEST(test_change_master_wrong_old_password_counts_toward_wipe);
  RUN_TEST(test_change_master_validation_reject_and_timeout_leave_state);
  RUN_TEST(test_update_entry_changes_fields_keeps_site);
  RUN_TEST(test_update_entry_errors_and_reject_leave_entry_unchanged);
  RUN_TEST(test_list_hosts_shows_fingerprints_and_current);
  RUN_TEST(test_revoke_host_other_current_and_errors);
  RUN_TEST(test_secret_add_list_and_confirm_info);
  RUN_TEST(test_secret_add_validation_reject_timeout);
  RUN_TEST(test_get_credential_on_secret_is_always_origin_mismatch);
  RUN_TEST(test_reveal_secret_flow);
  RUN_TEST(test_reveal_secret_wrong_kind_locked_untrusted);
  RUN_TEST(test_update_and_delete_secret);
  RUN_TEST(test_change_master_keeps_kind_and_capacity_counts_both);
  RUN_TEST(test_import_begin_confirm_info_and_adds_without_events);
  RUN_TEST(test_import_count_exhaustion_ends_session_with_notice);
  RUN_TEST(test_import_expires_after_120s);
  RUN_TEST(test_import_end_returns_added_and_is_idempotent);
  RUN_TEST(test_import_end_needs_trusted_host);
  RUN_TEST(test_import_ended_by_lock_and_connection_reset);
  RUN_TEST(test_import_reject_timeout_open_no_session);
  RUN_TEST(test_import_count_validation_and_capacity);
  RUN_TEST(test_import_second_begin_and_locked_vault);
  RUN_TEST(test_import_failed_add_does_not_consume_or_end);
  RUN_TEST(test_import_does_not_relax_other_commands);
  RUN_TEST(test_attempt_counter_is_shared_by_unlock_and_change_master);
  RUN_TEST(test_nine_bad_then_good_resets_and_attempts_survive_reboot_and_reconnect);
  RUN_TEST(test_reconnecting_between_tries_does_not_slow_or_reset_the_counter);
  RUN_TEST(test_unparseable_passwords_are_rejected_without_burning_or_verifying);
  RUN_TEST(test_wipe_leaves_only_a_fresh_device_key_and_closes_the_session);
  RUN_TEST(test_wipe_via_change_master_removes_all_paired_hosts_and_closes_session);
  RUN_TEST(test_wipe_during_import_session_kills_the_session);
  RUN_TEST(test_get_credential_origin_table_on_the_device);
  RUN_TEST(test_add_entry_origin_table_on_the_device);
  RUN_TEST(test_secret_entries_ignore_origin_and_never_autofill);
  RUN_TEST(test_import_session_still_enforces_origin_per_entry);
  return UNITY_END();
}
