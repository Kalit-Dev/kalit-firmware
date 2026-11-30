#include <unity.h>
#include <functional>
#include <algorithm>
#include "../support/test_host.h"

using namespace testhost;

static const char* kMaster = "correct horse battery";

static void params_master(CborWriter& w, const char* pw) {
  w.map(1);
  w.text("masterPassword"); w.text(pw);
}

/// PAIR_HOST -> PAIR_VERIFY{match:true} -> qisqa bosish.
static bool pair(Rig& rig, Host& host) { return pair_host(rig, host).ok(); }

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

/// LIST ni oxirigacha sahifalab o'qiydi (v0.7). pages != null bo'lsa sahifalar sonini yozadi.
static std::vector<V> list_all(Rig& rig, Host& host, int* pages = nullptr) {
  std::vector<V> all;
  uint64_t cursor = 0;
  bool first = true;
  for (int guard = 0; guard < 64; guard++) {
    Reply r = call(rig, host, "LIST", [&](CborWriter& w) {
      if (first) { w.map(0); return; }
      w.map(1); w.text("cursor"); w.uint(cursor);
    });
    first = false;
    if (pages) *pages = guard + 1;
    if (!r.ok()) break;
    for (const V& e : r.result()->get("entries")->a) all.push_back(e);
    const V* next = r.result()->get("next");
    if (!next) break;
    cursor = next->u;
  }
  return all;
}

void test_handshake_succeeds_and_sas_matches_device_log() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  TEST_ASSERT_TRUE(host.open);
  TEST_ASSERT_EQUAL(2, host.sas.size());  // SAS: 2 xona
  pair_host(rig, host);
  TEST_ASSERT_EQUAL(1, rig.log.lines.size());
  TEST_ASSERT_EQUAL_STRING(("PAIR CODE " + host.sas).c_str(), rig.log.lines[0].c_str());
}

void test_display_shows_pair_code_then_notice_then_idle() {
  Rig rig;
  Host host(1);
  connect(rig, host);
  pair_host(rig, host);
  auto& ev = rig.display.events;
  TEST_ASSERT_EQUAL(5, ev.size());
  TEST_ASSERT_EQUAL_STRING("idle", ev[0].c_str());  // begin()
  TEST_ASSERT_EQUAL_STRING(("ask:pairverify|||" + host.sas).c_str(), ev[1].c_str());  // kod kompyuterda tanlanadi
  TEST_ASSERT_EQUAL_STRING(("ask:pair|||" + host.sas).c_str(), ev[2].c_str());        // tugma bosqichi
  TEST_ASSERT_EQUAL_STRING("notice:Qabul qilindi", ev[3].c_str());
  TEST_ASSERT_EQUAL_STRING("notice:Ulandi", ev[4].c_str());
  rig.clock.t += 2000;
  rig.dev->loop();  // xabar muddati tugagach idle'ga qaytadi
  TEST_ASSERT_EQUAL_STRING("idle", ev.back().c_str());
}

void test_display_shows_reject_and_timeout() {
  Rig rig;
  Host host(1);
  connect(rig, host);
  pair_host(rig, host, false);
  TEST_ASSERT_EQUAL_STRING("notice:Rad etildi", rig.display.events.back().c_str());
  send(rig, host, "PAIR_HOST");
  rig.clock.t += 31000;
  rig.dev->loop();
  TEST_ASSERT_EQUAL_STRING("notice:Vaqt tugadi", rig.display.events.back().c_str());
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
  TEST_ASSERT_EQUAL_STRING("1.4.0", st.result()->get("firmware")->s.c_str());  // v0.12: tugmasiz fill
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", call(rig, host, "LIST").error().c_str());
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", call(rig, host, "ONBOARD", [](CborWriter& w) { params_master(w, kMaster); }).error().c_str());
}

void test_pair_host_match_true_emits_verify_then_button_confirm() {
  Rig rig;
  Host host(1);
  connect(rig, host);
  Reply r = pair_host(rig, host);
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL(3, r.events.size());  // verify CONFIRM_PENDING + tugma CONFIRM_PENDING + CONFIRM_DONE
  TEST_ASSERT_EQUAL_STRING("CONFIRM_PENDING", r.events[0].get("ev")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("verify", r.events[0].get("d")->get("phase")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("CONFIRM_PENDING", r.events[1].get("ev")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("pair", r.events[1].get("d")->get("action")->s.c_str());
  TEST_ASSERT_NULL(r.events[1].get("d")->get("phase"));
  TEST_ASSERT_EQUAL_STRING("CONFIRM_DONE", r.events[2].get("ev")->s.c_str());
  TEST_ASSERT_TRUE(call(rig, host, "GET_STATUS").result()->get("hostTrusted")->b);
}

void test_fifth_host_evicts_the_oldest() {
  Rig rig;
  for (uint8_t i = 1; i <= 4; i++) {
    Host h(i);
    TEST_ASSERT_TRUE(connect(rig, h));
    TEST_ASSERT_TRUE(pair(rig, h));
  }
  // rad etilsa (match=false) hech narsa o'zgarmaydi
  Host sixth(6);
  connect(rig, sixth);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", pair_host(rig, sixth, false).error().c_str());
  // tugma bosqichida rad etilsa (uzun bosish) yoki bosilmasa ham eng eskisi chiqarilmaydi
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", pair_host(rig, sixth, true, nullptr, Press::Long).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", pair_host(rig, sixth, true, nullptr, Press::None).error().c_str());
  TEST_ASSERT_FALSE(call(rig, sixth, "GET_STATUS").result()->get("hostTrusted")->b);
  Host first0(1);
  TEST_ASSERT_TRUE(connect(rig, first0));
  TEST_ASSERT_TRUE(call(rig, first0, "GET_STATUS").result()->get("hostTrusted")->b);
  Host fifth(5);
  TEST_ASSERT_TRUE(connect(rig, fifth));
  TEST_ASSERT_TRUE(pair(rig, fifth));  // to'g'ri kod + qisqa bosish: eng eskisi chiqariladi
  TEST_ASSERT_TRUE(call(rig, fifth, "GET_STATUS").result()->get("hostTrusted")->b);
  Host first(1);
  TEST_ASSERT_TRUE(connect(rig, first));
  TEST_ASSERT_FALSE(call(rig, first, "GET_STATUS").result()->get("hostTrusted")->b);  // eng eskisi chiqarildi
  for (uint8_t i = 2; i <= 4; i++) {
    Host h(i);
    TEST_ASSERT_TRUE(connect(rig, h));
    TEST_ASSERT_TRUE(call(rig, h, "GET_STATUS").result()->get("hostTrusted")->b);
  }
  rig.boot();  // eviction flash'ga yozilgan
  Host fifth2(5), first2(1);
  TEST_ASSERT_TRUE(connect(rig, fifth2));
  TEST_ASSERT_TRUE(call(rig, fifth2, "GET_STATUS").result()->get("hostTrusted")->b);
  TEST_ASSERT_TRUE(connect(rig, first2));
  TEST_ASSERT_FALSE(call(rig, first2, "GET_STATUS").result()->get("hostTrusted")->b);
}

// ---- PAIR_VERIFY (kod kompyuterda tanlanadi; to'g'ri tanlovdan keyin tugma bosqichi) ----

static bool host_trusted(Rig& rig, Host& host) {
  Reply st = call(rig, host, "GET_STATUS");
  return st.ok() && st.result()->get("hostTrusted")->b;
}

static Reply pair_verify(Rig& rig, Host& host, bool match, std::vector<V>* frames = nullptr) {
  uint32_t vid = 0;
  auto f = send(rig, host, "PAIR_VERIFY", [&](CborWriter& w) { params_match(w, match); }, &vid);
  if (frames) *frames = f;
  return reply_for(f, vid);
}

void test_pair_host_defers_reply_and_emits_verify_event() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  uint32_t pid = 0;
  auto f = send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  TEST_ASSERT_EQUAL(-1, index_of_response(f, pid));  // javob yo'q: PAIR_VERIFY kutiladi
  TEST_ASSERT_EQUAL(1, f.size());
  TEST_ASSERT_EQUAL_STRING("CONFIRM_PENDING", f[0].get("ev")->s.c_str());
  const V* d = f[0].get("d");
  TEST_ASSERT_EQUAL(4, d->m.size());
  TEST_ASSERT_EQUAL_STRING("pair", d->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING(host.sas.c_str(), d->get("code")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("verify", d->get("phase")->s.c_str());
  TEST_ASSERT_EQUAL_UINT64(30000, d->get("timeoutMs")->u);
  TEST_ASSERT_EQUAL_STRING(("ask:pairverify|||" + host.sas).c_str(), rig.display.events.back().c_str());
  TEST_ASSERT_EQUAL(1, rig.log.lines.size());  // log PAIR_HOST paytida
  TEST_ASSERT_EQUAL_STRING(("PAIR CODE " + host.sas).c_str(), rig.log.lines[0].c_str());
  // vaqt o'tsa ham (muddat ichida) javob yo'q
  rig.clock.t += 5000;
  TEST_ASSERT_EQUAL(0, pump(rig, host).size());
  TEST_ASSERT_FALSE(host_trusted(rig, host));
}

void test_pair_verify_true_waits_for_button_and_replies_in_order() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  uint32_t pid = 0;
  send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  const uint32_t t0 = rig.clock.t;
  std::vector<V> f;
  rig.press_after(600, Press::Short);
  Reply v = pair_verify(rig, host, true, &f);
  TEST_ASSERT_TRUE(v.ok());
  TEST_ASSERT_EQUAL(0, v.result()->m.size());
  TEST_ASSERT_TRUE(rig.clock.t - t0 >= 600);  // tugma kutildi
  // aniq ketma-ketlik: PAIR_VERIFY {}, CONFIRM_PENDING, CONFIRM_DONE, PAIR_HOST {}
  TEST_ASSERT_EQUAL(4, f.size());
  TEST_ASSERT_EQUAL(0, index_of_response(f, v.response.get("i")->u));
  TEST_ASSERT_EQUAL_STRING("CONFIRM_PENDING", f[1].get("ev")->s.c_str());
  TEST_ASSERT_EQUAL(3, f[1].get("d")->m.size());  // action, code, timeoutMs; phase yo'q
  TEST_ASSERT_EQUAL_STRING("pair", f[1].get("d")->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING(host.sas.c_str(), f[1].get("d")->get("code")->s.c_str());
  TEST_ASSERT_EQUAL_UINT64(10000, f[1].get("d")->get("timeoutMs")->u);
  TEST_ASSERT_EQUAL_STRING("CONFIRM_DONE", f[2].get("ev")->s.c_str());
  TEST_ASSERT_EQUAL(3, index_of_response(f, pid));
  Reply h = reply_for(f, pid);
  TEST_ASSERT_TRUE(h.ok());
  TEST_ASSERT_EQUAL(0, h.result()->m.size());
  TEST_ASSERT_EQUAL_STRING("notice:Ulandi", rig.display.events.back().c_str());
  TEST_ASSERT_TRUE(host_trusted(rig, host));
  Host again(1);  // pin saqlangan
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_TRUE(host_trusted(rig, again));
  rig.boot();  // flash'da ham
  Host after(1);
  TEST_ASSERT_TRUE(connect(rig, after));
  TEST_ASSERT_TRUE(host_trusted(rig, after));
}

/// Tugma bosqichi muvaffaqiyatsiz: xato javobi, RAM'da ham, flash'da ham pin yo'q, kutish yopilgan.
static void assert_button_stage_does_not_pin(Press press, const char* error, const char* notice) {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  Reply v;
  Reply h = pair_host(rig, host, true, &v, press);
  TEST_ASSERT_TRUE(v.ok());  // PAIR_VERIFY o'zi qabul qilingan
  TEST_ASSERT_EQUAL_STRING(error, h.error().c_str());
  TEST_ASSERT_EQUAL(3, h.events.size());
  TEST_ASSERT_EQUAL_STRING("CONFIRM_DONE", h.events[2].get("ev")->s.c_str());
  TEST_ASSERT_EQUAL_STRING(notice, rig.display.events.back().c_str());
  TEST_ASSERT_FALSE(host_trusted(rig, host));
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", call(rig, host, "LIST").error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", pair_verify(rig, host, true).error().c_str());  // qayta urinib bo'lmaydi
  TEST_ASSERT_EQUAL(0, rig.store.data.count("h0"));
  rig.boot();
  Host after(1);
  TEST_ASSERT_TRUE(connect(rig, after));
  TEST_ASSERT_FALSE(host_trusted(rig, after));
}

void test_pair_button_long_press_rejects_and_does_not_pin() {
  assert_button_stage_does_not_pin(Press::Long, "USER_REJECTED", "notice:Rad etildi");
}

void test_pair_button_timeout_does_not_pin() {
  assert_button_stage_does_not_pin(Press::None, "TIMEOUT", "notice:Vaqt tugadi");
}

void test_pair_press_inside_guard_is_ignored() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  rig.press_after(100, Press::Short);  // 500 ms guard ichida
  const uint32_t t0 = rig.clock.t;
  Reply h = pair_host(rig, host, true, nullptr, Press::None);
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", h.error().c_str());
  TEST_ASSERT_TRUE(rig.clock.t - t0 >= 10000);
  TEST_ASSERT_EQUAL(0, rig.button.events.size());  // bosish o'qilgan va tashlangan
  TEST_ASSERT_FALSE(host_trusted(rig, host));
}

void test_pair_verify_false_rejects_and_does_not_pin() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  uint32_t pid = 0;
  send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  rig.press_after(700, Press::Short);  // bosish bo'lsa ham hech narsa pin qilinmaydi
  std::vector<V> f;
  Reply v = pair_verify(rig, host, false, &f);
  TEST_ASSERT_TRUE(v.ok());
  Reply h = reply_for(f, pid);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", h.error().c_str());
  TEST_ASSERT_TRUE(index_of_response(f, v.response.get("i")->u) < index_of_response(f, pid));
  TEST_ASSERT_EQUAL(1, h.events.size());
  TEST_ASSERT_EQUAL_STRING("CONFIRM_DONE", h.events[0].get("ev")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("notice:Rad etildi", rig.display.events.back().c_str());
  rig.clock.t += 1000;
  rig.dev->loop();
  rig.button.events.clear();
  TEST_ASSERT_FALSE(host_trusted(rig, host));
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", call(rig, host, "LIST").error().c_str());
}

void test_button_presses_during_verify_do_not_pin_or_matter() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  uint32_t pid = 0;
  send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  rig.press_after(700, Press::Short);
  rig.press_after(900, Press::Long);
  for (int i = 0; i < 100; i++) {
    rig.clock.t += 10;
    TEST_ASSERT_EQUAL(0, pump(rig, host).size());  // bosish qabul ham, rad ham qilmaydi
  }
  TEST_ASSERT_EQUAL(2, rig.button.events.size());  // verify paytida tugma o'qilmaydi
  TEST_ASSERT_FALSE(host_trusted(rig, host));
  // bosishlar natijaga ta'sir qilmaydi: match=false baribir rad
  TEST_ASSERT_TRUE(pair_verify(rig, host, false).ok());
  TEST_ASSERT_FALSE(host_trusted(rig, host));
  // verify paytida to'plangan bosishlar tugma bosqichida ham hisobga o'tmaydi (guard): pin yo'q
  uint32_t pid2 = 0;
  send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid2);
  rig.press_after(0, Press::Short);
  std::vector<V> f;
  TEST_ASSERT_TRUE(pair_verify(rig, host, true, &f).ok());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", reply_for(f, pid2).error().c_str());
  TEST_ASSERT_EQUAL(0, rig.button.events.size());
  TEST_ASSERT_FALSE(host_trusted(rig, host));
}

void test_verify_timeout_after_30s() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  uint32_t pid = 0;
  send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  rig.press_after(500, Press::Short);  // tugma taymerni ham, natijani ham o'zgartirmaydi
  rig.clock.t += 29999;
  TEST_ASSERT_EQUAL(0, pump(rig, host).size());
  rig.clock.t += 2000;
  auto f = pump(rig, host);
  Reply h = reply_for(f, pid);
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", h.error().c_str());
  TEST_ASSERT_EQUAL(1, h.events.size());
  TEST_ASSERT_EQUAL_STRING("CONFIRM_DONE", h.events[0].get("ev")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("notice:Vaqt tugadi", rig.display.events.back().c_str());
  // kech PAIR_VERIFY: INVALID_STATE, hech narsa pin qilinmaydi
  std::vector<V> lf;
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", pair_verify(rig, host, true, &lf).error().c_str());
  TEST_ASSERT_EQUAL(1, lf.size());  // faqat javob: PAIR_HOST ikkinchi marta javob olmaydi
  rig.button.events.clear();
  TEST_ASSERT_FALSE(host_trusted(rig, host));
}

void test_late_pair_verify_in_same_loop_as_expiry_is_invalid_state() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  uint32_t pid = 0;
  send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  rig.clock.t += 30000;  // muddat tugadi, loop() hali ishlamadi
  std::vector<V> f;
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", pair_verify(rig, host, true, &f).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", reply_for(f, pid).error().c_str());
  TEST_ASSERT_FALSE(host_trusted(rig, host));
}

void test_pair_verify_without_pending_is_invalid_state() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", pair_verify(rig, host, true).error().c_str());
  TEST_ASSERT_FALSE(host_trusted(rig, host));
  // ishonchli host uchun ham (kutilayotgan PAIR_HOST yo'q)
  TEST_ASSERT_TRUE(pair(rig, host));
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", pair_verify(rig, host, true).error().c_str());
  // match kaliti yo'q: INVALID_STATE
  Host other(2);
  TEST_ASSERT_TRUE(connect(rig, other));
  uint32_t pid = 0;
  send(rig, other, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  auto no_key = send(rig, other, "PAIR_VERIFY");  // send() next_id'ni oshiradi: avval yuboriladi
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", reply_for(no_key, other.next_id - 1).error().c_str());
  // hali ham kutilmoqda: to'g'ri PAIR_VERIFY ishlaydi
  TEST_ASSERT_TRUE(pair_verify(rig, other, false).ok());
  TEST_ASSERT_FALSE(host_trusted(rig, other));
}

void test_second_pair_verify_is_invalid_state() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  uint32_t pid = 0;
  send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  TEST_ASSERT_TRUE(pair_verify(rig, host, false).ok());
  std::vector<V> f;
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", pair_verify(rig, host, true, &f).error().c_str());
  TEST_ASSERT_EQUAL(1, f.size());  // PAIR_HOST natijasi o'zgarmaydi (qayta javob yo'q)
  TEST_ASSERT_FALSE(host_trusted(rig, host));
  // match=true dan keyin ham ikkinchisi INVALID_STATE
  Host other(2);
  TEST_ASSERT_TRUE(connect(rig, other));
  TEST_ASSERT_TRUE(pair(rig, other));
  std::vector<V> f2;
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", pair_verify(rig, other, true, &f2).error().c_str());
  TEST_ASSERT_EQUAL(1, f2.size());
}

void test_other_commands_busy_during_verify() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  uint32_t pid = 0;
  send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  TEST_ASSERT_EQUAL_STRING("BUSY", call(rig, host, "LIST").error().c_str());
  TEST_ASSERT_EQUAL_STRING("BUSY", call(rig, host, "ONBOARD", [](CborWriter& w) { params_master(w, kMaster); }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("BUSY", call(rig, host, "PAIR_HOST").error().c_str());
  TEST_ASSERT_EQUAL_STRING("BUSY", call(rig, host, "IMPORT_END").error().c_str());
  TEST_ASSERT_EQUAL_STRING("BUSY", call(rig, host, "LIST_HOSTS").error().c_str());
  Reply st = call(rig, host, "GET_STATUS");
  TEST_ASSERT_TRUE(st.ok());
  TEST_ASSERT_FALSE(st.result()->get("hostTrusted")->b);
  // kutish buzilmadi: hali ham yakunlanadi
  rig.press_after(600, Press::Short);
  std::vector<V> f;
  TEST_ASSERT_TRUE(pair_verify(rig, host, true, &f).ok());
  TEST_ASSERT_TRUE(reply_for(f, pid).ok());
  TEST_ASSERT_TRUE(host_trusted(rig, host));
  TEST_ASSERT_TRUE(call(rig, host, "LIST_HOSTS").ok());  // endi BUSY emas
}

void test_trusted_host_pair_host_replies_immediately() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  TEST_ASSERT_TRUE(pair(rig, host));
  uint32_t pid = 0;
  auto f = send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  TEST_ASSERT_EQUAL(1, f.size());  // hodisasiz, darhol bo'sh javob
  TEST_ASSERT_TRUE(reply_for(f, pid).ok());
  TEST_ASSERT_TRUE(call(rig, host, "LIST_HOSTS").ok());  // verify holatiga o'tmadi (BUSY emas)
}

void test_reset_conn_clears_pair_pending() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  uint32_t pid = 0;
  send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  // qayta handshake (xuddi shu host): kutish javobsiz bekor qilinadi
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_EQUAL_STRING("idle", rig.display.events.back().c_str());
  std::vector<V> f;
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", pair_verify(rig, again, true, &f).error().c_str());
  TEST_ASSERT_EQUAL(1, f.size());
  TEST_ASSERT_FALSE(host_trusted(rig, again));  // qayta ulangach match=true pin qilmaydi
  // muddat o'tganda ham yangi kanalga eski PAIR_HOST javobi chiqmaydi
  rig.clock.t += 31000;
  TEST_ASSERT_EQUAL(0, pump(rig, again).size());
}

void test_pending_pair_never_pins_a_different_host() {
  Rig rig;
  Host a(1);
  TEST_ASSERT_TRUE(connect(rig, a));
  send(rig, a, "PAIR_HOST");
  // boshqa host ulanadi (host_key_ o'zgaradi) va PAIR_VERIFY true yuboradi
  Host b(2);
  TEST_ASSERT_TRUE(connect(rig, b));
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", pair_verify(rig, b, true).error().c_str());
  TEST_ASSERT_FALSE(host_trusted(rig, b));
  Host a2(1);
  TEST_ASSERT_TRUE(connect(rig, a2));
  TEST_ASSERT_FALSE(host_trusted(rig, a2));
  // AEAD xatosi ham kutishni bekor qiladi
  send(rig, a2, "PAIR_HOST");
  rig.exchange(Bytes(40, 0x5a));  // buzilgan kadr -> CLOSED + reset_conn
  Host a3(1);
  TEST_ASSERT_TRUE(connect(rig, a3));
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", pair_verify(rig, a3, true).error().c_str());
  TEST_ASSERT_FALSE(host_trusted(rig, a3));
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
  // sig'im: kMaxEntries-2 ta yana (jami kMaxEntries), keyingisi rad
  for (int i = 0; i < (int)kMaxEntries - 2; i++) {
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
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", import_begin(rig, host, kMaxEntries + 1).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", import_begin(rig, host, 1000000).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", call(rig, host, "IMPORT_BEGIN").error().c_str());
  // 2 ta band -> kMaxEntries-1 sig'maydi, kMaxEntries-2 sig'adi
  add_secret(rig, host, "A", "u", "p");
  add_entry(rig, host, "https://example.com", "example.com", "ali");
  Reply b = import_begin(rig, host, kMaxEntries - 1);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", b.error().c_str());
  TEST_ASSERT_EQUAL(0, b.events.size());  // tasdiq so'ralmadi
  TEST_ASSERT_TRUE(import_begin(rig, host, kMaxEntries - 2).ok());
  for (int i = 0; i < (int)kMaxEntries - 2; i++) TEST_ASSERT_TRUE(quick_add(rig, host, i).ok());
  TEST_ASSERT_EQUAL(kMaxEntries, list_all(rig, host).size());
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

// ---- v0.5.0: shifrlangan zaxira (EXPORT / RESTORE, protokol v0.6) ----
static const char* kPass = "backup passphrase 1";

static void put_bytes(CborWriter& w, const std::string& s) { w.bytes((const uint8_t*)s.data(), s.size()); }

static Reply export_begin(Rig& rig, Host& host, const char* pass = kPass, Press press = Press::Short) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "EXPORT_BEGIN", [&](CborWriter& w) { w.map(1); w.text("passphrase"); w.text(pass); });
  rig.button.events.clear();
  return r;
}
static Reply export_get(Rig& rig, Host& host, uint64_t i) {
  return call(rig, host, "EXPORT_GET", [&](CborWriter& w) { w.map(1); w.text("index"); w.uint(i); });
}
static Reply export_end(Rig& rig, Host& host) { return call(rig, host, "EXPORT_END"); }

static Reply restore_begin(Rig& rig, Host& host, const std::string& salt, uint64_t iter, uint64_t count,
                           const char* pass = kPass, Press press = Press::Short) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "RESTORE_BEGIN", [&](CborWriter& w) {
    w.map(4);
    w.text("passphrase"); w.text(pass);
    w.text("salt"); put_bytes(w, salt);
    w.text("iter"); w.uint(iter);
    w.text("count"); w.uint(count);
  });
  rig.button.events.clear();
  return r;
}
static Reply restore_entry(Rig& rig, Host& host, uint64_t index, const std::string& blob) {
  return call(rig, host, "RESTORE_ENTRY", [&](CborWriter& w) {
    w.map(2);
    w.text("index"); w.uint(index);
    w.text("blob"); put_bytes(w, blob);
  });
}
static Reply restore_end(Rig& rig, Host& host) { return call(rig, host, "RESTORE_END"); }

static std::string add_web_pw(Rig& rig, Host& host, const char* site, const char* user, const char* pw) {
  rig.press_after(700, Press::Short);
  std::string origin = std::string("https://") + site;
  Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(4);
    w.text("origin"); w.text(origin.c_str());
    w.text("site"); w.text(site);
    w.text("username"); w.text(user);
    w.text("password"); w.text(pw);
  });
  rig.button.events.clear();
  return r.ok() ? r.result()->get("entry")->get("id")->s : "";
}

struct Backup { std::string salt; uint64_t iter = 0, count = 0; std::vector<std::string> blobs; };

/// Eksport: hamma yozuvlar (ro'yxat tartibida). ok=false bo'lsa xato.
static Backup do_export(Rig& rig, Host& host, const char* pass = kPass) {
  Backup b;
  Reply r = export_begin(rig, host, pass);
  if (!r.ok()) return b;
  b.salt = r.result()->get("salt")->s;
  b.iter = r.result()->get("iter")->u;
  b.count = r.result()->get("count")->u;
  for (uint64_t i = 0; i < b.count; i++) b.blobs.push_back(export_get(rig, host, i).result()->get("blob")->s);
  export_end(rig, host);
  return b;
}

/// Blob kaliti, AAD va nonce (qurilma kodisiz, shartnoma bo'yicha).
static void blob_params(const char* pass, const std::string& salt, uint32_t iter, uint32_t count, uint32_t index,
                        uint8_t key[32], uint8_t aad[16], uint64_t* ctr) {
  crypto::pbkdf2_sha256((const uint8_t*)pass, strlen(pass), (const uint8_t*)salt.data(), salt.size(), iter, key, 32);
  memcpy(aad, "KALITBK1", 8);
  for (int i = 0; i < 4; i++) { aad[8 + i] = (uint8_t)(count >> (8 * (3 - i))); aad[12 + i] = (uint8_t)(index >> (8 * (3 - i))); }
  // nonce = 4 nol || u64 BE index; crypto API counter'ni LE yozadi -> bayt tartibini teskari beramiz
  // BE: bayt 4..11 = 0,0,0,0,i3,i2,i1,i0 -> LE counter bayt j = nonce[4+j]: j=4..7 = i3..i0
  *ctr = 0;
  for (int i = 0; i < 4; i++) *ctr |= (uint64_t)((index >> (8 * (3 - i))) & 0xff) << (8 * (4 + i));
}

/// Mustaqil (qurilma kodisiz) blob yasash: shartnomadagi nonce/AAD/CBOR formatini tekshiradi. c < 0 = "c" yozilmaydi.
static std::string craft_blob(const char* pass, const std::string& salt, uint32_t iter, uint32_t count, uint32_t index,
                              const char* s, const char* u, const char* p, const char* t, uint64_t k, int c = -1) {
  uint8_t key[32], aad[16];
  uint64_t ctr = 0;
  blob_params(pass, salt, iter, count, index, key, aad, &ctr);
  uint8_t plain[1200];
  CborWriter w(plain, sizeof plain);
  w.map(c < 0 ? 5 : 6);
  w.text("s"); w.text(s);
  w.text("u"); w.text(u);
  w.text("p"); w.text(p);
  w.text("t"); w.text(t);
  w.text("k"); w.uint(k);
  if (c >= 0) { w.text("c"); w.uint((uint64_t)c); }
  uint8_t out[1300];
  size_t n = crypto::aead_encrypt(key, ctr, aad, 16, plain, w.size(), out, sizeof out);
  return std::string((const char*)out, n);
}

/// Qurilma bergan blobni ochib CBOR map sifatida qaytaradi; muvaffaqiyatsiz bo'lsa map bo'sh.
static V open_blob(const char* pass, const std::string& salt, uint32_t iter, uint32_t count, uint32_t index,
                   const std::string& blob) {
  uint8_t key[32], aad[16];
  uint64_t ctr = 0;
  blob_params(pass, salt, iter, count, index, key, aad, &ctr);
  uint8_t plain[2400];
  size_t pn = 0, pos = 0;
  V out;
  if (!crypto::aead_decrypt(key, ctr, aad, 16, (const uint8_t*)blob.data(), blob.size(), plain, sizeof plain, &pn) ||
      !parse_v(plain, pn, &pos, &out) || pos != pn)
    return V();
  return out;
}

static bool contains(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

static void setup_two(Rig& rig, Host& host) {
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  TEST_ASSERT_FALSE(add_web_pw(rig, host, "example.com", "ali", "WebSecretPw-123").empty());
  TEST_ASSERT_FALSE(add_secret(rig, host, "Office WiFi", "home", "WifiSecretPw-456").empty());
}

void test_export_begin_confirm_info_and_blobs_are_opaque() {
  Rig rig;
  Host host(1);
  setup_two(rig, host);
  Reply b = export_begin(rig, host);
  TEST_ASSERT_TRUE(b.ok());
  const V* d = b.events[0].get("d");
  TEST_ASSERT_EQUAL_STRING("export", d->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("2 ta yozuv", d->get("site")->s.c_str());
  TEST_ASSERT_NULL(d->get("username"));
  TEST_ASSERT_NULL(d->get("code"));
  TEST_ASSERT_EQUAL(2, b.result()->get("count")->u);
  TEST_ASSERT_EQUAL(16, b.result()->get("salt")->s.size());
  TEST_ASSERT_EQUAL(V::Y, b.result()->get("salt")->t);
  TEST_ASSERT_EQUAL(200000, b.result()->get("iter")->u);
  bool asked = false;
  for (auto& e : rig.display.events) asked = asked || e == "ask:export|2 ta yozuv||";
  TEST_ASSERT_TRUE(asked);
  std::string b0 = export_get(rig, host, 0).result()->get("blob")->s;
  std::string b1 = export_get(rig, host, 1).result()->get("blob")->s;
  // ochiq parol, sayt, username ciphertext'da yo'q
  for (const std::string& blob : {b0, b1}) {
    TEST_ASSERT_FALSE(contains(blob, "WebSecretPw-123"));
    TEST_ASSERT_FALSE(contains(blob, "WifiSecretPw-456"));
    TEST_ASSERT_FALSE(contains(blob, "example.com"));
    TEST_ASSERT_FALSE(contains(blob, "Office WiFi"));
  }
  TEST_ASSERT_TRUE(b0 != b1);
  // yana bir bor eksport: boshqa tuz -> boshqa ciphertext (deterministik emas)
  TEST_ASSERT_TRUE(export_end(rig, host).ok());
  Reply b2 = export_begin(rig, host);
  TEST_ASSERT_TRUE(b2.result()->get("salt")->s != b.result()->get("salt")->s);
  TEST_ASSERT_TRUE(export_get(rig, host, 0).result()->get("blob")->s != b0);
}

void test_export_blob_matches_contract_and_passphrase_not_persisted() {
  Rig rig;
  Host host(1);
  setup_two(rig, host);
  Backup bk = do_export(rig, host);
  TEST_ASSERT_EQUAL(2, bk.blobs.size());
  // mustaqil yasalgan blob (kontraktdagi nonce/AAD/CBOR) qurilmada ochiladi
  Rig rig2;
  Host h2(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig2, h2));
  TEST_ASSERT_TRUE(restore_begin(rig2, h2, bk.salt, bk.iter, 2).ok());
  TEST_ASSERT_EQUAL_STRING("added", restore_entry(rig2, h2, 0, bk.blobs[0]).result()->get("result")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("added", restore_entry(rig2, h2, 1, bk.blobs[1]).result()->get("result")->s.c_str());
  // passphrase flash'da ham, logda ham yo'q
  TEST_ASSERT_FALSE(rig.store.contains(kPass));
  TEST_ASSERT_FALSE(rig2.store.contains(kPass));
  for (auto& l : rig.log.lines) TEST_ASSERT_FALSE(contains(l, kPass));
  for (auto& l : rig2.log.lines) TEST_ASSERT_FALSE(contains(l, kPass));
}

void test_restore_accepts_independently_crafted_blobs() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string salt(16, '\x07');
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, 100000, 2).ok());
  std::string a = craft_blob(kPass, salt, 100000, 2, 0, "shop.uz", "bob", "pw-one-123", "Shop", 0);
  std::string b = craft_blob(kPass, salt, 100000, 2, 1, "", "", "pw-two-456", "Server", 1);
  TEST_ASSERT_EQUAL_STRING("added", restore_entry(rig, host, 0, a).result()->get("result")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("added", restore_entry(rig, host, 1, b).result()->get("result")->s.c_str());
  Reply l = call(rig, host, "LIST");
  const auto& es = l.result()->get("entries")->a;
  TEST_ASSERT_EQUAL(2, es.size());
  TEST_ASSERT_EQUAL_STRING("shop.uz", es[0].get("site")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("Shop", es[0].get("title")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("secret", es[1].get("kind")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("Server", es[1].get("title")->s.c_str());
}

void test_export_errors_before_confirm_have_no_events() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  Reply r = export_begin(rig, host);  // bo'sh vault
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", r.error().c_str());
  TEST_ASSERT_EQUAL(0, r.events.size());
  add_web_pw(rig, host, "example.com", "ali", "pw-123456789");
  r = export_begin(rig, host, "short");
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", r.error().c_str());
  TEST_ASSERT_EQUAL(0, r.events.size());
  std::string big(129, 'x');
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_begin(rig, host, big.c_str()).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", call(rig, host, "EXPORT_BEGIN").error().c_str());
  std::string ok128(128, 'x'), ok10(10, 'y');
  TEST_ASSERT_TRUE(export_begin(rig, host, ok128.c_str()).ok());
  r = export_begin(rig, host, ok10.c_str());  // sessiya ochiq
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", r.error().c_str());
  TEST_ASSERT_EQUAL(0, r.events.size());
  export_end(rig, host);
  TEST_ASSERT_TRUE(export_begin(rig, host, ok10.c_str()).ok());
  export_end(rig, host);
  // import sessiyasi ochiq
  import_begin(rig, host, 2);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_begin(rig, host).error().c_str());
  import_end(rig, host);
  // qulflangan
  call(rig, host, "LOCK");
  TEST_ASSERT_EQUAL_STRING("LOCKED", export_begin(rig, host).error().c_str());
  TEST_ASSERT_EQUAL_STRING("LOCKED", export_get(rig, host, 0).error().c_str());
  // ishonchsiz host
  Host other(2);
  connect(rig, other);
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", export_begin(rig, other).error().c_str());
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", export_get(rig, other, 0).error().c_str());
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", export_end(rig, other).error().c_str());
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", restore_end(rig, other).error().c_str());
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", restore_begin(rig, other, std::string(16, 'a'), 100000, 1).error().c_str());
}

void test_export_reject_timeout_open_no_session_and_each_begin_needs_button() {
  Rig rig;
  Host host(1);
  setup_two(rig, host);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", export_begin(rig, host, kPass, Press::Long).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_get(rig, host, 0).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", export_begin(rig, host, kPass, Press::None).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_get(rig, host, 0).error().c_str());
  // tugmasiz BEGIN hech qachon sessiya ochmaydi: har BEGIN yangi bosish talab qiladi
  TEST_ASSERT_TRUE(export_begin(rig, host).ok());
  export_end(rig, host);
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", export_begin(rig, host, kPass, Press::None).error().c_str());
  // restore BEGIN ham
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", restore_begin(rig, host, std::string(16, 'a'), 100000, 1, kPass, Press::Long).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", restore_begin(rig, host, std::string(16, 'a'), 100000, 1, kPass, Press::None).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 0, "x").error().c_str());
}

void test_export_get_validation_and_end_idempotent() {
  Rig rig;
  Host host(1);
  setup_two(rig, host);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_get(rig, host, 0).error().c_str());  // sessiyasiz
  TEST_ASSERT_TRUE(export_begin(rig, host).ok());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_get(rig, host, 2).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", call(rig, host, "EXPORT_GET").error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_get(rig, host, 1000000).error().c_str());
  TEST_ASSERT_TRUE(export_get(rig, host, 1).ok());
  TEST_ASSERT_TRUE(export_get(rig, host, 1).ok());  // takror o'qish mumkin
  TEST_ASSERT_TRUE(export_end(rig, host).ok());
  TEST_ASSERT_TRUE(export_end(rig, host).ok());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_get(rig, host, 0).error().c_str());
  // EXPORT_END qulflangan vaultda ham OK
  call(rig, host, "LOCK");
  TEST_ASSERT_TRUE(export_end(rig, host).ok());
}

void test_export_session_blocks_mutations_with_busy() {
  Rig rig;
  Host host(1);
  setup_two(rig, host);
  std::string id = call(rig, host, "LIST").result()->get("entries")->a[0].get("id")->s;
  TEST_ASSERT_TRUE(export_begin(rig, host).ok());
  TEST_ASSERT_EQUAL_STRING("BUSY", quick_add(rig, host, 1).error().c_str());
  TEST_ASSERT_EQUAL_STRING("BUSY", call(rig, host, "DELETE_ENTRY", [&](CborWriter& w) { w.map(1); w.text("id"); w.text(id.c_str()); }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("BUSY", call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) { w.map(2); w.text("id"); w.text(id.c_str()); w.text("username"); w.text("z"); }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("BUSY", change_master(rig, host, kMaster, kNewMaster).error().c_str());
  TEST_ASSERT_EQUAL(2, call(rig, host, "LIST").result()->get("entries")->a.size());
  TEST_ASSERT_TRUE(export_get(rig, host, 1).ok());
  export_end(rig, host);
  TEST_ASSERT_TRUE(add_web_pw(rig, host, "new.com", "u", "pw-123456789").size() > 0);
}

void test_export_session_ends_on_timeout_lock_and_reset() {
  Rig rig;
  Host host(1);
  setup_two(rig, host);
  TEST_ASSERT_TRUE(export_begin(rig, host).ok());
  rig.clock.t += 119000;
  TEST_ASSERT_TRUE(export_get(rig, host, 0).ok());
  rig.clock.t += 2000;
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_get(rig, host, 0).error().c_str());
  // LOCK
  TEST_ASSERT_TRUE(export_begin(rig, host).ok());
  call(rig, host, "LOCK");
  TEST_ASSERT_TRUE(call(rig, host, "UNLOCK", [](CborWriter& w) { params_master(w, kMaster); }).ok());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_get(rig, host, 0).error().c_str());
  // ulanish uzilishi
  TEST_ASSERT_TRUE(export_begin(rig, host).ok());
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_get(rig, again, 0).error().c_str());
}

void test_roundtrip_export_wipe_restore_identical_incl_secret() {
  Rig a;
  Host ha(1);
  setup_two(a, ha);
  TEST_ASSERT_FALSE(add_secret(a, ha, "NoUser", nullptr, "pw-nouser-789").empty());
  Backup bk = do_export(a, ha);
  TEST_ASSERT_EQUAL(3, bk.count);
  Reply la = call(a, ha, "LIST");

  Rig b;  // yangi (zavod) qurilma: yangi vault
  Host hb(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(b, hb));
  Reply rb = restore_begin(b, hb, bk.salt, bk.iter, bk.count);
  TEST_ASSERT_TRUE(rb.ok());
  TEST_ASSERT_EQUAL_STRING("restore", rb.events[0].get("d")->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("3 ta yozuv", rb.events[0].get("d")->get("site")->s.c_str());
  for (uint64_t i = 0; i < bk.count; i++)
    TEST_ASSERT_EQUAL_STRING("added", restore_entry(b, hb, i, bk.blobs[i]).result()->get("result")->s.c_str());
  // count tugadi: sessiya o'z-o'zidan yopilgan
  Reply end = restore_end(b, hb);
  TEST_ASSERT_EQUAL(0, end.result()->get("added")->u);
  TEST_ASSERT_EQUAL(0, end.result()->get("skipped")->u);
  Reply lb = call(b, hb, "LIST");
  const auto& ea = la.result()->get("entries")->a;
  const auto& eb = lb.result()->get("entries")->a;
  TEST_ASSERT_EQUAL(3, eb.size());
  for (size_t i = 0; i < 3; i++) {
    for (const char* k : {"kind", "site", "username"}) TEST_ASSERT_EQUAL_STRING(ea[i].get(k)->s.c_str(), eb[i].get(k)->s.c_str());
    const V* ta = ea[i].get("title");
    const V* tb = eb[i].get("title");
    TEST_ASSERT_EQUAL(ta != nullptr, tb != nullptr);
    if (ta) TEST_ASSERT_EQUAL_STRING(ta->s.c_str(), tb->s.c_str());
  }
  // parollar: web (GET_CREDENTIAL) va secret (REVEAL_SECRET)
  b.press_after(700, Press::Short);
  Reply c = call(b, hb, "GET_CREDENTIAL", [&](CborWriter& w) {
    w.map(2); w.text("id"); w.text(eb[0].get("id")->s.c_str()); w.text("origin"); w.text("https://example.com");
  });
  TEST_ASSERT_EQUAL_STRING("WebSecretPw-123", c.result()->get("password")->s.c_str());
  b.press_after(700, Press::Short);
  c = call(b, hb, "REVEAL_SECRET", [&](CborWriter& w) { w.map(1); w.text("id"); w.text(eb[1].get("id")->s.c_str()); });
  TEST_ASSERT_EQUAL_STRING("WifiSecretPw-456", c.result()->get("password")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("home", c.result()->get("username")->s.c_str());
  b.press_after(700, Press::Short);
  c = call(b, hb, "REVEAL_SECRET", [&](CborWriter& w) { w.map(1); w.text("id"); w.text(eb[2].get("id")->s.c_str()); });
  TEST_ASSERT_EQUAL_STRING("pw-nouser-789", c.result()->get("password")->s.c_str());
}

void test_restore_wrong_passphrase_ends_session_and_spares_attempt_counter() {
  Rig a;
  Host ha(1);
  setup_two(a, ha);
  Backup bk = do_export(a, ha);
  Rig b;
  Host hb(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(b, hb));
  TEST_ASSERT_TRUE(restore_begin(b, hb, bk.salt, bk.iter, 2, "wrong passphrase!").ok());
  TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", restore_entry(b, hb, 0, bk.blobs[0]).error().c_str());
  TEST_ASSERT_EQUAL(10, attempts_left(b, hb));
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(b, hb, 0, bk.blobs[0]).error().c_str());  // sessiya tugagan
  TEST_ASSERT_EQUAL(0, call(b, hb, "LIST").result()->get("entries")->a.size());
  // 12 marta noto'g'ri passphrase: hisoblagich o'zgarmaydi, wipe yo'q (har biri tugma talab qiladi)
  for (int i = 0; i < 12; i++) {
    TEST_ASSERT_TRUE(restore_begin(b, hb, bk.salt, bk.iter, 2, "wrong passphrase!").ok());
    TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", restore_entry(b, hb, 0, bk.blobs[0]).error().c_str());
  }
  TEST_ASSERT_EQUAL(10, attempts_left(b, hb));
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", restore_begin(b, hb, bk.salt, bk.iter, 2, "wrong passphrase!", Press::None).error().c_str());
}

void test_restore_detects_swap_replay_wrong_count_and_tampering() {
  Rig a;
  Host ha(1);
  setup_two(a, ha);
  Backup bk = do_export(a, ha);
  Rig b;
  Host hb(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(b, hb));
  // almashtirish
  TEST_ASSERT_TRUE(restore_begin(b, hb, bk.salt, bk.iter, 2).ok());
  TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", restore_entry(b, hb, 0, bk.blobs[1]).error().c_str());
  // boshqa indeksda qayta yuborish
  TEST_ASSERT_TRUE(restore_begin(b, hb, bk.salt, bk.iter, 2).ok());
  TEST_ASSERT_EQUAL_STRING("added", restore_entry(b, hb, 0, bk.blobs[0]).result()->get("result")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", restore_entry(b, hb, 1, bk.blobs[0]).error().c_str());
  call(b, hb, "LOCK");
  // noto'g'ri count (3 ta deb, 2 ta bor)
  TEST_ASSERT_TRUE(call(b, hb, "UNLOCK", [](CborWriter& w) { params_master(w, kMaster); }).ok());
  TEST_ASSERT_TRUE(restore_begin(b, hb, bk.salt, bk.iter, 3).ok());
  TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", restore_entry(b, hb, 0, bk.blobs[0]).error().c_str());
  // bir bit buzilgan blob (va kesilgan blob)
  for (int mode = 0; mode < 3; mode++) {
    TEST_ASSERT_TRUE(restore_begin(b, hb, bk.salt, bk.iter, 2).ok());
    std::string bad = bk.blobs[1];
    if (mode == 0) bad[3] ^= 1;
    else if (mode == 1) bad[bad.size() - 1] ^= 1;
    else bad.resize(10);
    TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", restore_entry(b, hb, 1, bad).error().c_str());
  }
  // buzilgan tuz -> boshqa kalit
  std::string salt2 = bk.salt;
  salt2[0] ^= 1;
  TEST_ASSERT_TRUE(restore_begin(b, hb, salt2, bk.iter, 2).ok());
  TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", restore_entry(b, hb, 1, bk.blobs[1]).error().c_str());
  // boshqa iter -> boshqa kalit
  TEST_ASSERT_TRUE(restore_begin(b, hb, bk.salt, bk.iter + 1, 2).ok());
  TEST_ASSERT_EQUAL_STRING("BAD_PASSWORD", restore_entry(b, hb, 1, bk.blobs[1]).error().c_str());
  TEST_ASSERT_EQUAL(10, attempts_left(b, hb));
}

void test_restore_begin_validation_has_no_confirm() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  const std::string salt(16, 'a');
  struct C { std::string salt; uint64_t iter, count; const char* pass; };
  static const std::string kLongPass(129, 'p');
  const C bad[] = {
      {salt, 99999, 1, kPass}, {salt, 1000001, 1, kPass}, {salt, 100000, 0, kPass}, {salt, 100000, kMaxEntries + 1, kPass},
      {std::string(15, 'a'), 100000, 1, kPass}, {std::string(17, 'a'), 100000, 1, kPass}, {salt, 100000, 1, "short"},
      {salt, 100000, 1, kLongPass.c_str()},
  };
  for (const C& c : bad) {
    Reply r = restore_begin(rig, host, c.salt, c.iter, c.count, c.pass);
    TEST_ASSERT_EQUAL_STRING("INVALID_STATE", r.error().c_str());
    TEST_ASSERT_EQUAL(0, r.events.size());
  }
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", call(rig, host, "RESTORE_BEGIN").error().c_str());
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, 100000, 1).ok());  // chegaralar o'tadi
  Reply r = restore_begin(rig, host, salt, 100000, 1);                // sessiya ochiq
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", r.error().c_str());
  TEST_ASSERT_EQUAL(0, r.events.size());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", import_begin(rig, host, 1).error().c_str());  // import va restore birga emas
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_begin(rig, host).error().c_str());
  restore_end(rig, host);
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, 1000000, kMaxEntries).ok());
  restore_end(rig, host);
  import_begin(rig, host, 2);
  r = restore_begin(rig, host, salt, 100000, 1);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", r.error().c_str());
  TEST_ASSERT_EQUAL(0, r.events.size());
  import_end(rig, host);
  call(rig, host, "LOCK");
  TEST_ASSERT_EQUAL_STRING("LOCKED", restore_begin(rig, host, salt, 100000, 1).error().c_str());
}

void test_restore_entry_validation_keeps_session() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  const std::string salt(16, '\x11');
  const uint32_t it = 100000;
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, it, 3).ok());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 3, "x").error().c_str());  // index >= count
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", call(rig, host, "RESTORE_ENTRY", [](CborWriter& w) { w.map(1); w.text("index"); w.uint(0); }).error().c_str());
  struct R { const char *s, *u, *p, *t; uint64_t k; };
  const R bad[] = {
      {"Example.com", "u", "pw", "", 0},   // katta harf
      {"localhost", "u", "pw", "", 0},      // < 2 label
      {".a.com", "u", "pw", "", 0},
      {"a.com", "", "pw", "", 0},           // web: username majburiy
      {"", "u", "pw", "", 0},               // web: site majburiy
      {"a.com", "u", "", "", 0},            // bo'sh parol
      {"", "u", "pw", "", 1},               // secret: title majburiy
      {"a.com", "u", "pw", "T", 1},         // secret: site bo'sh bo'lishi kerak
      {"a.com", "u", "pw", "", 2},          // noma'lum kind
  };
  for (const R& x : bad) {
    std::string b = craft_blob(kPass, salt, it, 3, 0, x.s, x.u, x.p, x.t, x.k);
    TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 0, b).error().c_str());
  }
  std::string longp(513, 'p');
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 0, craft_blob(kPass, salt, it, 3, 0, "a.com", "u", longp.c_str(), "", 0)).error().c_str());
  std::string budget(100, 'b');  // site+user+title > 160
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 0, craft_blob(kPass, salt, it, 3, 0, "a.com", budget.c_str(), "pw", budget.c_str(), 0)).error().c_str());
  TEST_ASSERT_EQUAL(0, call(rig, host, "LIST").result()->get("entries")->a.size());
  // sessiya hamon ochiq; noto'g'ri struktura (4 kalit) ham INVALID_STATE emas, autentifikatsiyadan o'tsa ham rad
  TEST_ASSERT_EQUAL_STRING("added", restore_entry(rig, host, 0, craft_blob(kPass, salt, it, 3, 0, "a.com", "u", "pw", "", 0)).result()->get("result")->s.c_str());
  // bir indeks ikki marta
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 0, craft_blob(kPass, salt, it, 3, 0, "b.com", "u", "pw", "", 0)).error().c_str());
  TEST_ASSERT_EQUAL(1, restore_end(rig, host).result()->get("added")->u);
}

void test_restore_skips_duplicates_and_reports_counts() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  add_web_pw(rig, host, "a.com", "u", "OLD-pw-123456");
  add_secret(rig, host, "S1", "x", "secret-old");
  const std::string salt(16, '\x22');
  const uint32_t it = 100000;
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, it, 4).ok());
  TEST_ASSERT_EQUAL_STRING("duplicate", restore_entry(rig, host, 0, craft_blob(kPass, salt, it, 4, 0, "a.com", "u", "NEW-pw-123456", "", 0)).result()->get("result")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("added", restore_entry(rig, host, 1, craft_blob(kPass, salt, it, 4, 1, "a.com", "other", "pw", "", 0)).result()->get("result")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("duplicate", restore_entry(rig, host, 2, craft_blob(kPass, salt, it, 4, 2, "", "x", "pw", "S1", 1)).result()->get("result")->s.c_str());
  Reply r = restore_end(rig, host);  // sessiya hali ochiq (3/4)
  TEST_ASSERT_EQUAL(1, r.result()->get("added")->u);
  TEST_ASSERT_EQUAL(2, r.result()->get("skipped")->u);
  TEST_ASSERT_EQUAL(3, call(rig, host, "LIST").result()->get("entries")->a.size());
  // mavjud yozuvning paroli o'zgarmagan
  rig.press_after(700, Press::Short);
  Reply c = call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
    w.map(2);
    w.text("id"); w.text(call(rig, host, "LIST").result()->get("entries")->a[0].get("id")->s.c_str());
    w.text("origin"); w.text("https://a.com");
  });
  TEST_ASSERT_EQUAL_STRING("OLD-pw-123456", c.result()->get("password")->s.c_str());
  // RESTORE_END sessiyasiz = {0,0}
  r = restore_end(rig, host);
  TEST_ASSERT_EQUAL(0, r.result()->get("added")->u);
  TEST_ASSERT_EQUAL(0, r.result()->get("skipped")->u);
}

void test_restore_respects_entry_limit_and_duplicates_do_not_consume_capacity() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  TEST_ASSERT_TRUE(import_begin(rig, host, kMaxEntries - 1).ok());
  for (int i = 0; i < (int)kMaxEntries - 1; i++) TEST_ASSERT_TRUE(quick_add(rig, host, i).ok());  // n0.com .. , user "u", pw "pw"
  import_end(rig, host);
  const std::string salt(16, '\x33');
  const uint32_t it = 100000;
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, it, 3).ok());
  TEST_ASSERT_EQUAL_STRING("added", restore_entry(rig, host, 0, craft_blob(kPass, salt, it, 3, 0, "new1.com", "u", "pw", "", 0)).result()->get("result")->s.c_str());
  // to'la: duplicate hali ham duplicate; yangi yozuv INVALID_STATE (import bilan bir xil kod), sessiya ochiq
  TEST_ASSERT_EQUAL_STRING("duplicate", restore_entry(rig, host, 1, craft_blob(kPass, salt, it, 3, 1, "n0.com", "u", "pw", "", 0)).result()->get("result")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 2, craft_blob(kPass, salt, it, 3, 2, "new2.com", "u", "pw", "", 0)).error().c_str());
  TEST_ASSERT_EQUAL(kMaxEntries, list_all(rig, host).size());
  Reply r = restore_end(rig, host);
  TEST_ASSERT_EQUAL(1, r.result()->get("added")->u);
  TEST_ASSERT_EQUAL(1, r.result()->get("skipped")->u);
}

void test_restore_session_ends_on_timeout_lock_reset_wipe_and_end() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  const std::string salt(16, '\x44');
  const uint32_t it = 100000;
  auto good = [&](uint32_t idx, uint32_t cnt) { return craft_blob(kPass, salt, it, cnt, idx, "a.com", "u", "pw", "", 0); };
  // timeout
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, it, 2).ok());
  rig.clock.t += 121000;
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 0, good(0, 2)).error().c_str());
  // LOCK
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, it, 2).ok());
  call(rig, host, "LOCK");
  TEST_ASSERT_EQUAL_STRING("LOCKED", restore_entry(rig, host, 0, good(0, 2)).error().c_str());
  TEST_ASSERT_EQUAL(0, restore_end(rig, host).result()->get("added")->u);  // qulflangan vaultda ham ishlaydi
  TEST_ASSERT_TRUE(call(rig, host, "UNLOCK", [](CborWriter& w) { params_master(w, kMaster); }).ok());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 0, good(0, 2)).error().c_str());
  // ulanish uzilishi
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, it, 2).ok());
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, again, 0, good(0, 2)).error().c_str());
  // RESTORE_END
  TEST_ASSERT_TRUE(restore_begin(rig, again, salt, it, 2).ok());
  TEST_ASSERT_TRUE(restore_end(rig, again).ok());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, again, 0, good(0, 2)).error().c_str());
  // count tugashi
  TEST_ASSERT_TRUE(restore_begin(rig, again, salt, it, 1).ok());
  TEST_ASSERT_TRUE(restore_entry(rig, again, 0, good(0, 1)).ok());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, again, 0, good(0, 1)).error().c_str());
  // wipe (10 ta noto'g'ri CHANGE_MASTER) sessiyani o'ldiradi
  TEST_ASSERT_TRUE(restore_begin(rig, again, salt, it, 2).ok());
  std::string last;
  for (int i = 0; i < 10; i++) last = change_master(rig, again, "wrong wrong wrong", kNewMaster).error();
  TEST_ASSERT_EQUAL_STRING("WIPED", last.c_str());
  Host third(1);
  TEST_ASSERT_TRUE(connect(rig, third));
  TEST_ASSERT_TRUE(pair(rig, third));
  TEST_ASSERT_TRUE(call(rig, third, "ONBOARD", [](CborWriter& w) { params_master(w, kMaster); }).ok());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, third, 0, good(0, 2)).error().c_str());
}

void test_restore_session_does_not_relax_other_commands() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string web = add_web_pw(rig, host, "example.com", "ali", "pw-123456789");
  std::string sec = add_secret(rig, host, "S", "u", "secret-pw");
  const std::string salt(16, '\x55');
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, 100000, 2).ok());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", quick_add(rig, host, 1).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
    w.map(2); w.text("id"); w.text(web.c_str()); w.text("origin"); w.text("https://example.com");
  }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "REVEAL_SECRET", [&](CborWriter& w) { w.map(1); w.text("id"); w.text(sec.c_str()); }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "DELETE_ENTRY", [&](CborWriter& w) { w.map(1); w.text("id"); w.text(web.c_str()); }).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", export_get(rig, host, 0).error().c_str());
  TEST_ASSERT_EQUAL(2, call(rig, host, "LIST").result()->get("entries")->a.size());
}

void test_max_blob_size_fits_frame() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  // eng yomon real holat: secret, title 64 + username 96 + parol 512 (site+user+title <= 160)
  std::string user(96, 'u'), title(64, 't'), pass(512, 'p');
  rig.press_after(700, Press::Short);
  Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(4);
    w.text("kind"); w.text("secret");
    w.text("title"); w.text(title.c_str());
    w.text("username"); w.text(user.c_str());
    w.text("password"); w.text(pass.c_str());
  });
  TEST_ASSERT_TRUE(r.ok());
  rig.button.events.clear();
  Backup bk = do_export(rig, host);
  TEST_ASSERT_EQUAL(1, bk.blobs.size());
  // map1 + s(2+1) + u(2+2+96) + p(2+3+512) + t(2+2+64) + k(2+1) + tag16
  TEST_ASSERT_EQUAL(1 + 3 + 100 + 517 + 68 + 3 + 16, bk.blobs[0].size());
  Rig b;
  Host hb(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(b, hb));
  TEST_ASSERT_TRUE(restore_begin(b, hb, bk.salt, bk.iter, 1).ok());
  TEST_ASSERT_TRUE(restore_entry(b, hb, 0, bk.blobs[0]).ok());
}

// ---- v1.1: sahifalangan LIST, host vaqti, qurilma auto-lock ----
void test_list_is_paginated_and_cursor_walks_all_entries() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  const int total = (int)kListPage * 2 + 5;
  TEST_ASSERT_TRUE(import_begin(rig, host, total).ok());
  for (int i = 0; i < total; i++) TEST_ASSERT_TRUE(quick_add(rig, host, i).ok());
  Reply p1 = call(rig, host, "LIST");
  TEST_ASSERT_EQUAL(kListPage, p1.result()->get("entries")->a.size());
  TEST_ASSERT_TRUE(p1.result()->get("next") != nullptr);
  int pages = 0;
  std::vector<V> all = list_all(rig, host, &pages);
  TEST_ASSERT_EQUAL(total, all.size());
  TEST_ASSERT_EQUAL(3, pages);
  for (size_t i = 0; i < all.size(); i++)  // takrorsiz, tartib bilan
    TEST_ASSERT_EQUAL_STRING(("n" + std::to_string(i) + ".com").c_str(), all[i].get("site")->s.c_str());
  // aniq sig'im chegarasi: oxirgi sahifada `next` yo'q (kListPage ga karrali)
  Rig rig2;
  Host h2(2);
  paired_and_unlocked(rig2, h2);
  import_begin(rig2, h2, (int)kListPage);
  for (int i = 0; i < (int)kListPage; i++) quick_add(rig2, h2, i);
  Reply exact = call(rig2, h2, "LIST");
  TEST_ASSERT_EQUAL(kListPage, exact.result()->get("entries")->a.size());
  TEST_ASSERT_TRUE(exact.result()->get("next") == nullptr);
  // oxiridan keyingi / ulkan cursor: bo'sh sahifa, next yo'q
  Reply beyond = call(rig, host, "LIST", [](CborWriter& w) { w.map(1); w.text("cursor"); w.uint(100000); });
  TEST_ASSERT_TRUE(beyond.ok());
  TEST_ASSERT_EQUAL(0, beyond.result()->get("entries")->a.size());
  TEST_ASSERT_TRUE(beyond.result()->get("next") == nullptr);
}

void test_full_capacity_list_fits_frames_with_worst_case_metadata() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  // meta byudjeti chegarasida (site+user+title = 160) eng katta yozuvlar
  const std::string user(100, 'u'), title(30, 't');
  TEST_ASSERT_TRUE(import_begin(rig, host, kMaxEntries).ok());
  for (int i = 0; i < (int)kMaxEntries; i++) {
    std::string site = "s" + std::to_string(i);
    site += std::string(26 - site.size(), 'x') + ".com";  // 30 bayt
    std::string origin = "https://" + site;
    Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
      w.map(6); w.text("origin"); w.text(origin.c_str()); w.text("site"); w.text(site.c_str());
      w.text("username"); w.text(user.c_str()); w.text("title"); w.text(title.c_str());
      w.text("password"); w.text("pw"); w.text("now"); w.uint(1700000000ULL + i);
    });
    TEST_ASSERT_EQUAL_STRING("", r.error().c_str());
  }
  int pages = 0;
  std::vector<V> all = list_all(rig, host, &pages);
  TEST_ASSERT_EQUAL(kMaxEntries, all.size());
  TEST_ASSERT_EQUAL(kMaxEntries / kListPage, pages);
  TEST_ASSERT_EQUAL_UINT64(1700000000ULL + 255, all[255].get("updatedAt")->u);
}

void test_now_param_sets_updated_at_on_add_update_and_restore() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  rig.press_after(700, Press::Short);
  Reply a = call(rig, host, "ADD_ENTRY", [](CborWriter& w) {
    w.map(5); w.text("origin"); w.text("https://a.com"); w.text("site"); w.text("a.com");
    w.text("username"); w.text("u"); w.text("password"); w.text("pw"); w.text("now"); w.uint(1700000000ULL);
  });
  TEST_ASSERT_TRUE(a.ok());
  TEST_ASSERT_EQUAL_UINT64(1700000000ULL, a.result()->get("entry")->get("updatedAt")->u);
  const std::string id = a.result()->get("entry")->get("id")->s;
  rig.press_after(700, Press::Short);
  Reply u0 = call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) {
    w.map(2); w.text("id"); w.text(id.c_str()); w.text("title"); w.text("T");
  });
  TEST_ASSERT_EQUAL_UINT64(1700000000ULL, u0.result()->get("entry")->get("updatedAt")->u);  // now yo'q: o'zgarmaydi
  rig.press_after(700, Press::Short);
  Reply u1 = call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) {
    w.map(3); w.text("id"); w.text(id.c_str()); w.text("password"); w.text("new-pw"); w.text("now"); w.uint(1800000000ULL);
  });
  TEST_ASSERT_EQUAL_UINT64(1800000000ULL, u1.result()->get("entry")->get("updatedAt")->u);
  // restore: now berilsa shu vaqt
  const std::string salt(16, '\x55');
  const uint32_t it = 100000;
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, it, 1).ok());
  Reply re = call(rig, host, "RESTORE_ENTRY", [&](CborWriter& w) {
    const std::string blob = craft_blob(kPass, salt, it, 1, 0, "r.com", "u", "pw", "", 0);
    w.map(3); w.text("index"); w.uint(0); w.text("blob"); w.bytes((const uint8_t*)blob.data(), blob.size()); w.text("now"); w.uint(1900000000ULL);
  });
  TEST_ASSERT_TRUE(re.ok());
  bool found = false;
  for (const V& e : list_all(rig, host))
    if (e.get("site")->s == "r.com") { found = true; TEST_ASSERT_EQUAL_UINT64(1900000000ULL, e.get("updatedAt")->u); }
  TEST_ASSERT_TRUE(found);
}

void test_device_auto_locks_after_inactivity_and_notifies_host() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  add_entry(rig, host, "https://a.com", "a.com", "u");
  rig.clock.t += 299000;
  rig.dev->loop();
  TEST_ASSERT_EQUAL_STRING("UNLOCKED", call(rig, host, "GET_STATUS").result()->get("state")->s.c_str());  // so'rov taymerni nolga qaytaradi
  rig.clock.t += 299000;
  rig.dev->loop();
  TEST_ASSERT_EQUAL_STRING("UNLOCKED", call(rig, host, "GET_STATUS").result()->get("state")->s.c_str());
  rig.clock.t += 300001;
  rig.dev->loop();
  Reply st = call(rig, host, "GET_STATUS");
  TEST_ASSERT_EQUAL_STRING("LOCKED", st.result()->get("state")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("LOCKED", call(rig, host, "LIST").error().c_str());
  bool locked_event = false;
  for (const V& ev : st.events) locked_event |= ev.get("ev")->s == "LOCKED";
  TEST_ASSERT_TRUE(locked_event);
  bool notice = false;
  for (const std::string& e : rig.display.events) notice |= e == "notice:Qulflandi";
  TEST_ASSERT_TRUE(notice);
  // qayta UNLOCK ishlaydi va taymer qaytadan boshlanadi
  TEST_ASSERT_TRUE(call(rig, host, "UNLOCK", [](CborWriter& w) { params_master(w, kMaster); }).ok());
  rig.clock.t += 100000;
  rig.dev->loop();
  TEST_ASSERT_EQUAL_STRING("UNLOCKED", call(rig, host, "GET_STATUS").result()->get("state")->s.c_str());
}

// ---- v1.2.0: maxfiy eslatma (protokol v0.8) ----
static std::string add_web_note(Rig& rig, Host& host, const char* site, const char* note, Reply* out = nullptr) {
  rig.press_after(700, Press::Short);
  std::string origin = std::string("https://") + site;
  Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(5);
    w.text("origin"); w.text(origin.c_str());
    w.text("site"); w.text(site);
    w.text("username"); w.text("ali");
    w.text("password"); w.text("pw-123456789");
    w.text("note"); w.text(note);
  });
  rig.button.events.clear();
  if (out) *out = r;
  return r.ok() ? r.result()->get("entry")->get("id")->s : "";
}
static Reply get_note(Rig& rig, Host& host, const std::string& id, Press press = Press::Short) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "GET_NOTE", [&](CborWriter& w) { w.map(1); w.text("id"); w.text(id.c_str()); });
  rig.button.events.clear();
  return r;
}
static Reply update_note(Rig& rig, Host& host, const std::string& id, const std::string& note) {
  rig.press_after(700, Press::Short);
  Reply r = call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) {
    w.map(2);
    w.text("id"); w.text(id.c_str());
    w.text("note"); w.text(note.c_str());
  });
  rig.button.events.clear();
  return r;
}

void test_note_add_hasnote_in_list_and_get_note_needs_confirm() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_web_note(rig, host, "example.com", "tiklash: 1111-2222");
  TEST_ASSERT_TRUE(!id.empty());
  std::string plain = add_web_pw(rig, host, "plain.com", "ali", "pw-123456789");
  Reply l = call(rig, host, "LIST");
  const auto& es = l.result()->get("entries")->a;
  TEST_ASSERT_EQUAL(2, es.size());
  TEST_ASSERT_NOT_NULL(es[0].get("hasNote"));
  TEST_ASSERT_NULL(es[1].get("hasNote"));
  TEST_ASSERT_NULL(es[0].get("note"));  // eslatma matni LIST'da hech qachon yo'q
  Reply r = get_note(rig, host, id);
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL_STRING("reveal", r.events[0].get("d")->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("example.com", r.events[0].get("d")->get("site")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("tiklash: 1111-2222", r.result()->get("note")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", get_note(rig, host, id, Press::Long).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", call(rig, host, "GET_NOTE", [&](CborWriter& w) {
    w.map(1); w.text("id"); w.text(id.c_str());
  }).error().c_str());
  // Eslatmasiz yozuv va noma'lum id: tasdiqsiz xato.
  Reply none = get_note(rig, host, plain);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", none.error().c_str());
  TEST_ASSERT_EQUAL(0, none.events.size());
  TEST_ASSERT_EQUAL_STRING("NOT_FOUND", get_note(rig, host, std::string(36, 'x')).error().c_str());
  // Autofill eslatmani bermaydi.
  rig.press_after(700, Press::Short);
  Reply c = call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
    w.map(2); w.text("id"); w.text(id.c_str()); w.text("origin"); w.text("https://example.com");
  });
  TEST_ASSERT_NULL(c.result()->get("note"));
}

void test_note_update_clear_limits_and_locked_untrusted() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_web_pw(rig, host, "example.com", "ali", "pw-123456789");
  Reply r = update_note(rig, host, id, "birinchi");  // faqat note: UPDATE_ENTRY uchun yetarli
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_NOT_NULL(r.result()->get("entry")->get("hasNote"));
  TEST_ASSERT_EQUAL_STRING("birinchi", get_note(rig, host, id).result()->get("note")->s.c_str());
  std::string max(kMaxNote, 'n'), big(kMaxNote + 1, 'n');
  TEST_ASSERT_TRUE(update_note(rig, host, id, max).ok());
  TEST_ASSERT_EQUAL_STRING(max.c_str(), get_note(rig, host, id).result()->get("note")->s.c_str());
  Reply bad = update_note(rig, host, id, big);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", bad.error().c_str());
  TEST_ASSERT_EQUAL(0, bad.events.size());
  Reply too_long_add;
  add_web_note(rig, host, "b.example.com", big.c_str(), &too_long_add);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", too_long_add.error().c_str());
  r = update_note(rig, host, id, "");  // o'chirish
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_NULL(r.result()->get("entry")->get("hasNote"));
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", get_note(rig, host, id).error().c_str());
  update_note(rig, host, id, "yana");
  call(rig, host, "LOCK");
  TEST_ASSERT_EQUAL_STRING("LOCKED", get_note(rig, host, id).error().c_str());
  Host other(2);
  connect(rig, other);
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", get_note(rig, other, id).error().c_str());
}

void test_note_survives_export_wipe_restore() {
  Rig a;
  Host ha(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(a, ha));
  std::string long_note(kMaxNote, 'z');
  add_web_note(a, ha, "example.com", long_note.c_str());
  add_web_pw(a, ha, "plain.com", "ali", "pw-123456789");
  std::string sec = add_secret(a, ha, "Wi-Fi", "home", "WifiSecretPw-456");
  update_note(a, ha, sec, "parol qog'ozda emas");
  Backup bk = do_export(a, ha);
  TEST_ASSERT_EQUAL(3, bk.count);
  for (const std::string& b : bk.blobs) {
    TEST_ASSERT_FALSE(contains(b, "parol qog'ozda"));  // blob shifrlangan
    TEST_ASSERT_TRUE(b.size() <= 2156);
  }
  Rig b;
  Host hb(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(b, hb));
  TEST_ASSERT_TRUE(restore_begin(b, hb, bk.salt, bk.iter, bk.count).ok());
  for (uint64_t i = 0; i < bk.count; i++)
    TEST_ASSERT_EQUAL_STRING("added", restore_entry(b, hb, i, bk.blobs[i]).result()->get("result")->s.c_str());
  Reply lb = call(b, hb, "LIST");
  const auto& eb = lb.result()->get("entries")->a;
  TEST_ASSERT_EQUAL(3, eb.size());
  TEST_ASSERT_NOT_NULL(eb[0].get("hasNote"));
  TEST_ASSERT_NULL(eb[1].get("hasNote"));
  TEST_ASSERT_NOT_NULL(eb[2].get("hasNote"));
  TEST_ASSERT_EQUAL_STRING(long_note.c_str(), get_note(b, hb, eb[0].get("id")->s).result()->get("note")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("parol qog'ozda emas", get_note(b, hb, eb[2].get("id")->s).result()->get("note")->s.c_str());
}

void test_restore_rejects_backup_record_with_unknown_sixth_key() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string salt(16, '\x09');
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, 100000, 1).ok());
  // 5 kalitli, lekin "t" o'rniga "n": majburiy kalit yo'q -> yaroqsiz (sessiya ochiq qoladi).
  uint8_t key[32];
  crypto::pbkdf2_sha256((const uint8_t*)kPass, strlen(kPass), (const uint8_t*)salt.data(), salt.size(), 100000, key, 32);
  uint8_t plain[200];
  CborWriter w(plain, sizeof plain);
  w.map(5);
  w.text("s"); w.text("a.uz"); w.text("u"); w.text("x"); w.text("p"); w.text("pw-12345678"); w.text("n"); w.text("q"); w.text("k"); w.uint(0);
  uint8_t aad[16] = {'K', 'A', 'L', 'I', 'T', 'B', 'K', '1', 0, 0, 0, 1, 0, 0, 0, 0};
  uint8_t out[300];
  size_t n = crypto::aead_encrypt(key, 0, aad, 16, plain, w.size(), out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 0, std::string((const char*)out, n)).error().c_str());
}

// --- v0.10: AUDIT_PASSWORDS va sozlanadigan generator ---
static Reply audit(Rig& rig, Host& host, int64_t cursor = -1) {
  return call(rig, host, "AUDIT_PASSWORDS", [&](CborWriter& w) {
    if (cursor < 0) { w.map(0); return; }
    w.map(1); w.text("cursor"); w.uint((uint64_t)cursor);
  });
}

void test_audit_passwords_returns_only_flags_and_ids() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  const std::string a = add_secret(rig, host, "A", nullptr, "k8#Vq2!mZp9@Lx4w");
  const std::string b = add_secret(rig, host, "B", nullptr, "k8#Vq2!mZp9@Lx4w");
  const std::string c = add_secret(rig, host, "C", nullptr, "12345678");
  add_secret(rig, host, "D", nullptr, "mXq7TzB2rW9nYc4H");
  rig.button.events.clear();
  Reply r = audit(rig, host);
  TEST_ASSERT_TRUE(r.ok());
  const V* res = r.result();
  TEST_ASSERT_EQUAL(4, res->get("total")->u);
  TEST_ASSERT_EQUAL(2, res->get("duplicates")->u);
  TEST_ASSERT_EQUAL(1, res->get("weak")->u);
  TEST_ASSERT_NULL(res->get("next"));
  TEST_ASSERT_EQUAL(3, res->get("items")->a.size());
  for (const V& it : res->get("items")->a) {
    TEST_ASSERT_EQUAL(3, it.m.size());  // faqat id + ikki bayroq: parol/xesh yo'q
    const std::string id = it.get("id")->s;
    if (id == a || id == b) TEST_ASSERT_TRUE(it.get("duplicate")->b && !it.get("weak")->b);
    else if (id == c) TEST_ASSERT_TRUE(!it.get("duplicate")->b && it.get("weak")->b);
    else TEST_FAIL_MESSAGE("unexpected flagged entry");
  }
  TEST_ASSERT_EQUAL(0, rig.button.events.size());  // tugma so'ralmaydi
}

void test_audit_passwords_pages_with_cursor() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  for (int i = 0; i < 70; i++) {  // 70 > kAuditPage (64): ikkinchi sahifa kerak
    char t[8];
    snprintf(t, sizeof t, "T%d", i);
    TEST_ASSERT_TRUE(add_secret(rig, host, t, nullptr, "12345678") != "");
  }
  Reply first = audit(rig, host);
  TEST_ASSERT_TRUE(first.ok());
  TEST_ASSERT_EQUAL(70, first.result()->get("total")->u);
  TEST_ASSERT_EQUAL(70, first.result()->get("weak")->u);
  TEST_ASSERT_EQUAL(64, first.result()->get("items")->a.size());
  const V* next = first.result()->get("next");
  TEST_ASSERT_NOT_NULL(next);
  Reply second = audit(rig, host, (int64_t)next->u);
  TEST_ASSERT_TRUE(second.ok());
  TEST_ASSERT_EQUAL(6, second.result()->get("items")->a.size());
  TEST_ASSERT_NULL(second.result()->get("next"));
}

void test_audit_passwords_locked_and_untrusted() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  call(rig, host, "LOCK");
  TEST_ASSERT_EQUAL_STRING("LOCKED", audit(rig, host).error().c_str());
  Rig rig2;
  Host stranger(2);
  TEST_ASSERT_TRUE(connect(rig2, stranger));
  TEST_ASSERT_EQUAL_STRING("NOT_TRUSTED", audit(rig2, stranger).error().c_str());
}

static Reply add_generated(Rig& rig, Host& host, const char* title, const std::function<void(CborWriter&)>& extra, int n_extra) {
  rig.press_after(700, Press::Short);
  Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(2 + n_extra);
    w.text("kind"); w.text("secret");
    w.text("title"); w.text(title);
    extra(w);
  });
  rig.button.events.clear();
  return r;
}

void test_add_entry_generator_options_over_the_wire() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  // PIN: faqat raqamlar, 6 uzunlik
  Reply pin = add_generated(rig, host, "PIN", [](CborWriter& w) {
    w.text("charset"); w.uint(4);
    w.text("generateLength"); w.uint(6);
  }, 2);
  TEST_ASSERT_TRUE(pin.ok());
  Reply got = reveal(rig, host, pin.result()->get("entry")->get("id")->s);
  const std::string pw = got.result()->get("password")->s;
  TEST_ASSERT_EQUAL(6, pw.size());
  TEST_ASSERT_TRUE(pw.find_first_not_of("0123456789") == std::string::npos);
  // Simvolsiz
  Reply ns = add_generated(rig, host, "NS", [](CborWriter& w) {
    w.text("charset"); w.uint(7);
    w.text("generateLength"); w.uint(30);
  }, 2);
  TEST_ASSERT_TRUE(ns.ok());
  const std::string nspw = reveal(rig, host, ns.result()->get("entry")->get("id")->s).result()->get("password")->s;
  TEST_ASSERT_EQUAL(30, nspw.size());
  TEST_ASSERT_TRUE(nspw.find_first_of("!@#$%^&*-_=+") == std::string::npos);
  // Passphrase
  Reply pp = add_generated(rig, host, "PP", [](CborWriter& w) { w.text("words"); w.uint(6); }, 1);
  TEST_ASSERT_TRUE(pp.ok());
  const std::string phrase = reveal(rig, host, pp.result()->get("entry")->get("id")->s).result()->get("password")->s;
  TEST_ASSERT_EQUAL(5, std::count(phrase.begin(), phrase.end(), '-'));
}

void test_add_entry_generator_invalid_combinations_are_rejected_without_confirm() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  auto bad = [&](const std::function<void(CborWriter&)>& f, int n) {
    rig.press_after(700, Press::Short);
    Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
      w.map(2 + n);
      w.text("kind"); w.text("secret");
      w.text("title"); w.text("X");
      f(w);
    });
    rig.button.events.clear();
    return r.error();
  };
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", bad([](CborWriter& w) { w.text("charset"); w.uint(0); }, 1).c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", bad([](CborWriter& w) { w.text("charset"); w.uint(16); }, 1).c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", bad([](CborWriter& w) { w.text("charset"); w.uint(4); w.text("generateLength"); w.uint(3); }, 2).c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", bad([](CborWriter& w) { w.text("generateLength"); w.uint(11); }, 1).c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", bad([](CborWriter& w) { w.text("words"); w.uint(3); }, 1).c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", bad([](CborWriter& w) { w.text("words"); w.uint(11); }, 1).c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", bad([](CborWriter& w) { w.text("words"); w.uint(5); w.text("charset"); w.uint(4); }, 2).c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", bad([](CborWriter& w) { w.text("words"); w.uint(5); w.text("generateLength"); w.uint(20); }, 2).c_str());
  TEST_ASSERT_EQUAL(0, call(rig, host, "LIST").result()->get("entries")->a.size());
}

void test_confirm_chirps_buzzer_every_period_until_timeout() {
  fake::FakeClock clock;
  fake::FakeLed led;
  fake::FakeBuzzer buzzer;
  fake::TimedButton button(clock);  // bosish yo'q: timeout
  const ConfirmResult r = confirm_wait(button, clock, led, nullptr, &buzzer);
  TEST_ASSERT_TRUE(r == ConfirmResult::Timeout);
  TEST_ASSERT_EQUAL(2 * (kConfirmTimeoutMs / kChirpPeriodMs), buzzer.chirps);
  TEST_ASSERT_EQUAL(0, buzzer.rejects);
  TEST_ASSERT_FALSE(buzzer.on);
}

void test_confirm_press_stops_buzzer() {
  fake::FakeClock clock;
  fake::FakeLed led;
  fake::FakeBuzzer buzzer;
  fake::TimedButton button(clock);
  button.events.push_back({1500, Press::Short});
  const ConfirmResult r = confirm_wait(button, clock, led, nullptr, &buzzer);
  TEST_ASSERT_TRUE(r == ConfirmResult::Accept);
  TEST_ASSERT_EQUAL(4, buzzer.chirps);  // 0 va 1000 ms dagi juftliklar
  TEST_ASSERT_EQUAL(0, buzzer.rejects);
  TEST_ASSERT_FALSE(buzzer.on);
}

void test_confirm_long_press_plays_reject_sound() {
  fake::FakeClock clock;
  fake::FakeLed led;
  fake::FakeBuzzer buzzer;
  fake::TimedButton button(clock);
  button.events.push_back({1500, Press::Long});
  const ConfirmResult r = confirm_wait(button, clock, led, nullptr, &buzzer);
  TEST_ASSERT_TRUE(r == ConfirmResult::Reject);
  TEST_ASSERT_EQUAL(1, buzzer.rejects);
  TEST_ASSERT_FALSE(buzzer.on);
}

// ---- v0.12: yozuv bo'yicha autofill tasdig'ini o'chirish (fillConfirm, "unconfirm") ----

/// Web ADD_ENTRY (login "ali", parol "pw") + fillConfirm.
static Reply add_with_fill_confirm(Rig& rig, Host& host, const char* site, bool fill_confirm, Press press = Press::Short) {
  const std::string origin = std::string("https://") + site;
  rig.press_after(700, press);
  Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(5);
    w.text("origin"); w.text(origin.c_str());
    w.text("site"); w.text(site);
    w.text("username"); w.text("ali");
    w.text("password"); w.text("pw");
    w.text("fillConfirm"); w.boolean(fill_confirm);
  });
  rig.button.events.clear();
  return r;
}

/// UPDATE_ENTRY {id, fillConfirm} + ixtiyoriy bitta matn maydoni.
static Reply update_fill_confirm(Rig& rig, Host& host, const std::string& id, bool fill_confirm, Press press = Press::Short,
                                 const char* key = nullptr, const char* value = nullptr) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) {
    w.map(key ? 3 : 2);
    w.text("id"); w.text(id.c_str());
    w.text("fillConfirm"); w.boolean(fill_confirm);
    if (key) { w.text(key); w.text(value); }
  });
  rig.button.events.clear();
  return r;
}

static bool shown(const Rig& rig, const char* event) {
  return std::find(rig.display.events.begin(), rig.display.events.end(), event) != rig.display.events.end();
}

/// Meta'da fillConfirm faqat o'chirilgan bo'lsa va faqat false (bool) sifatida.
static void assert_meta_confirm_off(const V* meta) {
  TEST_ASSERT_NOT_NULL(meta);
  const V* f = meta->get("fillConfirm");
  TEST_ASSERT_NOT_NULL(f);
  TEST_ASSERT_EQUAL(V::B, f->t);
  TEST_ASSERT_FALSE(f->b);
}

static void assert_confirm_pending(const Reply& r, const char* action, const char* site, const char* user) {
  TEST_ASSERT_EQUAL(2, r.events.size());
  TEST_ASSERT_EQUAL_STRING("CONFIRM_PENDING", r.events[0].get("ev")->s.c_str());
  const V* d = r.events[0].get("d");
  TEST_ASSERT_EQUAL_STRING(action, d->get("action")->s.c_str());
  TEST_ASSERT_EQUAL_STRING(site, d->get("site")->s.c_str());
  TEST_ASSERT_EQUAL_STRING(user, d->get("username")->s.c_str());
}

void test_meta_carries_fill_confirm_only_when_off() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  const std::string plain = add_entry(rig, host, "https://a.com", "a.com", "ali");
  Reply on = add_with_fill_confirm(rig, host, "b.com", true);
  TEST_ASSERT_TRUE(on.ok());
  assert_confirm_pending(on, "save", "b.com", "ali");
  TEST_ASSERT_NULL(on.result()->get("entry")->get("fillConfirm"));
  Reply off = add_with_fill_confirm(rig, host, "c.com", false);
  TEST_ASSERT_TRUE(off.ok());
  assert_meta_confirm_off(off.result()->get("entry"));
  std::vector<V> all = list_all(rig, host);
  TEST_ASSERT_EQUAL(3, all.size());
  TEST_ASSERT_NULL(all[0].get("fillConfirm"));
  TEST_ASSERT_NULL(all[1].get("fillConfirm"));
  assert_meta_confirm_off(&all[2]);
}

void test_add_with_confirm_off_asks_unconfirm() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  rig.display.events.clear();
  Reply no = add_with_fill_confirm(rig, host, "example.com", false, Press::Long);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", no.error().c_str());
  assert_confirm_pending(no, "unconfirm", "example.com", "ali");
  TEST_ASSERT_TRUE(shown(rig, "ask:unconfirm|example.com|ali|"));
  TEST_ASSERT_EQUAL(0, list_all(rig, host).size());
  Reply late = add_with_fill_confirm(rig, host, "example.com", false, Press::None);
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", late.error().c_str());
  TEST_ASSERT_EQUAL(0, list_all(rig, host).size());
  Reply yes = add_with_fill_confirm(rig, host, "example.com", false);
  TEST_ASSERT_TRUE(yes.ok());
  assert_confirm_pending(yes, "unconfirm", "example.com", "ali");
  assert_meta_confirm_off(yes.result()->get("entry"));
  // sir: autofill yo'q, tasdiq ham so'ralmaydi
  Reply secret = call(rig, host, "ADD_ENTRY", [](CborWriter& w) {
    w.map(4); w.text("kind"); w.text("secret"); w.text("title"); w.text("S"); w.text("password"); w.text("pw");
    w.text("fillConfirm"); w.boolean(false);
  });
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", secret.error().c_str());
  TEST_ASSERT_EQUAL(0, secret.events.size());
  TEST_ASSERT_EQUAL(1, list_all(rig, host).size());
}

void test_update_disable_asks_unconfirm_with_stored_login() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  const std::string id = add_entry(rig, host, "https://example.com", "example.com", "ali");
  Reply before = get_cred(rig, host, id);
  rig.button.events.clear();
  TEST_ASSERT_TRUE(before.ok());
  const std::string password = before.result()->get("password")->s;
  // birga boshqa o'zgarish: tasdiqsiz rad (ekranda boshqa yozuvdek ko'rsatib bo'lmaydi)
  for (const char* key : {"username", "title", "password", "note"}) {
    Reply r = update_fill_confirm(rig, host, id, false, Press::Short, key, "evil");
    TEST_ASSERT_EQUAL_STRING_MESSAGE("INVALID_STATE", r.error().c_str(), key);
    TEST_ASSERT_EQUAL_MESSAGE(0, r.events.size(), key);
  }
  Reply seed = call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) {
    const uint8_t s[20] = {1};
    w.map(3); w.text("id"); w.text(id.c_str()); w.text("fillConfirm"); w.boolean(false); w.text("totp"); w.bytes(s, sizeof s);
  });
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", seed.error().c_str());
  TEST_ASSERT_EQUAL(0, seed.events.size());
  std::vector<V> all = list_all(rig, host);
  TEST_ASSERT_EQUAL_STRING("ali", all[0].get("username")->s.c_str());
  TEST_ASSERT_NULL(all[0].get("title"));
  TEST_ASSERT_NULL(all[0].get("hasNote"));
  TEST_ASSERT_NULL(all[0].get("hasTotp"));
  TEST_ASSERT_NULL(all[0].get("fillConfirm"));
  Reply after = get_cred(rig, host, id);  // rad etilgan "password" tahriri parolni ham o'zgartirmagan
  rig.button.events.clear();
  TEST_ASSERT_TRUE(after.ok());
  TEST_ASSERT_EQUAL_STRING(password.c_str(), after.result()->get("password")->s.c_str());
  // rad / timeout: o'zgarmaydi
  rig.display.events.clear();
  Reply no = update_fill_confirm(rig, host, id, false, Press::Long);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", no.error().c_str());
  assert_confirm_pending(no, "unconfirm", "example.com", "ali");
  TEST_ASSERT_TRUE(shown(rig, "ask:unconfirm|example.com|ali|"));
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", update_fill_confirm(rig, host, id, false, Press::None).error().c_str());
  TEST_ASSERT_NULL(list_all(rig, host)[0].get("fillConfirm"));
  // qisqa bosish: o'chadi
  Reply yes = update_fill_confirm(rig, host, id, false);
  TEST_ASSERT_TRUE(yes.ok());
  assert_confirm_pending(yes, "unconfirm", "example.com", "ali");
  assert_meta_confirm_off(yes.result()->get("entry"));
  assert_meta_confirm_off(&list_all(rig, host)[0]);
}

void test_update_secret_refuses_fill_confirm_off() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  const std::string id = add_secret(rig, host, "Srv", "root", "rootpw");
  TEST_ASSERT_FALSE(id.empty());
  rig.display.events.clear();
  Reply off = update_fill_confirm(rig, host, id, false);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", off.error().c_str());
  TEST_ASSERT_EQUAL(0, off.events.size());  // tasdiq ekrani ham chiqmaydi
  for (const std::string& ev : rig.display.events) TEST_ASSERT_TRUE_MESSAGE(ev.rfind("ask:", 0) != 0, ev.c_str());
  std::vector<V> all = list_all(rig, host);
  TEST_ASSERT_EQUAL(1, all.size());
  TEST_ASSERT_NULL(all[0].get("fillConfirm"));
  Reply rv = reveal(rig, host, id);
  TEST_ASSERT_EQUAL_STRING("rootpw", rv.result()->get("password")->s.c_str());
}

void test_update_reenable_and_title_edit_use_plain_update() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  Reply a = add_with_fill_confirm(rig, host, "example.com", false);
  TEST_ASSERT_TRUE(a.ok());
  const std::string id = a.result()->get("entry")->get("id")->s;
  // fillConfirm ko'rsatilmagan tahrir: sozlama saqlanadi
  Reply t = update_entry(rig, host, id, "Work", nullptr, nullptr);
  TEST_ASSERT_TRUE(t.ok());
  assert_confirm_pending(t, "update", "example.com", "ali");
  assert_meta_confirm_off(t.result()->get("entry"));
  // allaqachon o'chiq yozuvga fillConfirm:false + tahrir: yangi o'chirish emas
  Reply same = update_fill_confirm(rig, host, id, false, Press::Short, "username", "vali");
  TEST_ASSERT_TRUE(same.ok());
  assert_confirm_pending(same, "update", "example.com", "vali");
  assert_meta_confirm_off(same.result()->get("entry"));
  // qayta yoqish (yolg'iz): oddiy "update"
  Reply back = update_fill_confirm(rig, host, id, true);
  TEST_ASSERT_TRUE(back.ok());
  assert_confirm_pending(back, "update", "example.com", "vali");
  TEST_ASSERT_NULL(back.result()->get("entry")->get("fillConfirm"));
  TEST_ASSERT_NULL(list_all(rig, host)[0].get("fillConfirm"));
  // yoqiq yozuvda fillConfirm:true boshqa tahrir bilan ham oddiy "update"
  Reply both = update_fill_confirm(rig, host, id, true, Press::Short, "title", "Home");
  TEST_ASSERT_TRUE(both.ok());
  assert_confirm_pending(both, "update", "example.com", "vali");
  TEST_ASSERT_NULL(both.result()->get("entry")->get("fillConfirm"));
}

void test_import_session_rejects_fill_confirm_off() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  TEST_ASSERT_TRUE(import_begin(rig, host, 2).ok());
  Reply off = add_with_fill_confirm(rig, host, "example.com", false, Press::None);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", off.error().c_str());
  TEST_ASSERT_EQUAL(0, off.events.size());
  TEST_ASSERT_EQUAL(0, list_all(rig, host).size());
  // sessiya soni sarflanmagan: yana aynan 2 ta tugmasiz yozuv (fillConfirm:true ham mumkin)
  Reply on = add_with_fill_confirm(rig, host, "a.com", true, Press::None);
  TEST_ASSERT_TRUE(on.ok());
  TEST_ASSERT_EQUAL(0, on.events.size());
  TEST_ASSERT_TRUE(quick_add(rig, host, 1).ok());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", quick_add(rig, host, 2).error().c_str());
  std::vector<V> all = list_all(rig, host);
  TEST_ASSERT_EQUAL(2, all.size());
  for (const V& e : all) TEST_ASSERT_NULL(e.get("fillConfirm"));
}

void test_list_page_fits_with_all_flags() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  // eng katta meta: site(30) + username(66) + title(64) = kMetaBudget, eslatma, TOTP, belgi, 9 baytli updatedAt
  const std::string user(kMetaBudget - 30 - kMaxTitle, 'u'), title(kMaxTitle, 't'), note(kMaxNote, 'n');
  const uint8_t seed[totp::kMaxSeed] = {7};
  for (int i = 0; i < (int)kListPage; i++) {
    std::string site = "s" + std::to_string(i);
    site += std::string(26 - site.size(), 'x') + ".com";
    const std::string origin = "https://" + site;
    rig.press_after(700, Press::Short);
    Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
      w.map(9); w.text("origin"); w.text(origin.c_str()); w.text("site"); w.text(site.c_str());
      w.text("username"); w.text(user.c_str()); w.text("title"); w.text(title.c_str());
      w.text("password"); w.text("pw"); w.text("note"); w.text(note.c_str());
      w.text("totp"); w.bytes(seed, sizeof seed); w.text("fillConfirm"); w.boolean(false);
      w.text("now"); w.uint(0x100000000ULL + i);
    });
    TEST_ASSERT_EQUAL_STRING("", r.error().c_str());
    rig.button.events.clear();
  }
  Reply l = call(rig, host, "LIST");
  TEST_ASSERT_TRUE(l.ok());
  TEST_ASSERT_NULL(l.result()->get("next"));
  const std::vector<V>& es = l.result()->get("entries")->a;
  TEST_ASSERT_EQUAL(kListPage, es.size());
  for (const V& e : es) {
    TEST_ASSERT_NOT_NULL(e.get("hasNote"));
    TEST_ASSERT_NOT_NULL(e.get("hasTotp"));
    assert_meta_confirm_off(&e);
  }
}

// ---- TOTP seed tugma tasdig'idan omon qoladi ----
// So'rovdagi seed ct_ ichida turadi, CONFIRM_PENDING/CONFIRM_DONE esa shu buferni qayta ishlatadi. CBOR kalit tartibi
// erkin: testlarda "totp" birinchi keladi, ya'ni hodisalar bosib ketadigan joyda.

static const uint64_t kTotpNow = 1700000010ULL;

/// GET_TOTP (qisqa bosish) kodi aynan `seed` uchun kutilgan kod ekanini tekshiradi.
static void assert_totp_matches(Rig& rig, Host& host, const std::string& id, const std::string& seed) {
  rig.press_after(700, Press::Short);
  Reply r = call(rig, host, "GET_TOTP", [&](CborWriter& w) {
    w.map(2); w.text("id"); w.text(id.c_str()); w.text("now"); w.uint(kTotpNow);
  });
  rig.button.events.clear();
  TEST_ASSERT_EQUAL_STRING("", r.error().c_str());
  char want[totp::kDigits + 1];
  uint32_t valid_for = 0;
  totp::code((const uint8_t*)seed.data(), seed.size(), kTotpNow, want, &valid_for);
  TEST_ASSERT_EQUAL_STRING(want, r.result()->get("code")->s.c_str());
}

/// Web ADD_ENTRY (login "ali", parol "pw") + seed; fill_confirm=false bo'lsa "fillConfirm": false ham yuboriladi.
static Reply add_with_seed(Rig& rig, Host& host, const std::string& seed, bool fill_confirm = true) {
  rig.press_after(700, Press::Short);
  Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(fill_confirm ? 5 : 6);
    w.text("totp"); w.bytes((const uint8_t*)seed.data(), seed.size());
    w.text("origin"); w.text("https://example.com");
    w.text("site"); w.text("example.com");
    w.text("username"); w.text("ali");
    w.text("password"); w.text("pw");
    if (!fill_confirm) { w.text("fillConfirm"); w.boolean(false); }
  });
  rig.button.events.clear();
  return r;
}

static Reply update_seed(Rig& rig, Host& host, const std::string& id, const std::string& seed, Press press = Press::Short) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) {
    w.map(2);
    w.text("totp"); w.bytes((const uint8_t*)seed.data(), seed.size());
    w.text("id"); w.text(id.c_str());
  });
  rig.button.events.clear();
  return r;
}

void test_add_totp_seed_survives_button_confirm() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  const std::string seed = "12345678901234567890";
  Reply a = add_with_seed(rig, host, seed);
  TEST_ASSERT_TRUE(a.ok());
  assert_confirm_pending(a, "save", "example.com", "ali");
  assert_totp_matches(rig, host, a.result()->get("entry")->get("id")->s, seed);
}

void test_add_unconfirm_totp_seed_survives_button_confirm() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  const std::string seed(totp::kMaxSeed, 'S');  // eng uzun seed
  Reply a = add_with_seed(rig, host, seed, false);
  TEST_ASSERT_TRUE(a.ok());
  assert_confirm_pending(a, "unconfirm", "example.com", "ali");
  assert_totp_matches(rig, host, a.result()->get("entry")->get("id")->s, seed);
}

void test_update_totp_seed_survives_button_confirm() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  const std::string id = add_entry(rig, host, "https://example.com", "example.com", "ali");
  const std::string seed = "ABCDEFGHIJ0123456789";
  Reply u = update_seed(rig, host, id, seed);
  TEST_ASSERT_TRUE(u.ok());
  assert_confirm_pending(u, "update", "example.com", "ali");
  assert_totp_matches(rig, host, id, seed);
  // rad / timeout: eski seed qoladi
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", update_seed(rig, host, id, "zzzzzzzzzzzz", Press::Long).error().c_str());
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", update_seed(rig, host, id, "yyyyyyyyyyyy", Press::None).error().c_str());
  assert_totp_matches(rig, host, id, seed);
  // bo'sh bytes = o'chirish
  Reply del = update_seed(rig, host, id, std::string());
  TEST_ASSERT_TRUE(del.ok());
  TEST_ASSERT_NULL(del.result()->get("entry")->get("hasTotp"));
}

void test_oversized_totp_seed_is_rejected_without_confirm() {
  Rig rig;
  Host host(1);
  paired_and_unlocked(rig, host);
  const std::string id = add_entry(rig, host, "https://example.com", "example.com", "ali");
  for (size_t n : {totp::kMaxSeed + 1, (size_t)2000}) {
    const std::string seed(n, 'x');
    Reply a = add_with_seed(rig, host, seed);
    TEST_ASSERT_EQUAL_STRING("INVALID_STATE", a.error().c_str());
    TEST_ASSERT_EQUAL(0, a.events.size());
    Reply u = update_seed(rig, host, id, seed);
    TEST_ASSERT_EQUAL_STRING("INVALID_STATE", u.error().c_str());
    TEST_ASSERT_EQUAL(0, u.events.size());
  }
  std::vector<V> all = list_all(rig, host);
  TEST_ASSERT_EQUAL(1, all.size());
  TEST_ASSERT_NULL(all[0].get("hasTotp"));
}

// ---- v0.12: tugmasiz fill va qurilmadagi signal ----

/// GET_CREDENTIAL {id, origin, purpose?}. purpose = nullptr: yuborilmaydi. press = None: tugma bosilmaydi.
static Reply fill_request(Rig& rig, Host& host, const std::string& id, const char* purpose = "fill",
                          Press press = Press::None, const char* origin = "https://example.com") {
  if (press != Press::None) rig.press_after(700, press);
  Reply r = call(rig, host, "GET_CREDENTIAL", [&](CborWriter& w) {
    w.map(2 + (purpose ? 1 : 0));
    w.text("id"); w.text(id.c_str());
    w.text("origin"); w.text(origin);
    if (purpose) { w.text("purpose"); w.text(purpose); }
  });
  rig.button.events.clear();
  return r;
}

/// Ochiq vault + tasdig'i o'chirilgan "example.com" yozuvi (login "ali", parol "pw"). Muvaffaqiyatsiz = "".
static std::string setup_silent_entry(Rig& rig, Host& host) {
  if (!paired_and_unlocked(rig, host)) return "";
  Reply a = add_with_fill_confirm(rig, host, "example.com", false);
  return a.ok() ? a.result()->get("entry")->get("id")->s : "";
}

static void assert_credential(const Reply& r) {
  TEST_ASSERT_EQUAL_STRING("", r.error().c_str());
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_EQUAL_STRING("ali", r.result()->get("username")->s.c_str());
  TEST_ASSERT_EQUAL_STRING("pw", r.result()->get("password")->s.c_str());
}

static void assert_silent(const Reply& r) {
  assert_credential(r);
  TEST_ASSERT_EQUAL(0, r.events.size());  // CONFIRM_PENDING ham, CONFIRM_DONE ham yo'q
}

/// Tugma so'raldi ("fill") va bosilmagani uchun parol berilmadi.
static void assert_asks_button(const Reply& r) {
  assert_confirm_pending(r, "fill", "example.com", "ali");
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", r.error().c_str());
  TEST_ASSERT_NULL(r.result());
}

/// Tugmasiz javob umuman bo'lmagan: signal ham yo'q.
static void assert_refused(const Reply& r, const char* error) {
  TEST_ASSERT_EQUAL_STRING(error, r.error().c_str());
  TEST_ASSERT_EQUAL(0, r.events.size());
  TEST_ASSERT_NULL(r.result());
}

void test_silent_fill_returns_credential_without_confirm_and_signals() {
  Rig rig;
  Host host(1);
  fake::FakeBuzzer buzzer;
  const std::string id = setup_silent_entry(rig, host);
  rig.dev->set_buzzer(&buzzer);
  const int toggles = rig.led.toggles;
  Reply r = fill_request(rig, host, id, "fill", Press::None, "https://login.example.com");
  assert_silent(r);
  TEST_ASSERT_EQUAL_STRING("autofill:example.com|ali", rig.display.events.back().c_str());
  TEST_ASSERT_EQUAL(1, buzzer.silent_chirps);
  TEST_ASSERT_EQUAL(0, buzzer.chirps);  // tasdiq kutish chiyillashi yo'q
  TEST_ASSERT_EQUAL(toggles + 2, rig.led.toggles);  // bir marta yondi va o'chdi
  TEST_ASSERT_FALSE(rig.led.on);
}

void test_silent_fill_replies_before_the_signal() {
  struct ProbeBuzzer : fake::FakeBuzzer {
    Rig* rig = nullptr;
    size_t sent = 0;
    bool led_on = false;
    void chirp() override {
      fake::FakeBuzzer::chirp();
      sent = rig->link.from_device.size();
      led_on = rig->led.on;
    }
  };
  Rig rig;
  Host host(1);
  ProbeBuzzer buzzer;
  buzzer.rig = &rig;
  const std::string id = setup_silent_entry(rig, host);
  rig.dev->set_buzzer(&buzzer);
  assert_silent(fill_request(rig, host, id));
  TEST_ASSERT_EQUAL(1, buzzer.silent_chirps);
  TEST_ASSERT_TRUE(buzzer.sent > 0);  // javob chiyillashdan oldin yuborilgan
  TEST_ASSERT_TRUE(buzzer.led_on);    // LED chiyillash davomida yoniq
}

void test_silent_fill_works_without_buzzer_and_display() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  // Buzzer yo'q: LED baribir ko'rinadigan muddat yonadi.
  const int toggles = rig.led.toggles;
  const uint32_t before = rig.clock.t;
  assert_silent(fill_request(rig, host, id));
  TEST_ASSERT_EQUAL(toggles + 2, rig.led.toggles);
  TEST_ASSERT_FALSE(rig.led.on);
  TEST_ASSERT_EQUAL_UINT32(before + kChirpMs, rig.clock.t);
  // Ekran ham yo'q.
  rig.clock.t += 3000;
  rig.dev->set_display(nullptr);
  assert_silent(fill_request(rig, host, id));
  TEST_ASSERT_FALSE(rig.led.on);
}

void test_default_display_autofill_shows_site_notice() {
  struct PlainDisplay : Display {
    std::string last;
    void idle() override {}
    void ask(const char*, const char*, const char*, const char*) override {}
    void notice(const char* t) override { last = t; }
  } d;
  static_cast<Display&>(d).autofill("example.com", "ali");
  TEST_ASSERT_EQUAL_STRING("example.com", d.last.c_str());
}

void test_silent_fill_requires_every_condition() {
  Rig rig;
  Host host(1);
  fake::FakeBuzzer buzzer;
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  rig.dev->set_buzzer(&buzzer);
  // belgi yoqiq (tasdiq so'raladi): ochiq fillConfirm:true va maydonsiz (eski extension) yozuv
  Reply on = add_with_fill_confirm(rig, host, "example.com", true);
  TEST_ASSERT_TRUE(on.ok());
  const std::string id_on = on.result()->get("entry")->get("id")->s;
  assert_asks_button(fill_request(rig, host, id_on));
  const std::string id_old = add_entry(rig, host, "https://example.com", "example.com", "ali");
  Reply old = fill_request(rig, host, id_old, "fill", Press::Short);
  TEST_ASSERT_TRUE(old.ok());
  assert_confirm_pending(old, "fill", "example.com", "ali");

  Reply off = add_with_fill_confirm(rig, host, "example.com", false);
  TEST_ASSERT_TRUE(off.ok());
  const std::string id = off.result()->get("entry")->get("id")->s;
  // purpose yo'q yoki aynan "fill" emas
  const char* purposes[] = {nullptr, "reveal", "", "Fill", "fill ", "fil", "autofill"};
  for (const char* purpose : purposes) assert_asks_button(fill_request(rig, host, id, purpose));
  // tugma yo'li o'zgarmagan: qisqa bosish parol beradi, uzoq bosish rad etadi
  Reply yes = fill_request(rig, host, id, nullptr, Press::Short);
  assert_credential(yes);
  assert_confirm_pending(yes, "fill", "example.com", "ali");
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", fill_request(rig, host, id, "reveal", Press::Long).error().c_str());
  // domen mos emas / origin yo'q
  assert_refused(fill_request(rig, host, id, "fill", Press::None, "https://notexample.com"), "ORIGIN_MISMATCH");
  assert_refused(fill_request(rig, host, id, "fill", Press::None, ""), "ORIGIN_MISMATCH");
  assert_refused(call(rig, host, "GET_CREDENTIAL",
                      [&](CborWriter& w) { w.map(2); w.text("id"); w.text(id.c_str()); w.text("purpose"); w.text("fill"); }),
                 "ORIGIN_MISMATCH");
  // qulflangan
  TEST_ASSERT_TRUE(call(rig, host, "LOCK").ok());
  assert_refused(fill_request(rig, host, id), "LOCKED");
  TEST_ASSERT_TRUE(call(rig, host, "UNLOCK", [](CborWriter& w) { params_master(w, kMaster); }).ok());
  // ishonchsiz host (vault ochiq)
  Host stranger(2);
  TEST_ASSERT_TRUE(connect(rig, stranger));
  assert_refused(fill_request(rig, stranger, id), "NOT_TRUSTED");

  TEST_ASSERT_EQUAL(0, buzzer.silent_chirps);
  for (const std::string& e : rig.display.events) TEST_ASSERT_TRUE(e.rfind("autofill:", 0) != 0);
  // barcha shartlar bajarilsa: tugmasiz (yuqoridagi rad etishlar oraliqni band qilmagan)
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  assert_silent(fill_request(rig, again, id));
  TEST_ASSERT_EQUAL(1, buzzer.silent_chirps);
}

void test_second_silent_fill_within_3s_asks_button() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  assert_silent(fill_request(rig, host, id));
  uint32_t t0 = rig.clock.t;
  // darhol ikkinchisi: tugma bilan
  Reply second = fill_request(rig, host, id, "fill", Press::Short);
  assert_credential(second);
  assert_confirm_pending(second, "fill", "example.com", "ali");
  // 3 s oldingi TUGMASIZ fill'dan hisoblanadi (tugmali fill uni surmaydi)
  rig.clock.t = t0 + kSilentFillGapMs;
  assert_silent(fill_request(rig, host, id));
  t0 = rig.clock.t;
  // qayta ulanish va lock/unlock oraliqni nolga tushirmaydi
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_TRUE(call(rig, again, "LOCK").ok());
  TEST_ASSERT_TRUE(call(rig, again, "UNLOCK", [](CborWriter& w) { params_master(w, kMaster); }).ok());
  rig.clock.t = t0 + kSilentFillGapMs - 1;
  assert_asks_button(fill_request(rig, again, id));
  assert_silent(fill_request(rig, again, id));  // tasdiq timeout'i 10 s: oraliq o'tgan
}

void test_silent_fill_gap_survives_clock_wraparound() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  rig.clock.t = 0xFFFFFF00u;
  assert_silent(fill_request(rig, host, id));
  const uint32_t t0 = rig.clock.t;
  rig.clock.t = t0 + 1000;  // 0 dan o'tib ketadi
  TEST_ASSERT_TRUE(rig.clock.t < t0);
  assert_asks_button(fill_request(rig, host, id));
  rig.clock.t = t0 + kSilentFillGapMs + kConfirmTimeoutMs;
  assert_silent(fill_request(rig, host, id));
}

void test_silent_notice_clears_after_3s() {
  Rig rig;
  Host host(1);
  fake::FakeBuzzer buzzer;
  const std::string id = setup_silent_entry(rig, host);  // ADD tasdig'ining 1.5 s lik xabari hali turibdi
  rig.dev->set_buzzer(&buzzer);
  assert_silent(fill_request(rig, host, id));
  const uint32_t t0 = rig.clock.t;
  const size_t shown_events = rig.display.events.size();
  for (uint32_t at : {1600u, 2999u}) {  // eski xabar taymeri signalni erta o'chirmaydi
    rig.clock.t = t0 + at;
    rig.dev->loop();
    TEST_ASSERT_EQUAL(shown_events, rig.display.events.size());
  }
  rig.clock.t = t0 + kSilentNoticeMs;
  rig.dev->loop();
  TEST_ASSERT_EQUAL(shown_events + 1, rig.display.events.size());
  TEST_ASSERT_EQUAL_STRING("idle", rig.display.events.back().c_str());
}

void test_pair_verify_screen_outlives_silent_notice() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  assert_silent(fill_request(rig, host, id));
  Host stranger(2);
  TEST_ASSERT_TRUE(connect(rig, stranger));
  send(rig, stranger, "PAIR_HOST");
  rig.clock.t += kSilentNoticeMs + 1;
  rig.dev->loop();
  TEST_ASSERT_EQUAL_STRING(("ask:pairverify|||" + stranger.sas).c_str(), rig.display.events.back().c_str());
}

void test_purpose_fill_does_not_relax_other_commands() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  const std::string seed = "12345678901234567890";
  rig.press_after(700, Press::Short);
  TEST_ASSERT_TRUE(call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) {
    w.map(3);
    w.text("id"); w.text(id.c_str());
    w.text("note"); w.text("n");
    w.text("totp"); w.bytes((const uint8_t*)seed.data(), seed.size());
  }).ok());
  rig.button.events.clear();
  for (const char* cmd : {"GET_TOTP", "GET_NOTE", "DELETE_ENTRY", "UPDATE_ENTRY"}) {
    Reply r = call(rig, host, cmd, [&](CborWriter& w) {
      w.map(5);
      w.text("id"); w.text(id.c_str());
      w.text("origin"); w.text("https://example.com");
      w.text("purpose"); w.text("fill");
      w.text("now"); w.uint(kTotpNow);
      w.text("title"); w.text("t");
    });
    TEST_ASSERT_EQUAL_STRING_MESSAGE("TIMEOUT", r.error().c_str(), cmd);
    TEST_ASSERT_EQUAL_MESSAGE(2, r.events.size(), cmd);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("CONFIRM_PENDING", r.events[0].get("ev")->s.c_str(), cmd);
  }
}

// Signal ekrani: tugmasiz hodisalar uni 3 s tugamasdan o'chira olmaydi (faqat boshqa buyruqning tasdiq ekrani).

static const char* kSilentScreen = "autofill:example.com|ali";

/// t0 = tugmasiz fill vaqti. Ekranda hozir signal turibdi, t0 + 2999 ms gacha qoladi, t0 + 3000 da idle.
static void assert_signal_lasts_until_window_end(Rig& rig, uint32_t t0) {
  TEST_ASSERT_EQUAL_STRING(kSilentScreen, rig.display.events.back().c_str());
  rig.clock.t = t0 + kSilentNoticeMs - 1;
  rig.dev->loop();
  TEST_ASSERT_EQUAL_STRING(kSilentScreen, rig.display.events.back().c_str());
  rig.clock.t = t0 + kSilentNoticeMs;
  rig.dev->loop();
  TEST_ASSERT_EQUAL_STRING("idle", rig.display.events.back().c_str());
}

void test_signal_returns_after_pairing_is_dropped_by_reconnect() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  assert_silent(fill_request(rig, host, id));
  const uint32_t t0 = rig.clock.t;
  Host stranger(2);
  TEST_ASSERT_TRUE(connect(rig, stranger));
  send(rig, stranger, "PAIR_HOST");
  TEST_ASSERT_EQUAL_STRING(("ask:pairverify|||" + stranger.sas).c_str(), rig.display.events.back().c_str());
  rig.clock.t = t0 + 1000;
  Host again(3);
  TEST_ASSERT_TRUE(connect(rig, again));
  assert_signal_lasts_until_window_end(rig, t0);
}

void test_signal_survives_pair_verify_mismatch() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  assert_silent(fill_request(rig, host, id));
  const uint32_t t0 = rig.clock.t;
  rig.clock.t = t0 + 2000;  // kechki xabar ham oynaning qolgan qismini yopib qo'ymaydi
  Host stranger(2);
  TEST_ASSERT_TRUE(connect(rig, stranger));
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", pair_host(rig, stranger, false).error().c_str());
  TEST_ASSERT_FALSE(shown(rig, "notice:Rad etildi"));
  assert_signal_lasts_until_window_end(rig, t0);
}

void test_signal_survives_import_end() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  TEST_ASSERT_TRUE(import_begin(rig, host, 3).ok());
  assert_silent(fill_request(rig, host, id));
  const uint32_t t0 = rig.clock.t;
  rig.clock.t = t0 + 100;
  TEST_ASSERT_TRUE(import_end(rig, host).ok());
  assert_signal_lasts_until_window_end(rig, t0);
}

void test_signal_survives_last_import_add() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  TEST_ASSERT_TRUE(import_begin(rig, host, 1).ok());
  assert_silent(fill_request(rig, host, id));
  const uint32_t t0 = rig.clock.t;
  TEST_ASSERT_TRUE(quick_add(rig, host, 1).ok());  // sessiya tugaydi
  TEST_ASSERT_FALSE(shown(rig, "notice:Import tugadi"));
  assert_signal_lasts_until_window_end(rig, t0);
}

void test_signal_survives_lock_and_import_expiry() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  // LOCK import sessiyasini yopadi
  TEST_ASSERT_TRUE(import_begin(rig, host, 3).ok());
  assert_silent(fill_request(rig, host, id));
  uint32_t t0 = rig.clock.t;
  TEST_ASSERT_TRUE(call(rig, host, "LOCK").ok());
  assert_signal_lasts_until_window_end(rig, t0);
  // sessiya muddati oyna ichida tugaydi
  TEST_ASSERT_TRUE(call(rig, host, "UNLOCK", [](CborWriter& w) { params_master(w, kMaster); }).ok());
  TEST_ASSERT_TRUE(import_begin(rig, host, 3).ok());
  rig.clock.t += 119000;
  assert_silent(fill_request(rig, host, id));
  t0 = rig.clock.t;
  rig.clock.t = t0 + 1500;
  rig.dev->loop();  // import muddati tugadi
  assert_signal_lasts_until_window_end(rig, t0);
  Reply late = quick_add(rig, host, 2);  // sessiya yopiq: tugma so'raladi
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", late.error().c_str());
}

void test_signal_survives_export_end() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  TEST_ASSERT_TRUE(export_begin(rig, host).ok());
  assert_silent(fill_request(rig, host, id));
  const uint32_t t0 = rig.clock.t;
  TEST_ASSERT_TRUE(export_end(rig, host).ok());
  TEST_ASSERT_FALSE(shown(rig, "notice:Zaxira tayyor"));
  assert_signal_lasts_until_window_end(rig, t0);
}

void test_signal_survives_restore_completion_and_restore_end() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  const std::string salt(16, 's');
  // oxirgi RESTORE_ENTRY sessiyani tugatadi ("Tiklandi")
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, 100000, 1).ok());
  assert_silent(fill_request(rig, host, id));
  uint32_t t0 = rig.clock.t;
  TEST_ASSERT_TRUE(restore_entry(rig, host, 0, craft_blob(kPass, salt, 100000, 1, 0, "r.com", "u", "pw", "", 0)).ok());
  TEST_ASSERT_FALSE(shown(rig, "notice:Tiklandi"));
  assert_signal_lasts_until_window_end(rig, t0);
  // RESTORE_END
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, 100000, 2).ok());
  assert_silent(fill_request(rig, host, id));
  t0 = rig.clock.t;
  TEST_ASSERT_TRUE(restore_end(rig, host).ok());
  assert_signal_lasts_until_window_end(rig, t0);
}

// ---- v0.12: zaxira va tiklash tasdiq belgisini saqlaydi ("c": 0) ----

/// Eng katta web yozuv: meta byudjeti to'liq, eng uzun parol, eslatma va TOTP seed. Muvaffaqiyatsiz = "".
static std::string add_max_entry(Rig& rig, Host& host, const std::string& user, bool fill_confirm) {
  const std::string title(kMaxTitle, 't'), pass(kMaxPassword, 'p'), note(kMaxNote, 'n'), seed(totp::kMaxSeed, 'S');
  TEST_ASSERT_EQUAL(kMetaBudget, strlen("example.com") + user.size() + title.size());
  rig.press_after(700, Press::Short);
  Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(fill_confirm ? 7 : 8);
    w.text("origin"); w.text("https://example.com");
    w.text("site"); w.text("example.com");
    w.text("username"); w.text(user.c_str());
    w.text("title"); w.text(title.c_str());
    w.text("password"); w.text(pass.c_str());
    w.text("note"); w.text(note.c_str());
    w.text("totp"); w.bytes((const uint8_t*)seed.data(), seed.size());
    if (!fill_confirm) { w.text("fillConfirm"); w.boolean(false); }
  });
  rig.button.events.clear();
  return r.ok() ? r.result()->get("entry")->get("id")->s : "";
}

void test_backup_record_has_c_only_when_confirm_off() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  TEST_ASSERT_FALSE(add_web_pw(rig, host, "on.com", "ali", "pw-123456789").empty());
  TEST_ASSERT_TRUE(add_with_fill_confirm(rig, host, "off.com", false).ok());
  TEST_ASSERT_FALSE(add_secret(rig, host, "Wi-Fi", "home", "WifiSecretPw-456").empty());
  Backup bk = do_export(rig, host);
  TEST_ASSERT_EQUAL(3, bk.blobs.size());
  for (uint32_t i = 0; i < 3; i++) {
    const V rec = open_blob(kPass, bk.salt, bk.iter, 3, i, bk.blobs[i]);
    const V* c = rec.get("c");
    if (i == 1) {
      TEST_ASSERT_EQUAL_STRING("off.com", rec.get("s")->s.c_str());
      TEST_ASSERT_EQUAL(6, rec.m.size());
      TEST_ASSERT_NOT_NULL(c);
      TEST_ASSERT_EQUAL(V::U, c->t);
      TEST_ASSERT_EQUAL_UINT64(0, c->u);
    } else {
      TEST_ASSERT_EQUAL(5, rec.m.size());  // belgisiz yozuv formati o'zgarmagan
      TEST_ASSERT_NULL(c);
    }
  }
}

void test_roundtrip_preserves_fill_confirm() {
  const std::string user_off(kMetaBudget - 11 - kMaxTitle, 'a'), user_on(kMetaBudget - 11 - kMaxTitle, 'b');
  const std::string seed(totp::kMaxSeed, 'S'), pass(kMaxPassword, 'p'), note(kMaxNote, 'n');
  Rig a;
  Host ha(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(a, ha));
  TEST_ASSERT_FALSE(add_max_entry(a, ha, user_off, false).empty());
  TEST_ASSERT_FALSE(add_max_entry(a, ha, user_on, true).empty());
  TEST_ASSERT_TRUE(add_with_fill_confirm(a, ha, "short.com", false).ok());  // eslatma va TOTP'siz belgili yozuv
  Backup bk = do_export(a, ha);
  TEST_ASSERT_EQUAL(3, bk.blobs.size());
  const V biggest = open_blob(kPass, bk.salt, bk.iter, 3, 0, bk.blobs[0]);
  TEST_ASSERT_EQUAL(8, biggest.m.size());  // s,u,p,t,k,n,o,c

  Rig b;
  Host hb(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(b, hb));
  TEST_ASSERT_TRUE(restore_begin(b, hb, bk.salt, bk.iter, bk.count).ok());
  for (uint64_t i = 0; i < bk.count; i++) {
    Reply r = restore_entry(b, hb, i, bk.blobs[i]);
    TEST_ASSERT_EQUAL_STRING("", r.error().c_str());
    TEST_ASSERT_EQUAL_STRING("added", r.result()->get("result")->s.c_str());
  }
  std::vector<V> all = list_all(b, hb);
  TEST_ASSERT_EQUAL(3, all.size());
  assert_meta_confirm_off(&all[0]);
  TEST_ASSERT_NULL(all[1].get("fillConfirm"));
  assert_meta_confirm_off(&all[2]);
  // eslatma va TOTP butun
  for (int i = 0; i < 2; i++) {
    const std::string id = all[i].get("id")->s;
    TEST_ASSERT_EQUAL_STRING(note.c_str(), get_note(b, hb, id).result()->get("note")->s.c_str());
    assert_totp_matches(b, hb, id, seed);
  }
  // xulq: belgili yozuv tugmasiz beriladi, belgisiz yozuv tugma so'raydi
  Reply off = fill_request(b, hb, all[0].get("id")->s);
  TEST_ASSERT_TRUE(off.ok());
  TEST_ASSERT_EQUAL(0, off.events.size());
  TEST_ASSERT_EQUAL_STRING(pass.c_str(), off.result()->get("password")->s.c_str());
  b.clock.t += 3000;
  Reply on = fill_request(b, hb, all[1].get("id")->s);
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", on.error().c_str());
  TEST_ASSERT_NULL(on.result());
  // tiklangan qurilmadan qayta eksport: belgi yana saqlanadi
  Backup again = do_export(b, hb);
  TEST_ASSERT_EQUAL(3, again.blobs.size());
  TEST_ASSERT_NOT_NULL(open_blob(kPass, again.salt, again.iter, 3, 0, again.blobs[0]).get("c"));
  TEST_ASSERT_NULL(open_blob(kPass, again.salt, again.iter, 3, 1, again.blobs[1]).get("c"));
}

void test_restore_confirm_flag_rules() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  TEST_ASSERT_FALSE(add_web_pw(rig, host, "have.com", "ali", "pw-123456789").empty());
  TEST_ASSERT_FALSE(add_secret(rig, host, "Wi-Fi", "home", "WifiSecretPw-456").empty());
  const std::string salt(16, '\x0c');
  TEST_ASSERT_TRUE(restore_begin(rig, host, salt, 100000, 3).ok());
  // maxfiy yozuv + "c": yangi bo'lsa ham, mavjudining takrori bo'lsa ham rad
  const std::string fresh = craft_blob(kPass, salt, 100000, 3, 0, "", "", "pw", "Server", 1, 0);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 0, fresh).error().c_str());
  const std::string dup_secret = craft_blob(kPass, salt, 100000, 3, 0, "", "home", "pw", "Wi-Fi", 1, 0);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 0, dup_secret).error().c_str());
  // "c" faqat 0
  const std::string one = craft_blob(kPass, salt, 100000, 3, 0, "new.com", "ali", "pw", "", 0, 1);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", restore_entry(rig, host, 0, one).error().c_str());
  TEST_ASSERT_EQUAL(2, list_all(rig, host).size());
  // sessiya ochiq, indeks sarflanmagan
  const std::string good = craft_blob(kPass, salt, 100000, 3, 0, "new.com", "ali", "pw", "", 0, 0);
  TEST_ASSERT_EQUAL_STRING("added", restore_entry(rig, host, 0, good).result()->get("result")->s.c_str());
  // mavjud yozuv o'zgarmaydi: tiklash uning tasdig'ini o'chirmaydi
  const std::string dup = craft_blob(kPass, salt, 100000, 3, 1, "have.com", "ali", "pw", "", 0, 0);
  TEST_ASSERT_EQUAL_STRING("duplicate", restore_entry(rig, host, 1, dup).result()->get("result")->s.c_str());
  // "c" siz (eski zaxira) yozuv oldingi belgili yozuvdan keyin ham tasdiqli
  const std::string old = craft_blob(kPass, salt, 100000, 3, 2, "old.com", "ali", "pw", "", 0);
  TEST_ASSERT_EQUAL_STRING("added", restore_entry(rig, host, 2, old).result()->get("result")->s.c_str());
  std::vector<V> all = list_all(rig, host);
  TEST_ASSERT_EQUAL(4, all.size());
  int off = 0;
  for (const V& e : all) {
    if (e.get("site")->s == "new.com") { off++; assert_meta_confirm_off(&e); }
    else TEST_ASSERT_NULL(e.get("fillConfirm"));
  }
  TEST_ASSERT_EQUAL(1, off);
}

void test_signal_returns_after_another_confirm_screen() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  assert_silent(fill_request(rig, host, id));
  const uint32_t t0 = rig.clock.t;
  rig.press_after(600, Press::Long);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", call(rig, host, "DELETE_ENTRY", [&](CborWriter& w) {
    w.map(1); w.text("id"); w.text(id.c_str());
  }).error().c_str());
  // tasdiq ekrani va uning natija xabari signalni almashtiradi
  TEST_ASSERT_EQUAL_STRING("notice:Rad etildi", rig.display.events.back().c_str());
  rig.clock.t += 1500;  // natija xabari tugadi, oyna hali ochiq
  TEST_ASSERT_TRUE(rig.clock.t < t0 + kSilentNoticeMs);
  rig.dev->loop();
  assert_signal_lasts_until_window_end(rig, t0);
}

void test_signal_does_not_return_after_window() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  TEST_ASSERT_TRUE(import_begin(rig, host, 3).ok());
  assert_silent(fill_request(rig, host, id));
  rig.clock.t += kSilentNoticeMs;  // loop() hali ishlamagan: so'rov oynadan keyin keladi
  TEST_ASSERT_TRUE(import_end(rig, host).ok());
  TEST_ASSERT_EQUAL_STRING("idle", rig.display.events.back().c_str());
  Host stranger(2);
  TEST_ASSERT_TRUE(connect(rig, stranger));
  pair_host(rig, stranger, false);
  TEST_ASSERT_EQUAL_STRING("notice:Rad etildi", rig.display.events.back().c_str());  // odatdagi xabarlar qaytadi
}

void test_factory_reset_forgets_the_signal() {
  Rig rig;
  Host host(1);
  const std::string id = setup_silent_entry(rig, host);
  assert_silent(fill_request(rig, host, id));
  TEST_ASSERT_TRUE(call(rig, host, "LOCK").ok());
  std::string last;
  for (int i = 0; i < 10; i++) last = unlock_with(rig, host, "wrong wrong wrong").error();
  TEST_ASSERT_EQUAL_STRING("WIPED", last.c_str());
  const size_t before = rig.display.events.size();
  Host stranger(2);
  TEST_ASSERT_TRUE(connect(rig, stranger));
  pair_host(rig, stranger, false);  // oyna vaqti hali tugamagan
  TEST_ASSERT_EQUAL_STRING("notice:Rad etildi", rig.display.events.back().c_str());
  for (size_t i = before; i < rig.display.events.size(); i++)
    TEST_ASSERT_TRUE(rig.display.events[i].rfind("autofill:", 0) != 0);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_confirm_chirps_buzzer_every_period_until_timeout);
  RUN_TEST(test_confirm_press_stops_buzzer);
  RUN_TEST(test_confirm_long_press_plays_reject_sound);
  RUN_TEST(test_handshake_succeeds_and_sas_matches_device_log);
  RUN_TEST(test_display_shows_pair_code_then_notice_then_idle);
  RUN_TEST(test_display_shows_reject_and_timeout);
  RUN_TEST(test_frames_before_handshake_are_ignored);
  RUN_TEST(test_wrong_protocol_version_closes_the_session);
  RUN_TEST(test_unknown_host_gets_status_but_everything_else_is_not_trusted);
  RUN_TEST(test_pair_host_match_true_emits_verify_then_button_confirm);
  RUN_TEST(test_fifth_host_evicts_the_oldest);
  RUN_TEST(test_pair_host_defers_reply_and_emits_verify_event);
  RUN_TEST(test_pair_verify_true_waits_for_button_and_replies_in_order);
  RUN_TEST(test_pair_button_long_press_rejects_and_does_not_pin);
  RUN_TEST(test_pair_button_timeout_does_not_pin);
  RUN_TEST(test_pair_press_inside_guard_is_ignored);
  RUN_TEST(test_pair_verify_false_rejects_and_does_not_pin);
  RUN_TEST(test_button_presses_during_verify_do_not_pin_or_matter);
  RUN_TEST(test_verify_timeout_after_30s);
  RUN_TEST(test_late_pair_verify_in_same_loop_as_expiry_is_invalid_state);
  RUN_TEST(test_pair_verify_without_pending_is_invalid_state);
  RUN_TEST(test_second_pair_verify_is_invalid_state);
  RUN_TEST(test_other_commands_busy_during_verify);
  RUN_TEST(test_trusted_host_pair_host_replies_immediately);
  RUN_TEST(test_reset_conn_clears_pair_pending);
  RUN_TEST(test_pending_pair_never_pins_a_different_host);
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
  RUN_TEST(test_export_begin_confirm_info_and_blobs_are_opaque);
  RUN_TEST(test_export_blob_matches_contract_and_passphrase_not_persisted);
  RUN_TEST(test_restore_accepts_independently_crafted_blobs);
  RUN_TEST(test_note_add_hasnote_in_list_and_get_note_needs_confirm);
  RUN_TEST(test_note_update_clear_limits_and_locked_untrusted);
  RUN_TEST(test_note_survives_export_wipe_restore);
  RUN_TEST(test_restore_rejects_backup_record_with_unknown_sixth_key);
  RUN_TEST(test_export_errors_before_confirm_have_no_events);
  RUN_TEST(test_export_reject_timeout_open_no_session_and_each_begin_needs_button);
  RUN_TEST(test_export_get_validation_and_end_idempotent);
  RUN_TEST(test_export_session_blocks_mutations_with_busy);
  RUN_TEST(test_export_session_ends_on_timeout_lock_and_reset);
  RUN_TEST(test_roundtrip_export_wipe_restore_identical_incl_secret);
  RUN_TEST(test_restore_wrong_passphrase_ends_session_and_spares_attempt_counter);
  RUN_TEST(test_restore_detects_swap_replay_wrong_count_and_tampering);
  RUN_TEST(test_restore_begin_validation_has_no_confirm);
  RUN_TEST(test_restore_entry_validation_keeps_session);
  RUN_TEST(test_restore_skips_duplicates_and_reports_counts);
  RUN_TEST(test_restore_respects_entry_limit_and_duplicates_do_not_consume_capacity);
  RUN_TEST(test_restore_session_ends_on_timeout_lock_reset_wipe_and_end);
  RUN_TEST(test_restore_session_does_not_relax_other_commands);
  RUN_TEST(test_max_blob_size_fits_frame);
  RUN_TEST(test_list_is_paginated_and_cursor_walks_all_entries);
  RUN_TEST(test_full_capacity_list_fits_frames_with_worst_case_metadata);
  RUN_TEST(test_now_param_sets_updated_at_on_add_update_and_restore);
  RUN_TEST(test_device_auto_locks_after_inactivity_and_notifies_host);
  RUN_TEST(test_audit_passwords_returns_only_flags_and_ids);
  RUN_TEST(test_audit_passwords_pages_with_cursor);
  RUN_TEST(test_audit_passwords_locked_and_untrusted);
  RUN_TEST(test_add_entry_generator_options_over_the_wire);
  RUN_TEST(test_add_entry_generator_invalid_combinations_are_rejected_without_confirm);
  RUN_TEST(test_meta_carries_fill_confirm_only_when_off);
  RUN_TEST(test_add_with_confirm_off_asks_unconfirm);
  RUN_TEST(test_update_disable_asks_unconfirm_with_stored_login);
  RUN_TEST(test_update_secret_refuses_fill_confirm_off);
  RUN_TEST(test_update_reenable_and_title_edit_use_plain_update);
  RUN_TEST(test_import_session_rejects_fill_confirm_off);
  RUN_TEST(test_list_page_fits_with_all_flags);
  RUN_TEST(test_add_totp_seed_survives_button_confirm);
  RUN_TEST(test_add_unconfirm_totp_seed_survives_button_confirm);
  RUN_TEST(test_update_totp_seed_survives_button_confirm);
  RUN_TEST(test_oversized_totp_seed_is_rejected_without_confirm);
  RUN_TEST(test_silent_fill_returns_credential_without_confirm_and_signals);
  RUN_TEST(test_silent_fill_replies_before_the_signal);
  RUN_TEST(test_silent_fill_works_without_buzzer_and_display);
  RUN_TEST(test_default_display_autofill_shows_site_notice);
  RUN_TEST(test_silent_fill_requires_every_condition);
  RUN_TEST(test_second_silent_fill_within_3s_asks_button);
  RUN_TEST(test_silent_fill_gap_survives_clock_wraparound);
  RUN_TEST(test_silent_notice_clears_after_3s);
  RUN_TEST(test_pair_verify_screen_outlives_silent_notice);
  RUN_TEST(test_purpose_fill_does_not_relax_other_commands);
  RUN_TEST(test_signal_returns_after_pairing_is_dropped_by_reconnect);
  RUN_TEST(test_signal_survives_pair_verify_mismatch);
  RUN_TEST(test_signal_survives_import_end);
  RUN_TEST(test_signal_survives_last_import_add);
  RUN_TEST(test_signal_survives_lock_and_import_expiry);
  RUN_TEST(test_signal_survives_export_end);
  RUN_TEST(test_signal_survives_restore_completion_and_restore_end);
  RUN_TEST(test_signal_returns_after_another_confirm_screen);
  RUN_TEST(test_signal_does_not_return_after_window);
  RUN_TEST(test_factory_reset_forgets_the_signal);
  RUN_TEST(test_backup_record_has_c_only_when_confirm_off);
  RUN_TEST(test_roundtrip_preserves_fill_confirm);
  RUN_TEST(test_restore_confirm_flag_rules);
  return UNITY_END();
}
