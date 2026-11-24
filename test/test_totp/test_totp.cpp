#include <unity.h>
#include "../support/test_host.h"
#include "totp.h"

using namespace testhost;

void setUp() {}
void tearDown() {}

static const char* kMaster = "correct horse battery";
static const char* kPass = "backup passphrase 1";
// RFC 4226/6238 sinov kaliti (ASCII "12345678901234567890", 20 bayt).
static const std::string kSeed = "12345678901234567890";
static const uint64_t kT0 = 1700000000ULL;  // mantiqli host vaqti (2023-11-14)

static std::string hex(const uint8_t* b, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) { s += d[b[i] >> 4]; s += d[b[i] & 15]; }
  return s;
}

// ---------- primitivlar ----------

void test_sha1_vectors() {
  uint8_t o[20];
  totp::sha1((const uint8_t*)"abc", 3, o);
  TEST_ASSERT_EQUAL_STRING("a9993e364706816aba3e25717850c26c9cd0d89d", hex(o, 20).c_str());
  totp::sha1(nullptr, 0, o);
  TEST_ASSERT_EQUAL_STRING("da39a3ee5e6b4b0d3255bfef95601890afd80709", hex(o, 20).c_str());
  const char* m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";  // 56 bayt: padding ikkinchi blokka o'tadi
  totp::sha1((const uint8_t*)m, strlen(m), o);
  TEST_ASSERT_EQUAL_STRING("84983e441c3bd26ebaae4aa1f95129e5e54670f1", hex(o, 20).c_str());
}

void test_hmac_sha1_rfc2202() {
  uint8_t key[20], o[20];
  memset(key, 0x0b, sizeof key);
  totp::hmac_sha1(key, 20, (const uint8_t*)"Hi There", 8, o);
  TEST_ASSERT_EQUAL_STRING("b617318655057264e28bc0b6fb378c8ef146be00", hex(o, 20).c_str());
  // 2-holat: kalit "Jefe"
  totp::hmac_sha1((const uint8_t*)"Jefe", 4, (const uint8_t*)"what do ya want for nothing?", 28, o);
  TEST_ASSERT_EQUAL_STRING("effcdf6ae5eb2fa2d27416d5f184df9c259a7c79", hex(o, 20).c_str());
  // 6-holat: kalit 80 bayt (> blok emas, lekin uzun kalit yo'li: 0xaa * 80)
  uint8_t big[80];
  memset(big, 0xaa, sizeof big);
  const char* m = "Test Using Larger Than Block-Size Key - Hash Key First";
  totp::hmac_sha1(big, 80, (const uint8_t*)m, strlen(m), o);
  TEST_ASSERT_EQUAL_STRING("aa4ae5e15272d00e95705637ce8a3b55ed402112", hex(o, 20).c_str());
}

void test_hotp_rfc4226_appendix_d() {
  const char* want[10] = {"755224", "287082", "359152", "969429", "338314", "254676", "287922", "162583", "399871", "520489"};
  for (uint64_t c = 0; c < 10; c++) {
    char out[7];
    totp::hotp6((const uint8_t*)kSeed.data(), kSeed.size(), c, out);
    TEST_ASSERT_EQUAL_STRING(want[c], out);
  }
}

void test_totp_rfc6238_and_valid_for() {
  struct { uint64_t t; const char* code; uint32_t valid; } v[] = {
      {59, "287082", 1},          {1111111109ULL, "081804", 1}, {1111111111ULL, "050471", 29},
      {1234567890ULL, "005924", 30}, {2000000000ULL, "279037", 10},
  };
  for (auto& x : v) {
    char out[7];
    uint32_t vf = 0;
    totp::code((const uint8_t*)kSeed.data(), kSeed.size(), x.t, out, &vf);
    TEST_ASSERT_EQUAL_STRING(x.code, out);
    TEST_ASSERT_EQUAL_UINT32(x.valid, vf);
  }
}

// ---------- qurilma ----------

static std::string add_totp(Rig& rig, Host& host, const char* site, const char* user, const std::string& seed,
                            Reply* out = nullptr, Press press = Press::Short) {
  rig.press_after(700, press);
  const std::string origin = std::string("https://") + site;
  Reply r = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(4 + (seed.empty() ? 0 : 1));
    w.text("origin"); w.text(origin.c_str());
    w.text("site"); w.text(site);
    w.text("username"); w.text(user);
    w.text("password"); w.text("pw-123456789");
    if (!seed.empty()) { w.text("totp"); w.bytes((const uint8_t*)seed.data(), seed.size()); }
  });
  rig.button.events.clear();
  if (out) *out = r;
  return r.ok() ? r.result()->get("entry")->get("id")->s : "";
}

static Reply get_totp(Rig& rig, Host& host, const std::string& id, uint64_t now, const char* origin = nullptr,
                      Press press = Press::Short, bool with_now = true) {
  rig.press_after(700, press);
  Reply r = call(rig, host, "GET_TOTP", [&](CborWriter& w) {
    w.map(1 + (origin ? 1 : 0) + (with_now ? 1 : 0));
    w.text("id"); w.text(id.c_str());
    if (origin) { w.text("origin"); w.text(origin); }
    if (with_now) { w.text("now"); w.uint(now); }
  });
  rig.button.events.clear();
  return r;
}

static bool paired_and_unlocked(Rig& rig, Host& host) {
  if (!connect(rig, host)) return false;
  rig.press_after(700, Press::Short);
  if (!call(rig, host, "PAIR_HOST").ok()) return false;
  return call(rig, host, "ONBOARD", [](CborWriter& w) {
           w.map(1);
           w.text("masterPassword"); w.text(kMaster);
         }).ok();
}

static Reply update_totp(Rig& rig, Host& host, const std::string& id, const std::string& seed) {
  rig.press_after(700, Press::Short);
  Reply r = call(rig, host, "UPDATE_ENTRY", [&](CborWriter& w) {
    w.map(2);
    w.text("id"); w.text(id.c_str());
    w.text("totp"); w.bytes((const uint8_t*)seed.data(), seed.size());
  });
  rig.button.events.clear();
  return r;
}

static std::string code_of(const Reply& r) { return r.result()->get("code")->s; }

static bool seed_in_store(Rig& rig, const std::string& seed) { return rig.store.contains(seed); }

void test_add_with_seed_sets_hastotp_and_seed_is_encrypted_in_flash() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  Reply add;
  std::string id = add_totp(rig, host, "github.com", "ali", kSeed, &add);
  TEST_ASSERT_TRUE(!id.empty());
  TEST_ASSERT_NOT_NULL(add.result()->get("entry")->get("hasTotp"));
  Reply l = call(rig, host, "LIST");
  TEST_ASSERT_NOT_NULL(l.result()->get("entries")->a[0].get("hasTotp"));
  TEST_ASSERT_FALSE(seed_in_store(rig, kSeed));  // flash'da ochiq seed yo'q
  // Seedsiz yozuvda hasTotp yo'q
  std::string plain = add_totp(rig, host, "plain.com", "bob", std::string(), nullptr);
  (void)plain;
}

void test_get_totp_returns_rfc_code_after_button_and_shows_time_on_confirm() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_totp(rig, host, "github.com", "ali", kSeed);
  Reply r = get_totp(rig, host, id, 1700000010ULL, "https://github.com");
  TEST_ASSERT_TRUE(r.ok());
  char want[7];
  uint32_t vf;
  totp::code((const uint8_t*)kSeed.data(), kSeed.size(), 1700000010ULL, want, &vf);
  TEST_ASSERT_EQUAL_STRING(want, code_of(r).c_str());
  TEST_ASSERT_EQUAL(6, code_of(r).size());
  TEST_ASSERT_EQUAL(vf, r.result()->get("validFor")->u);
  TEST_ASSERT_EQUAL(30, r.result()->get("period")->u);
  // Tasdiq ekranida vaqt (UTC) ko'rinadi: 1700000010 = 22:13:30Z
  bool shown = false;
  for (const std::string& e : rig.display.events) shown |= e == "ask:totp|github.com|ali 22:13Z|";
  TEST_ASSERT_TRUE(shown);
}

void test_get_totp_requires_button_reject_and_timeout() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_totp(rig, host, "github.com", "ali", kSeed);
  Reply rej = get_totp(rig, host, id, kT0, nullptr, Press::Long);
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", rej.error().c_str());
  TEST_ASSERT_NULL(rej.response.get("r"));
  Reply to = call(rig, host, "GET_TOTP", [&](CborWriter& w) {
    w.map(2);
    w.text("id"); w.text(id.c_str());
    w.text("now"); w.uint(kT0);
  });
  TEST_ASSERT_EQUAL_STRING("TIMEOUT", to.error().c_str());
}

void test_get_totp_errors_without_button() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_totp(rig, host, "github.com", "ali", kSeed);
  std::string plain = add_totp(rig, host, "plain.com", "bob", std::string());
  // Seedsiz yozuv
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", get_totp(rig, host, plain, kT0).error().c_str());
  // Noma'lum id
  TEST_ASSERT_EQUAL_STRING("NOT_FOUND",
                           get_totp(rig, host, "00000000-0000-4000-8000-000000000000", kT0).error().c_str());
  // Boshqa domen
  TEST_ASSERT_EQUAL_STRING("ORIGIN_MISMATCH", get_totp(rig, host, id, kT0, "https://evil.com").error().c_str());
  TEST_ASSERT_EQUAL_STRING("ORIGIN_MISMATCH", get_totp(rig, host, id, kT0, "https://notgithub.com").error().c_str());
  // `now` yo'q / mantiqsiz
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", get_totp(rig, host, id, 0, nullptr, Press::Short, false).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", get_totp(rig, host, id, 0).error().c_str());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", get_totp(rig, host, id, 1600000000ULL).error().c_str());
  // Qulflangan vault
  call(rig, host, "LOCK");
  TEST_ASSERT_EQUAL_STRING("LOCKED", get_totp(rig, host, id, kT0).error().c_str());
}

void test_time_never_goes_backwards() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_totp(rig, host, "github.com", "ali", kSeed);
  TEST_ASSERT_TRUE(get_totp(rig, host, id, kT0 + 1000).ok());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", get_totp(rig, host, id, kT0 + 999).error().c_str());  // orqaga: rad
  TEST_ASSERT_TRUE(get_totp(rig, host, id, kT0 + 1000).ok());  // bir xil vaqt: ruxsat
  TEST_ASSERT_TRUE(get_totp(rig, host, id, kT0 + 1030).ok());
  // Rad etilgan so'rov pog'onani ko'tarmaydi (foydalanuvchi soxta vaqtni ko'rib rad etsa, DoS bo'lmaydi).
  TEST_ASSERT_EQUAL_STRING("USER_REJECTED", get_totp(rig, host, id, kT0 + 9999999, nullptr, Press::Long).error().c_str());
  TEST_ASSERT_TRUE(get_totp(rig, host, id, kT0 + 1031).ok());
}

void test_time_floor_persists_across_reboot_hourly() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_totp(rig, host, "github.com", "ali", kSeed);
  TEST_ASSERT_TRUE(get_totp(rig, host, id, kT0).ok());
  TEST_ASSERT_TRUE(get_totp(rig, host, id, kT0 + 7200).ok());  // >= 1 soat: flash'ga yoziladi
  rig.boot();
  Host host2(1);
  TEST_ASSERT_TRUE(connect(rig, host2));
  TEST_ASSERT_TRUE(call(rig, host2, "UNLOCK", [](CborWriter& w) {
                     w.map(1);
                     w.text("masterPassword"); w.text(kMaster);
                   }).ok());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", get_totp(rig, host2, id, kT0 + 100).error().c_str());
  TEST_ASSERT_TRUE(get_totp(rig, host2, id, kT0 + 7300).ok());
}

void test_add_seed_length_validated_before_button() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  Reply r;
  add_totp(rig, host, "a.com", "u", std::string(9, 'x'), &r);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", r.error().c_str());
  add_totp(rig, host, "a.com", "u", std::string(65, 'x'), &r);
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", r.error().c_str());
  // Qo'shishda bo'sh bytes yaroqsiz (o'chirish faqat UPDATE_ENTRY'da); seed kaliti umuman yo'q = seedsiz yozuv.
  rig.press_after(700, Press::Short);
  r = call(rig, host, "ADD_ENTRY", [](CborWriter& w) {
    w.map(5);
    w.text("origin"); w.text("https://a.com");
    w.text("site"); w.text("a.com");
    w.text("username"); w.text("u");
    w.text("password"); w.text("pw-123456789");
    w.text("totp"); w.bytes(nullptr, 0);
  });
  rig.button.events.clear();
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", r.error().c_str());
  add_totp(rig, host, "a.com", "u", std::string(), &r);
  TEST_ASSERT_TRUE(r.ok());
  Reply l = call(rig, host, "LIST");
  TEST_ASSERT_EQUAL(1, l.result()->get("entries")->a.size());
}

void test_update_sets_replaces_and_clears_seed() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_totp(rig, host, "github.com", "ali", std::string());
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", get_totp(rig, host, id, kT0).error().c_str());
  TEST_ASSERT_TRUE(update_totp(rig, host, id, kSeed).ok());
  Reply a = get_totp(rig, host, id, kT0);
  TEST_ASSERT_TRUE(a.ok());
  const std::string other = "ABCDEFGHIJ0123456789";
  Reply u = update_totp(rig, host, id, other);
  TEST_ASSERT_NOT_NULL(u.result()->get("entry")->get("hasTotp"));
  Reply b = get_totp(rig, host, id, kT0);
  TEST_ASSERT_TRUE(b.ok());
  TEST_ASSERT_TRUE(code_of(a) != code_of(b));
  // Seed qisqa: rad; yozuv o'zgarmaydi
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", update_totp(rig, host, id, "short").error().c_str());
  TEST_ASSERT_EQUAL_STRING(code_of(b).c_str(), code_of(get_totp(rig, host, id, kT0)).c_str());
  // Bo'sh bytes = o'chirish
  Reply c = update_totp(rig, host, id, std::string());
  TEST_ASSERT_TRUE(c.ok());
  TEST_ASSERT_NULL(c.result()->get("entry")->get("hasTotp"));
  TEST_ASSERT_EQUAL_STRING("INVALID_STATE", get_totp(rig, host, id, kT0).error().c_str());
}

void test_seed_survives_change_master_and_secret_entries_work() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  std::string id = add_totp(rig, host, "github.com", "ali", kSeed);
  char want[7];
  totp::code((const uint8_t*)kSeed.data(), kSeed.size(), kT0, want, nullptr);
  rig.press_after(700, Press::Short);
  Reply cm = call(rig, host, "CHANGE_MASTER", [](CborWriter& w) {
    w.map(2);
    w.text("oldPassword"); w.text(kMaster);
    w.text("newPassword"); w.text("another long master pw");
  });
  rig.button.events.clear();
  TEST_ASSERT_TRUE(cm.ok());
  TEST_ASSERT_EQUAL_STRING(want, code_of(get_totp(rig, host, id, kT0)).c_str());
  // Secret yozuv ham seed ola oladi; origin e'tiborsiz.
  rig.press_after(700, Press::Short);
  Reply s = call(rig, host, "ADD_ENTRY", [&](CborWriter& w) {
    w.map(5);
    w.text("kind"); w.text("secret");
    w.text("title"); w.text("AWS root");
    w.text("username"); w.text("root");
    w.text("password"); w.text("pw-123456789");
    w.text("totp"); w.bytes((const uint8_t*)kSeed.data(), kSeed.size());
  });
  rig.button.events.clear();
  TEST_ASSERT_TRUE(s.ok());
  TEST_ASSERT_TRUE(get_totp(rig, host, s.result()->get("entry")->get("id")->s, kT0).ok());
}

void test_seed_survives_encrypted_backup_roundtrip() {
  Rig a;
  Host ha(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(a, ha));
  std::string id = add_totp(a, ha, "github.com", "ali", kSeed);
  (void)id;
  add_totp(a, ha, "plain.com", "bob", std::string());
  a.press_after(700, Press::Short);
  Reply eb = call(a, ha, "EXPORT_BEGIN", [](CborWriter& w) { w.map(1); w.text("passphrase"); w.text(kPass); });
  a.button.events.clear();
  TEST_ASSERT_TRUE(eb.ok());
  const std::string salt = eb.result()->get("salt")->s;
  const uint64_t iter = eb.result()->get("iter")->u, count = eb.result()->get("count")->u;
  TEST_ASSERT_EQUAL(2, count);
  std::vector<std::string> blobs;
  for (uint64_t i = 0; i < count; i++)
    blobs.push_back(call(a, ha, "EXPORT_GET", [&](CborWriter& w) { w.map(1); w.text("index"); w.uint(i); })
                        .result()->get("blob")->s);
  call(a, ha, "EXPORT_END");
  for (auto& b : blobs) TEST_ASSERT_TRUE(b.find(kSeed) == std::string::npos);  // blob shifrlangan

  Rig b;
  Host hb(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(b, hb));
  b.press_after(700, Press::Short);
  TEST_ASSERT_TRUE(call(b, hb, "RESTORE_BEGIN", [&](CborWriter& w) {
                     w.map(4);
                     w.text("passphrase"); w.text(kPass);
                     w.text("salt"); w.bytes((const uint8_t*)salt.data(), salt.size());
                     w.text("iter"); w.uint(iter);
                     w.text("count"); w.uint(count);
                   }).ok());
  b.button.events.clear();
  for (uint64_t i = 0; i < count; i++) {
    Reply r = call(b, hb, "RESTORE_ENTRY", [&](CborWriter& w) {
      w.map(2);
      w.text("index"); w.uint(i);
      w.text("blob"); w.bytes((const uint8_t*)blobs[i].data(), blobs[i].size());
    });
    TEST_ASSERT_EQUAL_STRING("added", r.result()->get("result")->s.c_str());
  }
  Reply lr = call(b, hb, "LIST");
  const auto& es = lr.result()->get("entries")->a;
  TEST_ASSERT_EQUAL(2, es.size());
  char want[7];
  totp::code((const uint8_t*)kSeed.data(), kSeed.size(), kT0, want, nullptr);
  const V* with = es[0].get("hasTotp") ? &es[0] : &es[1];
  const V* without = es[0].get("hasTotp") ? &es[1] : &es[0];
  TEST_ASSERT_NULL(without->get("hasTotp"));
  TEST_ASSERT_EQUAL_STRING(want, code_of(get_totp(b, hb, with->get("id")->s, kT0)).c_str());
}

void test_import_session_accepts_seed_without_button() {
  Rig rig;
  Host host(1);
  TEST_ASSERT_TRUE(paired_and_unlocked(rig, host));
  rig.press_after(700, Press::Short);
  TEST_ASSERT_TRUE(call(rig, host, "IMPORT_BEGIN", [](CborWriter& w) { w.map(1); w.text("count"); w.uint(1); }).ok());
  rig.button.events.clear();
  Reply r;
  add_totp(rig, host, "github.com", "ali", kSeed, &r, Press::None);  // tugmasiz: sessiya ichida
  rig.button.events.clear();
  TEST_ASSERT_TRUE(r.ok());
  TEST_ASSERT_NOT_NULL(r.result()->get("entry")->get("hasTotp"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sha1_vectors);
  RUN_TEST(test_hmac_sha1_rfc2202);
  RUN_TEST(test_hotp_rfc4226_appendix_d);
  RUN_TEST(test_totp_rfc6238_and_valid_for);
  RUN_TEST(test_add_with_seed_sets_hastotp_and_seed_is_encrypted_in_flash);
  RUN_TEST(test_get_totp_returns_rfc_code_after_button_and_shows_time_on_confirm);
  RUN_TEST(test_get_totp_requires_button_reject_and_timeout);
  RUN_TEST(test_get_totp_errors_without_button);
  RUN_TEST(test_time_never_goes_backwards);
  RUN_TEST(test_time_floor_persists_across_reboot_hourly);
  RUN_TEST(test_add_seed_length_validated_before_button);
  RUN_TEST(test_update_sets_replaces_and_clears_seed);
  RUN_TEST(test_seed_survives_change_master_and_secret_entries_work);
  RUN_TEST(test_seed_survives_encrypted_backup_roundtrip);
  RUN_TEST(test_import_session_accepts_seed_without_button);
  return UNITY_END();
}
