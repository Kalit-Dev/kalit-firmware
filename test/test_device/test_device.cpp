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
  return UNITY_END();
}
