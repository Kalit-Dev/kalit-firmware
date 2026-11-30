#include <unity.h>
#include "../support/test_host.h"
#include "factory_gesture.h"

using namespace testhost;

static const char* kMaster = "correct horse battery";

// ---- Harakat (sof mantiq) ----

/// Gesture'ga `ms` davomida har 10 ms da bir xil holat beradi; ishga tushgan marta sonini qaytaradi.
struct Drive {
  FactoryGesture g;
  uint32_t t = 0;
  int fired = 0;
  void run(bool down, uint32_t ms) {
    for (uint32_t i = 0; i < ms; i += 10) {
      t += 10;
      if (g.update(down, t)) fired++;
    }
  }
  void idle(uint32_t ms = 200) { run(false, ms); }
  void click(uint32_t ms = 150) { run(true, ms); }
};

void test_click_then_five_second_hold_fires_once() {
  Drive d;
  d.idle();
  d.click();
  d.idle(300);
  d.run(true, 4900);
  TEST_ASSERT_EQUAL(0, d.fired);
  d.run(true, 200);
  TEST_ASSERT_EQUAL(1, d.fired);
  d.run(true, 20000);  // ushlab turish qayta ishga tushirmaydi
  TEST_ASSERT_EQUAL(1, d.fired);
}

void test_hold_without_click_does_not_fire() {
  Drive d;
  d.idle();
  d.run(true, 15000);
  TEST_ASSERT_EQUAL(0, d.fired);
}

void test_button_held_from_start_does_not_count_as_click() {
  Drive d;
  d.run(true, 300);  // yoqilganda bosilgan edi
  d.idle(300);
  d.run(true, 6000);
  TEST_ASSERT_EQUAL(0, d.fired);
}

void test_hold_released_early_does_not_fire() {
  Drive d;
  d.idle();
  d.click();
  d.idle(300);
  d.run(true, 4800);
  d.idle(100);
  d.run(true, 1000);
  TEST_ASSERT_EQUAL(0, d.fired);
}

void test_gap_longer_than_one_second_breaks_the_sequence() {
  Drive d;
  d.idle();
  d.click();
  d.idle(1200);
  d.run(true, 6000);
  TEST_ASSERT_EQUAL(0, d.fired);
}

void test_long_first_press_is_not_a_click() {
  Drive d;
  d.idle();
  d.run(true, 1200);
  d.idle(300);
  d.run(true, 6000);
  TEST_ASSERT_EQUAL(0, d.fired);
}

void test_extra_clicks_before_the_hold_are_allowed() {
  Drive d;
  d.idle();
  d.click();
  d.idle(300);
  d.click();
  d.idle(300);
  d.run(true, 5200);
  TEST_ASSERT_EQUAL(1, d.fired);
}

void test_contact_bounce_during_hold_is_ignored() {
  Drive d;
  d.idle();
  d.click();
  d.idle(300);
  d.run(true, 2000);
  d.run(false, 10);
  d.run(true, 3200);
  TEST_ASSERT_EQUAL(1, d.fired);
}

void test_noise_spike_is_not_a_click() {
  Drive d;
  d.idle();
  d.run(true, 10);
  d.idle(300);
  d.run(true, 6000);
  TEST_ASSERT_EQUAL(0, d.fired);
}

void test_sampling_gap_restarts_the_sequence() {
  Drive d;
  d.idle();
  d.click();
  d.idle(300);
  d.run(true, 1000);
  d.t += 4000;  // qurilma band edi: tugma orada qo'yib yuborilgan bo'lishi mumkin
  d.run(true, 1000);
  TEST_ASSERT_EQUAL(0, d.fired);
}

// ---- Tasdiq oynasi ----

struct Confirm {
  fake::FakeClock clock;
  fake::TimedButton button{clock};
  fake::FakeLed led;
  fake::FakeBuzzer buzzer;
  ConfirmResult run() { return factory_confirm_wait(button, clock, led, nullptr, &buzzer); }
};

void test_confirm_accepts_a_three_second_hold_after_release() {
  Confirm c;
  c.button.holds = {{0, 300}, {1000, 4200}};
  TEST_ASSERT_TRUE(c.run() == ConfirmResult::Accept);
  TEST_ASSERT_TRUE(c.clock.t >= 4000 && c.clock.t < 4200);
  TEST_ASSERT_FALSE(c.led.on);
  TEST_ASSERT_FALSE(c.buzzer.on);
}

void test_confirm_rejects_a_short_press() {
  Confirm c;
  c.button.holds = {{1000, 1150}};
  TEST_ASSERT_TRUE(c.run() == ConfirmResult::Reject);
  TEST_ASSERT_EQUAL(1, c.buzzer.rejects);
}

void test_confirm_rejects_a_hold_released_before_three_seconds() {
  Confirm c;
  c.button.holds = {{1000, 3800}};
  TEST_ASSERT_TRUE(c.run() == ConfirmResult::Reject);
}

void test_confirm_times_out_after_ten_seconds() {
  Confirm c;
  TEST_ASSERT_TRUE(c.run() == ConfirmResult::Timeout);
  TEST_ASSERT_TRUE(c.clock.t >= 10000 && c.clock.t < 10100);
}

void test_confirm_never_accepts_a_button_that_was_not_released() {
  Confirm c;
  c.button.holds = {{0, 60000}};  // harakatdagi ushlash davom etmoqda / tugma yopishib qolgan
  TEST_ASSERT_TRUE(c.run() == ConfirmResult::Timeout);
}

void test_confirm_ignores_a_press_started_during_the_guard() {
  Confirm c;
  c.button.holds = {{100, 4000}};  // oyna ochilgan zahoti bosilgan
  TEST_ASSERT_TRUE(c.run() == ConfirmResult::Timeout);
}

void test_confirm_does_not_accept_a_hold_cut_by_the_timeout() {
  Confirm c;
  c.button.holds = {{8000, 20000}};
  TEST_ASSERT_TRUE(c.run() == ConfirmResult::Timeout);
}

// ---- Qurilma ----

static void params_master(CborWriter& w, const char* pw) {
  w.map(1);
  w.text("masterPassword"); w.text(pw);
}

static bool paired_and_unlocked(Rig& rig, Host& host) {
  if (!connect(rig, host) || !pair_host(rig, host).ok()) return false;
  return call(rig, host, "ONBOARD", [](CborWriter& w) { params_master(w, kMaster); }).ok();
}

static void run_for(Rig& rig, uint32_t ms) {
  for (uint32_t i = 0; i < ms; i += 10) {
    rig.clock.t += 10;
    rig.dev->loop();
  }
}

/// Qisqa bosish + 5 s ushlash; answer: oyna ochilgandan keyingi bosish davomiyligi (0 = hech narsa).
static void do_gesture(Rig& rig, uint32_t answer_ms) {
  const uint32_t t = rig.clock.t;
  rig.button.holds = {{t + 100, t + 250}, {t + 500, t + 5800}};
  if (answer_ms) rig.button.holds.push_back({t + 6500, t + 6500 + answer_ms});
  run_for(rig, 6000);
}

static bool saw(const Rig& rig, const char* event) {
  for (const auto& e : rig.display.events)
    if (e == event) return true;
  return false;
}

static std::string state_of(Rig& rig, Host& host) {
  Reply st = call(rig, host, "GET_STATUS");
  return st.ok() ? st.result()->get("state")->s : "";
}

void test_accepted_gesture_wipes_everything() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  const std::vector<uint8_t> old_priv = rig.store.data["dkey"];
  rig.drain();
  do_gesture(rig, 3300);
  TEST_ASSERT_TRUE(saw(rig, "ask:factory|||"));
  TEST_ASSERT_TRUE(saw(rig, "notice:Tozalandi"));
  TEST_ASSERT_EQUAL(1, rig.store.purges);
  TEST_ASSERT_EQUAL(1, rig.store.data.size());  // faqat yangi qurilma kaliti
  TEST_ASSERT_TRUE(rig.store.data["dkey"] != old_priv);
  rig.drain();  // eski sessiyaga yuborilgan CLOSED
  Host again(1);
  TEST_ASSERT_TRUE(connect(rig, again));
  TEST_ASSERT_EQUAL_STRING("FACTORY", state_of(rig, again).c_str());
  TEST_ASSERT_FALSE(call(rig, again, "GET_STATUS").result()->get("hostTrusted")->b);
}

void test_wipe_closes_the_open_session() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  rig.drain();
  do_gesture(rig, 3300);
  const std::vector<V> sent = open_all(host, rig.drain());
  TEST_ASSERT_EQUAL(1, sent.size());
  TEST_ASSERT_EQUAL_STRING("CLOSED", sent[0].get("ev")->s.c_str());
  // eski sessiyada endi hech narsaga javob berilmaydi
  TEST_ASSERT_EQUAL(0, rig.exchange(host.request("GET_STATUS", [](CborWriter& w) { w.map(0); })).size());
}

void test_gesture_works_while_locked_and_without_any_host() {
  Rig rig;
  {
    Host host(1);
    TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
    call(rig, host, "LOCK");
  }
  rig.boot();  // kompyuter yo'q
  do_gesture(rig, 3300);
  TEST_ASSERT_EQUAL(1, rig.store.data.size());
}

void test_rejected_gesture_keeps_everything() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  const auto before = rig.store.data;
  do_gesture(rig, 150);
  TEST_ASSERT_TRUE(saw(rig, "notice:Rad etildi"));
  TEST_ASSERT_TRUE(rig.store.data == before);
  TEST_ASSERT_EQUAL(0, rig.store.purges);
  TEST_ASSERT_EQUAL_STRING("UNLOCKED", state_of(rig, host).c_str());  // orqaga: sessiya davom etadi
  run_for(rig, 2000);
  TEST_ASSERT_EQUAL_STRING("idle", rig.display.events.back().c_str());
}

void test_ignored_prompt_keeps_everything() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  const auto before = rig.store.data;
  do_gesture(rig, 0);
  TEST_ASSERT_TRUE(saw(rig, "notice:Vaqt tugadi"));
  TEST_ASSERT_TRUE(rig.store.data == before);
  TEST_ASSERT_EQUAL_STRING("UNLOCKED", state_of(rig, host).c_str());
}

void test_failed_physical_erase_is_reported() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  rig.store.fail_purge = true;
  do_gesture(rig, 3300);
  TEST_ASSERT_TRUE(saw(rig, "notice:Tozalashda xato"));
  TEST_ASSERT_FALSE(saw(rig, "notice:Tozalandi"));
}

void test_gesture_cancels_a_pending_pairing() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(connect(rig, host));
  call(rig, host, "PAIR_HOST");
  do_gesture(rig, 150);
  bool rejected = false;
  for (const V& v : open_all(host, rig.drain())) {
    const V* e = v.get("e");
    if (e && e->s == "USER_REJECTED") rejected = true;
  }
  TEST_ASSERT_TRUE(rejected);
  TEST_ASSERT_TRUE(saw(rig, "ask:factory|||"));
}

void test_ten_bad_passwords_also_erase_physically() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  call(rig, host, "LOCK");
  for (int i = 0; i < 10; i++)
    call(rig, host, "UNLOCK", [](CborWriter& w) { params_master(w, "wrong wrong wrong"); });
  TEST_ASSERT_EQUAL(1, rig.store.purges);
}

void test_long_press_during_a_confirm_is_not_part_of_the_gesture() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  run_for(rig, 200);
  // tasdiq ichida qisqa bosish (qabul), keyin darrov uzoq ushlash: birinchi bosish tasdiqqa tegishli
  const uint32_t t = rig.clock.t;
  rig.button.holds = {{t + 600, t + 750}, {t + 900, t + 9000}};
  rig.press_after(750, Press::Short);
  call(rig, host, "ADD_ENTRY", [](CborWriter& w) {
    w.map(4);
    w.text("origin"); w.text("https://example.com");
    w.text("site"); w.text("example.com");
    w.text("username"); w.text("ali");
    w.text("generateLength"); w.uint(20);
  });
  run_for(rig, 9000);
  TEST_ASSERT_FALSE(saw(rig, "ask:factory|||"));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_click_then_five_second_hold_fires_once);
  RUN_TEST(test_hold_without_click_does_not_fire);
  RUN_TEST(test_button_held_from_start_does_not_count_as_click);
  RUN_TEST(test_hold_released_early_does_not_fire);
  RUN_TEST(test_gap_longer_than_one_second_breaks_the_sequence);
  RUN_TEST(test_long_first_press_is_not_a_click);
  RUN_TEST(test_extra_clicks_before_the_hold_are_allowed);
  RUN_TEST(test_contact_bounce_during_hold_is_ignored);
  RUN_TEST(test_noise_spike_is_not_a_click);
  RUN_TEST(test_sampling_gap_restarts_the_sequence);
  RUN_TEST(test_confirm_accepts_a_three_second_hold_after_release);
  RUN_TEST(test_confirm_rejects_a_short_press);
  RUN_TEST(test_confirm_rejects_a_hold_released_before_three_seconds);
  RUN_TEST(test_confirm_times_out_after_ten_seconds);
  RUN_TEST(test_confirm_never_accepts_a_button_that_was_not_released);
  RUN_TEST(test_confirm_ignores_a_press_started_during_the_guard);
  RUN_TEST(test_confirm_does_not_accept_a_hold_cut_by_the_timeout);
  RUN_TEST(test_accepted_gesture_wipes_everything);
  RUN_TEST(test_wipe_closes_the_open_session);
  RUN_TEST(test_gesture_works_while_locked_and_without_any_host);
  RUN_TEST(test_rejected_gesture_keeps_everything);
  RUN_TEST(test_ignored_prompt_keeps_everything);
  RUN_TEST(test_failed_physical_erase_is_reported);
  RUN_TEST(test_gesture_cancels_a_pending_pairing);
  RUN_TEST(test_ten_bad_passwords_also_erase_physically);
  RUN_TEST(test_long_press_during_a_confirm_is_not_part_of_the_gesture);
  return UNITY_END();
}
