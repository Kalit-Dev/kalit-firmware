#include <unity.h>
#include <algorithm>
#include <string.h>
#include <string>
#include <vector>
#include "../support/fakes.h"
#include "crypto.h"
#include "vault.h"

using namespace kalit;

static const char* kMaster = "correct horse battery";

struct Env {
  fake::MemStore store;
  fake::SeqRng rng;
};

static AddParams params(const char* site, const char* user, const char* pass = nullptr) {
  AddParams p;
  p.site = site;
  p.username = user;
  p.title = "";
  p.password = pass;
  p.generate_length = 20;
  return p;
}

void test_factory_onboard_unlock_cycle() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  TEST_ASSERT_TRUE(v.state() == Vault::State::Factory);
  TEST_ASSERT_TRUE(v.onboard(kMaster, strlen(kMaster)) == Err::Ok);
  TEST_ASSERT_TRUE(v.state() == Vault::State::Unlocked);
  TEST_ASSERT_TRUE(v.onboard(kMaster, strlen(kMaster)) == Err::InvalidState);  // ikki marta emas
  v.lock();
  TEST_ASSERT_TRUE(v.state() == Vault::State::Locked);
  TEST_ASSERT_TRUE(v.unlock(kMaster, strlen(kMaster)) == Err::Ok);
  TEST_ASSERT_TRUE(v.state() == Vault::State::Unlocked);
}

void test_onboard_rejects_short_master_password() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  TEST_ASSERT_TRUE(v.onboard("short", 5) == Err::InvalidState);
  TEST_ASSERT_TRUE(v.state() == Vault::State::Factory);
}

void test_state_survives_reboot() {
  Env e;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
  }
  Vault again(e.store, e.rng);
  again.load();
  TEST_ASSERT_TRUE(again.state() == Vault::State::Locked);
  TEST_ASSERT_TRUE(again.unlock(kMaster, strlen(kMaster)) == Err::Ok);
}

void test_flash_holds_neither_master_password_nor_plaintext_password() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  TEST_ASSERT_TRUE(v.add(params("example.com", "alice-the-user", "S3cretPassw0rd!"), &m) == Err::Ok);
  TEST_ASSERT_FALSE(e.store.contains(kMaster));
  TEST_ASSERT_FALSE(e.store.contains("S3cretPassw0rd!"));
  TEST_ASSERT_FALSE(e.store.contains("alice-the-user"));
  TEST_ASSERT_FALSE(e.store.contains("example.com"));
}

void test_credential_round_trip_after_reboot() {
  Env e;
  EntryMeta m;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
    TEST_ASSERT_TRUE(v.add(params("example.com", "ali", "pw-123456789"), &m) == Err::Ok);
  }
  Vault v(e.store, e.rng);
  v.load();
  TEST_ASSERT_TRUE(v.credential(m.id, strlen(m.id), nullptr, 0, nullptr, 0) == Err::Locked);
  v.unlock(kMaster, strlen(kMaster));
  char user[64], pass[64];
  TEST_ASSERT_TRUE(v.credential(m.id, strlen(m.id), user, sizeof user, pass, sizeof pass) == Err::Ok);
  TEST_ASSERT_EQUAL_STRING("ali", user);
  TEST_ASSERT_EQUAL_STRING("pw-123456789", pass);
  TEST_ASSERT_TRUE(v.credential("nope", 4, user, sizeof user, pass, sizeof pass) == Err::NotFound);
}

void test_generated_password_has_requested_length_and_charset() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  AddParams p = params("example.com", "ali");
  p.generate_length = 33;
  EntryMeta m;
  TEST_ASSERT_TRUE(v.add(p, &m) == Err::Ok);
  char user[64], pass[128];
  v.credential(m.id, strlen(m.id), user, sizeof user, pass, sizeof pass);
  TEST_ASSERT_EQUAL(33, strlen(pass));
  for (const char* c = pass; *c; c++) TEST_ASSERT_NOT_NULL(strchr("ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789!@#$%^&*-_=+", *c));
}

void test_ten_wrong_passwords_wipe_everything() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  v.add(params("example.com", "ali", "pw-123456789"), &m);
  v.lock();
  for (int i = 0; i < 9; i++) TEST_ASSERT_TRUE(v.unlock("wrong wrong wrong", 17) == Err::BadPassword);
  TEST_ASSERT_EQUAL(1, v.attempts_left());
  TEST_ASSERT_TRUE(v.unlock("wrong wrong wrong", 17) == Err::Wiped);
  TEST_ASSERT_TRUE(v.state() == Vault::State::Factory);
  TEST_ASSERT_EQUAL(0, e.store.data.size());
  TEST_ASSERT_EQUAL(0, v.count());
}

void test_attempt_counter_is_persisted_before_verification() {
  Env e;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
    v.lock();
  }
  e.store.crash_after_put = "att";  // elektr o'chishi: hisoblagich yozilgach, tekshiruvdan OLDIN
  {
    Vault v(e.store, e.rng);
    v.load();
    bool crashed = false;
    try {
      v.unlock(kMaster, strlen(kMaster));  // to'g'ri parol bilan ham
    } catch (const std::runtime_error&) {
      crashed = true;
    }
    TEST_ASSERT_TRUE(crashed);
  }
  e.store.crash_after_put = "";
  Vault after(e.store, e.rng);
  after.load();
  TEST_ASSERT_EQUAL(9, after.attempts_left());  // 10 emas: kamaytirish yozilgan edi
}

void test_correct_password_resets_the_counter() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  v.lock();
  v.unlock("wrong wrong wrong", 17);
  v.unlock("wrong wrong wrong", 17);
  TEST_ASSERT_EQUAL(8, v.attempts_left());
  TEST_ASSERT_TRUE(v.unlock(kMaster, strlen(kMaster)) == Err::Ok);
  TEST_ASSERT_EQUAL(10, v.attempts_left());
}

void test_limits_capacity_entry_and_metadata_budget() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  for (int i = 0; i < (int)kMaxEntries; i++) {
    std::string site = "s" + std::to_string(i) + ".example.com";
    TEST_ASSERT_TRUE(v.add(params(site.c_str(), "u", "pw-123456789"), &m) == Err::Ok);
  }
  TEST_ASSERT_TRUE(v.add(params("extra.example.com", "u", "pw-123456789"), &m) == Err::InvalidState);

  Env e2;
  Vault v2(e2.store, e2.rng);
  v2.load();
  v2.onboard(kMaster, strlen(kMaster));
  std::string longuser(200, 'u');  // site + username + title > 160
  TEST_ASSERT_TRUE(v2.add(params("example.com", longuser.c_str(), "pw-123456789"), &m) == Err::InvalidState);
}

void test_remove_frees_the_slot_and_lock_hides_entries() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  v.add(params("example.com", "ali", "pw-123456789"), &m);
  TEST_ASSERT_EQUAL(1, v.count());
  size_t cursor = 0;
  EntryMeta seen;
  TEST_ASSERT_TRUE(v.next(&cursor, &seen));
  TEST_ASSERT_EQUAL_STRING("example.com", seen.site);
  TEST_ASSERT_TRUE(v.remove(m.id, strlen(m.id)) == Err::Ok);
  TEST_ASSERT_EQUAL(0, v.count());
  TEST_ASSERT_TRUE(v.remove(m.id, strlen(m.id)) == Err::NotFound);
  v.lock();
  cursor = 0;
  TEST_ASSERT_FALSE(v.next(&cursor, &seen));
}

void test_wipe_erases_chk_and_salt_before_anything_else() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  v.lock();
  for (int i = 0; i < 10; i++) v.unlock("wrong wrong wrong", 17);
  TEST_ASSERT_TRUE(e.store.erased.size() >= 3);
  TEST_ASSERT_EQUAL_STRING("chk", e.store.erased[0].c_str());  // elektr uzilsa ham tekshiruv qiymati birinchi o'chadi
  TEST_ASSERT_EQUAL_STRING("salt", e.store.erased[1].c_str());
}

void test_missing_attempt_counter_fails_closed() {
  Env e;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
  }
  e.store.data.erase("att");  // wipe o'rtasida elektr uzilishi: chk bor, att yo'q
  Vault again(e.store, e.rng);
  again.load();
  TEST_ASSERT_EQUAL(0, again.attempts_left());
  TEST_ASSERT_TRUE(again.unlock(kMaster, strlen(kMaster)) == Err::Wiped);  // to'g'ri parol ham o'tmaydi
  TEST_ASSERT_EQUAL(0, e.store.data.size());
}

void test_zero_attempts_wipes_without_trying_the_password() {
  Env e;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
  }
  const uint8_t zero = 0;
  e.store.data["att"] = std::vector<uint8_t>(&zero, &zero + 1);
  Vault again(e.store, e.rng);
  again.load();
  TEST_ASSERT_TRUE(again.unlock(kMaster, strlen(kMaster)) == Err::Wiped);
}

void test_failed_counter_write_blocks_the_attempt() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  v.lock();
  e.store.fail_put = "att";
  TEST_ASSERT_TRUE(v.unlock(kMaster, strlen(kMaster)) == Err::Internal);  // cheksiz urinishlar yo'q
  TEST_ASSERT_TRUE(v.state() == Vault::State::Locked);
}


static const char* kNew = "another long master pw";

static void seed(Vault& v) {
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  v.add(params("a.com", "u1", "pw-one-aaa"), &m);
  v.add(params("b.com", "u2", "pw-two-bbb"), &m);
}

static bool reads_with(Env& e, const char* master) {
  Vault v(e.store, e.rng);
  v.load();
  if (v.unlock(master, strlen(master)) != Err::Ok) return false;
  size_t cur = 0;
  EntryMeta m;
  int n = 0;
  while (v.next(&cur, &m)) n++;
  if (n != 2) return false;
  char u[300], p[600];
  EntryMeta f;
  cur = 0;
  v.next(&cur, &f);
  return v.credential(f.id, 36, u, sizeof u, p, sizeof p) == Err::Ok && strcmp(p, "pw-one-aaa") == 0;
}

void test_change_master_switches_key_and_cleans_staging() {
  Env e;
  Vault v(e.store, e.rng);
  seed(v);
  TEST_ASSERT_TRUE(v.verify_master(kMaster, strlen(kMaster)) == Err::Ok);
  TEST_ASSERT_TRUE(v.change_master(kNew, strlen(kNew)) == Err::Ok);
  TEST_ASSERT_TRUE(v.change_master("short", 5) == Err::InvalidState);
  for (auto& kv : e.store.data) TEST_ASSERT_TRUE(kv.first[0] != 'n' && kv.first != "mig");
  TEST_ASSERT_TRUE(reads_with(e, kNew));
  TEST_ASSERT_FALSE(reads_with(e, kMaster));
}

void test_change_master_crash_before_commit_keeps_old_vault() {
  Env e;
  {
    Vault v(e.store, e.rng);
    seed(v);
    e.store.crash_after_put = "nchk";  // staging tugadi, "mig" yozilmadi
    try { v.change_master(kNew, strlen(kNew)); TEST_FAIL(); } catch (const std::runtime_error&) {}
  }
  e.store.crash_after_put = "";
  TEST_ASSERT_TRUE(reads_with(e, kMaster));
  TEST_ASSERT_FALSE(e.store.data.count("nsalt") || e.store.data.count("n00") || e.store.data.count("nchk"));
}

void test_change_master_crash_midway_through_commit_rolls_forward() {
  const char* crash_points[] = {"mig", "e00", "e01", "salt", "chk"};
  for (const char* cp : crash_points) {
    Env e;
    {
      Vault v(e.store, e.rng);
      seed(v);
      e.store.crash_after_put = cp;
      try { v.change_master(kNew, strlen(kNew)); TEST_FAIL_MESSAGE(cp); } catch (const std::runtime_error&) {}
    }
    e.store.crash_after_put = "";
    TEST_ASSERT_TRUE_MESSAGE(reads_with(e, kNew), cp);
    TEST_ASSERT_FALSE_MESSAGE(e.store.data.count("mig"), cp);
  }
}

void test_change_master_staging_failure_leaves_vault_untouched() {
  Env e;
  Vault v(e.store, e.rng);
  seed(v);
  e.store.fail_put = "n01";
  TEST_ASSERT_TRUE(v.change_master(kNew, strlen(kNew)) == Err::Internal);
  e.store.fail_put = "";
  TEST_ASSERT_FALSE(e.store.data.count("n00"));
  TEST_ASSERT_TRUE(reads_with(e, kMaster));
}

void test_verify_master_counts_attempts_and_wipes() {
  Env e;
  Vault v(e.store, e.rng);
  seed(v);
  TEST_ASSERT_TRUE(v.verify_master("wrong wrong wrong", 17) == Err::BadPassword);
  TEST_ASSERT_EQUAL(9, v.attempts_left());
  TEST_ASSERT_TRUE(v.verify_master(kMaster, strlen(kMaster)) == Err::Ok);
  TEST_ASSERT_EQUAL(10, v.attempts_left());
  Err last = Err::Ok;
  for (int i = 0; i < 10; i++) last = v.verify_master("wrong wrong wrong", 17);
  TEST_ASSERT_TRUE(last == Err::Wiped);
  TEST_ASSERT_TRUE(v.state() == Vault::State::Factory);
}

static AddParams secret_params(const char* title, const char* user, const char* pass = nullptr) {
  AddParams p;
  p.kind = EntryKind::Secret;
  p.site = "";
  p.username = user;
  p.title = title;
  p.password = pass;
  return p;
}

void test_secret_entry_round_trip_and_rules() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  TEST_ASSERT_TRUE(v.add(secret_params("Office WiFi", "", "wifi-pass-1"), &m) == Err::Ok);  // bo'sh username mumkin
  TEST_ASSERT_TRUE(m.kind == EntryKind::Secret);
  TEST_ASSERT_EQUAL_STRING("", m.site);
  char u[kMaxUser + 1], pw[kMaxPassword + 1];
  TEST_ASSERT_TRUE(v.credential(m.id, 36, u, sizeof u, pw, sizeof pw) == Err::Ok);
  TEST_ASSERT_EQUAL_STRING("wifi-pass-1", pw);
  // qoidalar: sarlavha majburiy, site bo'sh, parol bor
  TEST_ASSERT_TRUE(v.check_add(secret_params("", "u", "p")) == Err::InvalidState);
  AddParams withsite = secret_params("T", "u", "p");
  withsite.site = "example.com";
  TEST_ASSERT_TRUE(v.check_add(withsite) == Err::InvalidState);
  TEST_ASSERT_TRUE(v.check_add(secret_params("T", "u", "")) == Err::InvalidState);
  std::string t64(64, 't'), t65(65, 't'), u96(96, 'u'), u97(97, 'u');
  TEST_ASSERT_TRUE(v.check_add(secret_params(t64.c_str(), u96.c_str(), "p")) == Err::Ok);   // 64+96 = 160
  TEST_ASSERT_TRUE(v.check_add(secret_params(t64.c_str(), u97.c_str(), "p")) == Err::InvalidState);
  TEST_ASSERT_TRUE(v.check_add(secret_params(t65.c_str(), "", "p")) == Err::InvalidState);
  // update: sarlavha bo'sh bo'lmaydi, username bo'sh bo'lishi mumkin
  UpdateParams up;
  EntryMeta cur;
  up.title = "";
  TEST_ASSERT_TRUE(v.check_update(m.id, 36, up, &cur) == Err::InvalidState);
  up.title = "Home WiFi";
  up.username = "admin";
  TEST_ASSERT_TRUE(v.update(m.id, 36, up, &cur) == Err::Ok);
  TEST_ASSERT_TRUE(cur.kind == EntryKind::Secret);
  up = UpdateParams();
  up.username = "";
  TEST_ASSERT_TRUE(v.update(m.id, 36, up, &cur) == Err::Ok);
  // web yozuvda bo'sh username hamon rad
  EntryMeta w;
  TEST_ASSERT_TRUE(v.add(params("example.com", "ali", "pw"), &w) == Err::Ok);
  TEST_ASSERT_TRUE(w.kind == EntryKind::Web);
  up = UpdateParams();
  up.username = "";
  TEST_ASSERT_TRUE(v.check_update(w.id, 36, up, &cur) == Err::InvalidState);
}

void test_kind_survives_reboot_and_change_master() {
  Env e;
  EntryMeta s, w;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
    TEST_ASSERT_TRUE(v.add(secret_params("Srv", "root", "rootpw"), &s) == Err::Ok);
    TEST_ASSERT_TRUE(v.add(params("example.com", "ali", "pw"), &w) == Err::Ok);
    const char* np = "brand new master pass";
    TEST_ASSERT_TRUE(v.change_master(np, strlen(np)) == Err::Ok);
    v.lock();
    TEST_ASSERT_TRUE(v.unlock(np, strlen(np)) == Err::Ok);
  }
  Vault again(e.store, e.rng);
  again.load();
  const char* np = "brand new master pass";
  TEST_ASSERT_TRUE(again.unlock(np, strlen(np)) == Err::Ok);
  EntryMeta f;
  TEST_ASSERT_TRUE(again.find(s.id, 36, &f) == Err::Ok);
  TEST_ASSERT_TRUE(f.kind == EntryKind::Secret);
  TEST_ASSERT_TRUE(again.find(w.id, 36, &f) == Err::Ok);
  TEST_ASSERT_TRUE(f.kind == EntryKind::Web);
}

void test_legacy_record_without_kind_loads_as_web() {
  Env e;
  EntryMeta m;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
    TEST_ASSERT_TRUE(v.add(params("example.com", "ali", "legacy-pw"), &m) == Err::Ok);
  }
  // Eski (v0.2) format: kind baytisiz. Shifrni ochib, oxirgi baytni olib tashlab, qayta shifrlaymiz.
  uint8_t salt[16], mk[32], enc[32], chk[32];
  size_t n = 0;
  TEST_ASSERT_TRUE(e.store.get("salt", salt, 16, &n));
  TEST_ASSERT_TRUE(crypto::pbkdf2_sha256((const uint8_t*)kMaster, strlen(kMaster), salt, 16, KALIT_KDF_ITER, mk, 32));
  crypto::hmac_sha256(mk, 32, (const uint8_t*)"kalit/enc", 9, enc);
  (void)chk;
  uint8_t blob[1024], pt[1024];
  TEST_ASSERT_TRUE(e.store.get("e00", blob, sizeof blob, &n));
  uint64_t nonce = 0;
  for (int i = 0; i < 8; i++) nonce |= (uint64_t)blob[i] << (8 * i);
  size_t pl = 0;
  TEST_ASSERT_TRUE(crypto::aead_decrypt(enc, nonce, (const uint8_t*)"e00", 3, blob + 8, n - 8, pt, sizeof pt, &pl));
  TEST_ASSERT_EQUAL_UINT8(0, pt[pl - 1]);  // kind = web
  pl -= 1;
  size_t r = crypto::aead_encrypt(enc, nonce, (const uint8_t*)"e00", 3, pt, pl, blob + 8, sizeof blob - 8);
  TEST_ASSERT_TRUE(r != 0);
  e.store.put("e00", blob, 8 + r);

  Vault v2(e.store, e.rng);
  v2.load();
  TEST_ASSERT_TRUE(v2.unlock(kMaster, strlen(kMaster)) == Err::Ok);
  EntryMeta f;
  TEST_ASSERT_TRUE(v2.find(m.id, 36, &f) == Err::Ok);
  TEST_ASSERT_TRUE(f.kind == EntryKind::Web);
  TEST_ASSERT_EQUAL_STRING("example.com", f.site);
  char u[kMaxUser + 1], pw[kMaxPassword + 1];
  TEST_ASSERT_TRUE(v2.credential(m.id, 36, u, sizeof u, pw, sizeof pw) == Err::Ok);
  TEST_ASSERT_EQUAL_STRING("legacy-pw", pw);
}

void test_capacity_counts_both_kinds() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  for (int i = 0; i < (int)kMaxEntries / 2; i++) {
    std::string site = "s" + std::to_string(i) + ".com", t = "t" + std::to_string(i);
    TEST_ASSERT_TRUE(v.add(params(site.c_str(), "u", "p"), &m) == Err::Ok);
    TEST_ASSERT_TRUE(v.add(secret_params(t.c_str(), "u", "p"), &m) == Err::Ok);
  }
  TEST_ASSERT_EQUAL(kMaxEntries, v.count());
  TEST_ASSERT_TRUE(v.add(secret_params("x", "u", "p"), &m) == Err::InvalidState);
  TEST_ASSERT_TRUE(v.add(params("x.com", "u", "p"), &m) == Err::InvalidState);
}

// ---- Adversarial: attempt counter / wipe ----
static const char* kBad = "wrong wrong wrong";

static int unlock_count_att(Env& e) {
  Vault v(e.store, e.rng);
  v.load();
  return v.attempts_left();
}

void test_nine_failures_then_success_resets_and_tenth_failure_is_the_wipe() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  { EntryMeta m0; v.add(params("example.com", "ali", "pw-123456789"), &m0); }
  for (int round = 0; round < 3; round++) {
    v.lock();
    for (int i = 0; i < 9; i++) TEST_ASSERT_TRUE(v.unlock(kBad, 17) == Err::BadPassword);
    TEST_ASSERT_EQUAL(1, v.attempts_left());
    TEST_ASSERT_TRUE(v.state() == Vault::State::Locked);
    TEST_ASSERT_TRUE(v.unlock(kMaster, strlen(kMaster)) == Err::Ok);  // 10th try with the RIGHT password: no wipe
    TEST_ASSERT_EQUAL(10, v.attempts_left());
    TEST_ASSERT_EQUAL(1, v.count());
  }
  v.lock();
  for (int i = 0; i < 9; i++) TEST_ASSERT_TRUE(v.unlock(kBad, 17) == Err::BadPassword);
  TEST_ASSERT_TRUE(v.unlock(kBad, 17) == Err::Wiped);  // exactly the 10th failure
  TEST_ASSERT_TRUE(v.state() == Vault::State::Factory);
}

void test_attempts_survive_reboot_and_reload_never_refills_the_counter() {
  Env e;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
    v.lock();
  }
  // every attempt on a freshly "rebooted" vault (attacker reconnects/power-cycles between tries)
  for (int i = 0; i < 9; i++) {
    Vault v(e.store, e.rng);
    v.load();
    TEST_ASSERT_EQUAL(10 - i, v.attempts_left());
    TEST_ASSERT_TRUE(v.unlock(kBad, 17) == Err::BadPassword);
  }
  TEST_ASSERT_EQUAL(1, unlock_count_att(e));
  Vault last(e.store, e.rng);
  last.load();
  TEST_ASSERT_TRUE(last.unlock(kBad, 17) == Err::Wiped);
  TEST_ASSERT_EQUAL(0, e.store.data.size());
}

void test_power_cut_after_every_counter_write_still_burns_the_attempt() {
  Env e;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
    v.lock();
  }
  // Attacker pulls power right after each counter write (before any verdict is returned):
  // the counter keeps going down and the 11th try wipes even with the correct password.
  for (int i = 0; i < 10; i++) {
    e.store.crash_after_put = "att";
    Vault v(e.store, e.rng);
    v.load();
    TEST_ASSERT_EQUAL(10 - i, v.attempts_left());
    bool crashed = false;
    try {
      v.unlock(kMaster, strlen(kMaster));
    } catch (const std::runtime_error&) {
      crashed = true;
    }
    TEST_ASSERT_TRUE(crashed);
  }
  e.store.crash_after_put = "";
  Vault v(e.store, e.rng);
  v.load();
  TEST_ASSERT_EQUAL(0, v.attempts_left());
  TEST_ASSERT_TRUE(v.unlock(kMaster, strlen(kMaster)) == Err::Wiped);
  TEST_ASSERT_EQUAL(0, e.store.data.size());
}

void test_power_cut_after_successful_verify_keeps_counter_decremented_not_reset_early() {
  Env e;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
    v.lock();
    for (int i = 0; i < 3; i++) v.unlock(kBad, 17);
  }
  // power cut right after the decrement write (7 -> 6): reset-to-full must not have been written yet
  e.store.crash_after_put = "att";
  {
    Vault v(e.store, e.rng);
    v.load();
    try { v.unlock(kMaster, strlen(kMaster)); } catch (const std::runtime_error&) {}
  }
  e.store.crash_after_put = "";
  TEST_ASSERT_EQUAL(6, unlock_count_att(e));
}

void test_failed_reset_write_after_correct_password_does_not_unlock_or_loosen() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  v.lock();
  v.unlock(kBad, 17);  // 9 left
  e.store.fail_put = "att";
  // decrement write fails first: Internal, and the attempt is NOT verified (fail closed)
  TEST_ASSERT_TRUE(v.unlock(kMaster, strlen(kMaster)) == Err::Internal);
  TEST_ASSERT_TRUE(v.state() == Vault::State::Locked);
  e.store.fail_put = "";
  TEST_ASSERT_EQUAL(9, v.attempts_left());
}

void test_oversized_and_empty_passwords_are_counted_not_free_probes() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  v.lock();
  std::string big(kMaxMaster + 1, 'a');
  TEST_ASSERT_TRUE(v.unlock(big.c_str(), big.size()) == Err::BadPassword);
  TEST_ASSERT_EQUAL(9, v.attempts_left());
  TEST_ASSERT_TRUE(v.unlock("", 0) == Err::BadPassword);
  TEST_ASSERT_EQUAL(8, v.attempts_left());
  // right password truncated / extended by one char is wrong
  TEST_ASSERT_TRUE(v.unlock(kMaster, strlen(kMaster) - 1) == Err::BadPassword);
  std::string ext = std::string(kMaster) + "x";
  TEST_ASSERT_TRUE(v.unlock(ext.c_str(), ext.size()) == Err::BadPassword);
  TEST_ASSERT_EQUAL(6, v.attempts_left());
}

void test_verify_master_on_locked_vault_is_refused_without_counting() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  v.lock();
  TEST_ASSERT_TRUE(v.verify_master(kBad, 17) == Err::Locked);
  TEST_ASSERT_EQUAL(10, v.attempts_left());
}

void test_unlock_counter_is_shared_with_verify_master_and_wipe_is_total() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  v.add(params("example.com", "ali", "pw-123456789"), &m);
  for (int i = 0; i < 6; i++) TEST_ASSERT_TRUE(v.verify_master(kBad, 17) == Err::BadPassword);
  v.lock();
  for (int i = 0; i < 3; i++) TEST_ASSERT_TRUE(v.unlock(kBad, 17) == Err::BadPassword);
  TEST_ASSERT_EQUAL(1, v.attempts_left());
  TEST_ASSERT_TRUE(v.unlock(kBad, 17) == Err::Wiped);  // 6 verify + 4 unlock = 10
  TEST_ASSERT_EQUAL(0, e.store.data.size());
  TEST_ASSERT_FALSE(e.store.contains("example.com"));
}

void test_wipe_then_onboard_new_vault_has_no_trace_of_the_old_one() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  for (int i = 0; i < 5; i++) v.add(params("example.com", "ali", "pw-123456789"), &m);
  v.lock();
  for (int i = 0; i < 10; i++) v.unlock(kBad, 17);
  TEST_ASSERT_TRUE(v.state() == Vault::State::Factory);
  TEST_ASSERT_EQUAL(10, v.attempts_left());
  TEST_ASSERT_TRUE(v.unlock(kMaster, strlen(kMaster)) == Err::InvalidState);  // factory: nothing to unlock, nothing counted
  const char* other = "a totally different master";
  TEST_ASSERT_TRUE(v.onboard(other, strlen(other)) == Err::Ok);
  TEST_ASSERT_EQUAL(0, v.count());
  size_t cur = 0;
  TEST_ASSERT_FALSE(v.next(&cur, &m));
  v.lock();
  TEST_ASSERT_TRUE(v.unlock(kMaster, strlen(kMaster)) == Err::BadPassword);  // old master dead
}

void test_interrupted_wipe_leftovers_are_purged_on_onboard() {
  Env e;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
    EntryMeta m;
    for (int i = 0; i < 4; i++) v.add(params("example.com", "ali", "pw-123456789"), &m);
  }
  // power cut inside wipe(): chk and salt are gone (they erase first), entries and counter remain
  e.store.data.erase("chk");
  e.store.data.erase("salt");
  Vault v(e.store, e.rng);
  v.load();
  TEST_ASSERT_TRUE(v.state() == Vault::State::Factory);
  TEST_ASSERT_TRUE(v.unlock(kMaster, strlen(kMaster)) == Err::InvalidState);  // cannot be verified any more
  TEST_ASSERT_TRUE(v.onboard(kMaster, strlen(kMaster)) == Err::Ok);
  TEST_ASSERT_EQUAL(0, v.count());
  for (const auto& kv : e.store.data) TEST_ASSERT_FALSE(kv.first[0] == 'e' && kv.first.size() == 3);
  EntryMeta m;
  for (size_t i = 0; i < kMaxEntries; i++) TEST_ASSERT_TRUE(v.add(params("example.com", "ali", "pw-123456789"), &m) == Err::Ok);
}

void test_wipe_while_change_master_staging_exists_leaves_nothing() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  v.add(params("example.com", "ali", "pw-123456789"), &m);
  // a stray (crashed-before-commit) staging copy must not survive a wipe or be resurrected on next load
  const uint8_t junk = 1;
  e.store.data["n00"] = std::vector<uint8_t>(&junk, &junk + 1);
  e.store.data["nsalt"] = std::vector<uint8_t>(16, 7);
  e.store.data["nchk"] = std::vector<uint8_t>(32, 7);
  v.lock();
  for (int i = 0; i < 10; i++) v.unlock(kBad, 17);
  TEST_ASSERT_EQUAL(0, e.store.data.size());
  Vault again(e.store, e.rng);
  again.load();
  TEST_ASSERT_TRUE(again.state() == Vault::State::Factory);
}

// ---- v1.1: 256 slot, updated_at, yuqori slot kalitlari ----
void test_full_vault_survives_reload_change_master_and_remove_reuses_slot() {
  Env e;
  EntryMeta m;
  {
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
    for (int i = 0; i < (int)kMaxEntries; i++) {
      std::string site = "s" + std::to_string(i) + ".example.com";
      TEST_ASSERT_TRUE(v.add(params(site.c_str(), "u", ("pw-" + std::to_string(i)).c_str()), &m) == Err::Ok);
    }
    TEST_ASSERT_EQUAL(kMaxEntries, v.count());
    // 0..99 eski "eNN" kalitlari, 100.. uch xonali
    TEST_ASSERT_TRUE(e.store.data.count("e07") == 1);
    TEST_ASSERT_TRUE(e.store.data.count("e100") == 1);
    TEST_ASSERT_TRUE(e.store.data.count("e255") == 1);
    TEST_ASSERT_TRUE(v.change_master("another master phrase", 21) == Err::Ok);
  }
  Vault v2(e.store, e.rng);
  v2.load();
  TEST_ASSERT_EQUAL(kMaxEntries, v2.count());
  TEST_ASSERT_TRUE(v2.unlock("another master phrase", 21) == Err::Ok);
  size_t cursor = 0, seen = 0;
  while (v2.next(&cursor, &m)) seen++;
  TEST_ASSERT_EQUAL(kMaxEntries, seen);
  // oxirgi (255-slot) yozuvni topib, parolini o'qiymiz
  char user[kMaxUser + 1], pass[kMaxPassword + 1];
  cursor = 0;
  size_t i = 0;
  while (v2.next(&cursor, &m)) if (++i == kMaxEntries) break;
  TEST_ASSERT_TRUE(v2.credential(m.id, 36, user, sizeof user, pass, sizeof pass) == Err::Ok);
  TEST_ASSERT_EQUAL_STRING(("pw-" + std::to_string(kMaxEntries - 1)).c_str(), pass);
  TEST_ASSERT_TRUE(v2.remove(m.id, 36) == Err::Ok);
  TEST_ASSERT_TRUE(v2.add(params("again.example.com", "u", "pw-again"), &m) == Err::Ok);
  TEST_ASSERT_TRUE(e.store.data.count("e255") == 1);  // bo'shagan slot qayta ishlatildi
}

void test_updated_at_comes_from_host_time() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m, u;
  AddParams a = params("example.com", "ali", "pw-123456789");
  TEST_ASSERT_EQUAL_UINT64(0, (v.add(a, &m), m.updated_at));  // now yo'q = 0
  a.site = "b.example.com";
  a.now = 1700000000ULL;
  TEST_ASSERT_TRUE(v.add(a, &m) == Err::Ok);
  TEST_ASSERT_EQUAL_UINT64(1700000000ULL, m.updated_at);
  UpdateParams up;
  up.title = "T";
  TEST_ASSERT_TRUE(v.update(m.id, 36, up, &u) == Err::Ok);  // has_now yo'q: o'zgarmaydi
  TEST_ASSERT_EQUAL_UINT64(1700000000ULL, u.updated_at);
  up.has_now = true;
  up.now = 1800000000ULL;
  TEST_ASSERT_TRUE(v.update(m.id, 36, up, &u) == Err::Ok);
  TEST_ASSERT_EQUAL_UINT64(1800000000ULL, u.updated_at);
  Vault v2(e.store, e.rng);  // diskdan o'qiladi
  v2.load();
  v2.unlock(kMaster, strlen(kMaster));
  EntryMeta f;
  TEST_ASSERT_TRUE(v2.find(m.id, 36, &f) == Err::Ok);
  TEST_ASSERT_EQUAL_UINT64(1800000000ULL, f.updated_at);
}

void test_note_roundtrip_update_clear_and_survives_change_master() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m, u;
  AddParams a = params("example.com", "ali", "pw-123456789");
  a.note = "tiklash kodlari: 1111-2222";
  TEST_ASSERT_TRUE(v.add(a, &m) == Err::Ok);
  TEST_ASSERT_TRUE(m.has_note);
  char out[kMaxNote + 1];
  TEST_ASSERT_TRUE(v.note(m.id, 36, out, sizeof out) == Err::Ok);
  TEST_ASSERT_EQUAL_STRING("tiklash kodlari: 1111-2222", out);
  // Parol va login eslatmaga tegmaydi.
  char user[kMaxUser + 1], pass[kMaxPassword + 1];
  TEST_ASSERT_TRUE(v.credential(m.id, 36, user, sizeof user, pass, sizeof pass) == Err::Ok);
  TEST_ASSERT_EQUAL_STRING("pw-123456789", pass);
  // Eslatmasiz update eslatmani saqlaydi; note bilan almashtiradi.
  UpdateParams up;
  up.title = "T";
  TEST_ASSERT_TRUE(v.update(m.id, 36, up, &u) == Err::Ok);
  TEST_ASSERT_TRUE(u.has_note);
  up = UpdateParams();
  up.note = "yangi";
  TEST_ASSERT_TRUE(v.update(m.id, 36, up, &u) == Err::Ok);  // faqat note: "kamida bitta maydon" qoidasi
  TEST_ASSERT_TRUE(v.note(m.id, 36, out, sizeof out) == Err::Ok);
  TEST_ASSERT_EQUAL_STRING("yangi", out);
  // Master almashtirish yangi kalit bilan qayta shifrlaydi: eslatma saqlanadi.
  const char* np = "another long master pw";
  TEST_ASSERT_TRUE(v.change_master(np, strlen(np)) == Err::Ok);
  Vault v2(e.store, e.rng);
  v2.load();
  TEST_ASSERT_TRUE(v2.unlock(np, strlen(np)) == Err::Ok);
  TEST_ASSERT_TRUE(v2.note(m.id, 36, out, sizeof out) == Err::Ok);
  TEST_ASSERT_EQUAL_STRING("yangi", out);
  // "" = o'chirish.
  up = UpdateParams();
  up.note = "";
  TEST_ASSERT_TRUE(v2.update(m.id, 36, up, &u) == Err::Ok);
  TEST_ASSERT_FALSE(u.has_note);
  TEST_ASSERT_TRUE(v2.note(m.id, 36, out, sizeof out) == Err::InvalidState);
}

void test_note_limits_and_legacy_records_without_note() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  std::string max(kMaxNote, 'n'), big(kMaxNote + 1, 'n');
  AddParams a = params("example.com", "ali", "pw-123456789");
  a.note = big.c_str();
  TEST_ASSERT_TRUE(v.add(a, &m) == Err::InvalidState);
  a.note = max.c_str();
  TEST_ASSERT_TRUE(v.add(a, &m) == Err::Ok);  // eng uzun eslatma + parol/sayt chegaralari bilan ham sig'adi
  char out[kMaxNote + 1];
  TEST_ASSERT_TRUE(v.note(m.id, 36, out, sizeof out) == Err::Ok);
  TEST_ASSERT_EQUAL_STRING(max.c_str(), out);
  UpdateParams up;
  up.note = big.c_str();
  EntryMeta cur;
  TEST_ASSERT_TRUE(v.check_update(m.id, 36, up, &cur) == Err::InvalidState);
  TEST_ASSERT_TRUE(v.note(m.id, 36, out, 10) == Err::Internal);  // bufer kichik
  // Eslatmasiz yozuv: has_note yo'q, note() -> InvalidState.
  a = params("b.example.com", "ali", "pw-123456789");
  TEST_ASSERT_TRUE(v.add(a, &m) == Err::Ok);
  TEST_ASSERT_FALSE(m.has_note);
  TEST_ASSERT_TRUE(v.note(m.id, 36, out, sizeof out) == Err::InvalidState);
  TEST_ASSERT_TRUE(v.note("00000000-0000-0000-0000-000000000000", 36, out, sizeof out) == Err::NotFound);
}

// --- v0.10: parol auditi va sozlanadigan generator ---
static Vault& audit_vault(Vault& v) {
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  return v;
}

static std::string add_pw(Vault& v, const char* site, const char* pw) {
  EntryMeta m;
  TEST_ASSERT_TRUE(v.add(params(site, "ali", pw), &m) == Err::Ok);
  return m.id;
}

void test_audit_flags_duplicates_and_weak_passwords() {
  Env e;
  Vault v(e.store, e.rng);
  audit_vault(v);
  const std::string a = add_pw(v, "a.com", "k8#Vq2!mZp9@Lx4w");
  const std::string b = add_pw(v, "b.com", "k8#Vq2!mZp9@Lx4w");
  const std::string c = add_pw(v, "c.com", "12345678");
  const std::string d = add_pw(v, "d.com", "mXq7TzB2rW9nYc4H");
  AuditItem items[kAuditPage];
  size_t n = 0, next = 0;
  bool more = true;
  AuditSummary sum;
  TEST_ASSERT_TRUE(v.audit(0, items, kAuditPage, &n, &next, &more, &sum) == Err::Ok);
  TEST_ASSERT_EQUAL(4, sum.total);
  TEST_ASSERT_EQUAL(2, sum.duplicates);
  TEST_ASSERT_EQUAL(1, sum.weak);
  TEST_ASSERT_FALSE(more);
  TEST_ASSERT_EQUAL(3, n);
  for (size_t i = 0; i < n; i++) {
    const std::string id = items[i].id;
    if (id == a || id == b) { TEST_ASSERT_TRUE(items[i].duplicate); TEST_ASSERT_FALSE(items[i].weak); }
    else if (id == c) { TEST_ASSERT_FALSE(items[i].duplicate); TEST_ASSERT_TRUE(items[i].weak); }
    else TEST_FAIL_MESSAGE("flagged entry must be a, b or c");
    TEST_ASSERT_TRUE(id != d);
  }
}

void test_audit_duplicates_need_exact_password_equality() {
  Env e;
  Vault v(e.store, e.rng);
  audit_vault(v);
  add_pw(v, "a.com", "k8#Vq2!mZp9@Lx4w");
  add_pw(v, "b.com", "K8#Vq2!mZp9@Lx4w");  // faqat bitta belgi farq: takror emas
  AuditItem items[kAuditPage];
  size_t n = 9, next = 0;
  bool more = false;
  AuditSummary sum;
  TEST_ASSERT_TRUE(v.audit(0, items, kAuditPage, &n, &next, &more, &sum) == Err::Ok);
  TEST_ASSERT_EQUAL(0, sum.duplicates);
  TEST_ASSERT_EQUAL(0, n);
}

void test_audit_pages_with_cursor_and_summary_stays_global() {
  Env e;
  Vault v(e.store, e.rng);
  audit_vault(v);
  for (int i = 0; i < 5; i++) {
    char site[16];
    snprintf(site, sizeof site, "s%d.com", i);
    add_pw(v, site, "12345678");  // hammasi zaif va o'zaro takror
  }
  AuditItem items[2];
  size_t cursor = 0, total_items = 0;
  int pages = 0;
  for (; pages < 10; pages++) {
    size_t n = 0, next = 0;
    bool more = false;
    AuditSummary sum;
    TEST_ASSERT_TRUE(v.audit(cursor, items, 2, &n, &next, &more, &sum) == Err::Ok);
    TEST_ASSERT_EQUAL(5, sum.total);
    TEST_ASSERT_EQUAL(5, sum.duplicates);
    TEST_ASSERT_EQUAL(5, sum.weak);
    total_items += n;
    if (!more) break;
    TEST_ASSERT_TRUE(next > cursor || cursor == 0);
    cursor = next;
  }
  TEST_ASSERT_EQUAL(3, pages + 1);
  TEST_ASSERT_EQUAL(5, total_items);
}

void test_audit_requires_unlocked_vault() {
  Env e;
  Vault v(e.store, e.rng);
  audit_vault(v);
  add_pw(v, "a.com", "12345678");
  v.lock();
  AuditItem items[4];
  size_t n = 0, next = 0;
  bool more = false;
  AuditSummary sum;
  TEST_ASSERT_TRUE(v.audit(0, items, 4, &n, &next, &more, &sum) == Err::Locked);
  TEST_ASSERT_EQUAL(0, sum.total);
}

void test_audit_empty_vault_and_after_delete() {
  Env e;
  Vault v(e.store, e.rng);
  audit_vault(v);
  AuditItem items[4];
  size_t n = 1, next = 0;
  bool more = false;
  AuditSummary sum;
  TEST_ASSERT_TRUE(v.audit(0, items, 4, &n, &next, &more, &sum) == Err::Ok);
  TEST_ASSERT_EQUAL(0, sum.total + n);
  const std::string a = add_pw(v, "a.com", "k8#Vq2!mZp9@Lx4w");
  add_pw(v, "b.com", "k8#Vq2!mZp9@Lx4w");
  TEST_ASSERT_TRUE(v.remove(a.c_str(), a.size()) == Err::Ok);
  TEST_ASSERT_TRUE(v.audit(0, items, 4, &n, &next, &more, &sum) == Err::Ok);
  TEST_ASSERT_EQUAL(0, sum.duplicates);  // takror juftligi o'chdi
}

static std::string generated(Vault& v, const AddParams& p, Err* err = nullptr) {
  EntryMeta m;
  const Err r = v.add(p, &m);
  if (err) *err = r;
  if (r != Err::Ok) return "";
  char user[64], pass[600];
  v.credential(m.id, strlen(m.id), user, sizeof user, pass, sizeof pass);
  return pass;
}

void test_add_with_pin_and_no_symbol_and_passphrase_generators() {
  Env e;
  Vault v(e.store, e.rng);
  audit_vault(v);
  AddParams p = params("a.com", "ali");
  p.gen_charset = kCharDigit;
  p.generate_length = 6;
  const std::string pin = generated(v, p);
  TEST_ASSERT_EQUAL(6, pin.size());
  TEST_ASSERT_TRUE(pin.find_first_not_of("0123456789") == std::string::npos);

  p = params("b.com", "ali");
  p.gen_charset = kCharLower | kCharUpper | kCharDigit;
  p.generate_length = 24;
  const std::string plain = generated(v, p);
  TEST_ASSERT_EQUAL(24, plain.size());
  TEST_ASSERT_TRUE(plain.find_first_of("!@#$%^&*-_=+") == std::string::npos);

  p = params("c.com", "ali");
  p.gen_words = 5;
  const std::string phrase = generated(v, p);
  TEST_ASSERT_EQUAL(4, std::count(phrase.begin(), phrase.end(), '-'));
}

void test_add_rejects_invalid_generator_params_before_writing() {
  Env e;
  Vault v(e.store, e.rng);
  audit_vault(v);
  Err err;
  AddParams p = params("a.com", "ali");
  p.generate_length = 11;  // standart to'plam: 12 dan kam
  generated(v, p, &err);
  TEST_ASSERT_TRUE(err == Err::InvalidState);
  p = params("a.com", "ali");
  p.gen_charset = 0;
  generated(v, p, &err);
  TEST_ASSERT_TRUE(err == Err::InvalidState);
  p = params("a.com", "ali");
  p.gen_charset = kCharDigit;
  p.generate_length = 3;
  generated(v, p, &err);
  TEST_ASSERT_TRUE(err == Err::InvalidState);
  p = params("a.com", "ali");
  p.gen_words = 3;
  generated(v, p, &err);
  TEST_ASSERT_TRUE(err == Err::InvalidState);
  TEST_ASSERT_EQUAL(0, v.count());
}

void test_explicit_password_ignores_generator_params() {
  Env e;
  Vault v(e.store, e.rng);
  audit_vault(v);
  AddParams p = params("a.com", "ali", "my-own-pw");
  p.gen_charset = 0;  // yaroqsiz, lekin parol berilgan: e'tiborsiz
  Err err;
  TEST_ASSERT_EQUAL_STRING("my-own-pw", generated(v, p, &err).c_str());
  TEST_ASSERT_TRUE(err == Err::Ok);
}

// --- v0.12: yozuv bo'yicha autofill tasdig'i (teskari nom: false = tasdiqli) ---

/// e00 ochiq matnini o'qiydi (kalit kMaster'dan qayta hosil qilinadi).
static std::vector<uint8_t> open_e00(Env& e) {
  uint8_t salt[16], mk[32], enc[32], blob[kBlobMax], pt[kBlobMax];
  size_t n = 0, pl = 0;
  TEST_ASSERT_TRUE(e.store.get("salt", salt, 16, &n));
  TEST_ASSERT_TRUE(crypto::pbkdf2_sha256((const uint8_t*)kMaster, strlen(kMaster), salt, 16, KALIT_KDF_ITER, mk, 32));
  crypto::hmac_sha256(mk, 32, (const uint8_t*)"kalit/enc", 9, enc);
  TEST_ASSERT_TRUE(e.store.get("e00", blob, sizeof blob, &n));
  uint64_t nonce = 0;
  for (int i = 0; i < 8; i++) nonce |= (uint64_t)blob[i] << (8 * i);
  TEST_ASSERT_TRUE(crypto::aead_decrypt(enc, nonce, (const uint8_t*)"e00", 3, blob + 8, n - 8, pt, sizeof pt, &pl));
  return std::vector<uint8_t>(pt, pt + pl);
}

/// e00 ga berilgan ochiq matnni to'g'ri shifrlab yozadi (eski yoki buzuq format yasash uchun).
static void seal_e00(Env& e, const std::vector<uint8_t>& pt) {
  uint8_t salt[16], mk[32], enc[32], blob[kBlobMax];
  size_t n = 0;
  TEST_ASSERT_TRUE(e.store.get("salt", salt, 16, &n));
  TEST_ASSERT_TRUE(crypto::pbkdf2_sha256((const uint8_t*)kMaster, strlen(kMaster), salt, 16, KALIT_KDF_ITER, mk, 32));
  crypto::hmac_sha256(mk, 32, (const uint8_t*)"kalit/enc", 9, enc);
  TEST_ASSERT_TRUE(e.store.get("e00", blob, sizeof blob, &n));  // nonce o'zgarmaydi (test uchun)
  uint64_t nonce = 0;
  for (int i = 0; i < 8; i++) nonce |= (uint64_t)blob[i] << (8 * i);
  const size_t r =
      crypto::aead_encrypt(enc, nonce, (const uint8_t*)"e00", 3, pt.data(), pt.size(), blob + 8, sizeof blob - 8);
  TEST_ASSERT_TRUE(r != 0);
  TEST_ASSERT_TRUE(e.store.put("e00", blob, 8 + r));
}

static const uint8_t kSeed[20] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20};

void test_fill_confirm_defaults_on_and_legacy_records_require_it() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m, f;
  TEST_ASSERT_TRUE(v.add(params("example.com", "ali", "pw-123456789"), &m) == Err::Ok);
  TEST_ASSERT_FALSE(m.no_fill_confirm);
  TEST_ASSERT_TRUE(v.find(m.id, 36, &f) == Err::Ok);
  TEST_ASSERT_FALSE(f.no_fill_confirm);
  // Eng eski (v0.2) format: kind baytisiz.
  std::vector<uint8_t> pt = open_e00(e);
  pt.pop_back();
  seal_e00(e, pt);
  memset(&f, 0xff, sizeof f);  // o'qish belgini o'zi o'rnatishi shart
  TEST_ASSERT_TRUE(v.find(m.id, 36, &f) == Err::Ok);
  TEST_ASSERT_FALSE(f.no_fill_confirm);
}

void test_unflagged_record_bytes_unchanged() {
  const char *site = "example.com", *user = "ali", *title = "Ish", *pass = "pw-123456789", *note = "eslatma";
  for (int combo = 0; combo < 4; combo++) {
    const bool with_note = combo & 1, with_totp = combo & 2;
    Env e;
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
    AddParams a = params(site, user, pass);
    a.title = title;
    if (with_note) a.note = note;
    if (with_totp) {
      a.totp = kSeed;
      a.totp_len = sizeof kSeed;
    }
    EntryMeta m;
    TEST_ASSERT_TRUE(v.add(a, &m) == Err::Ok);
    // v0.12 dan oldingi formula: nonce | id, updated_at, 4 ta u16-maydon, kind, [eslatma], [TOTP] | tag
    size_t pl = 36 + 8 + 4 * 2 + strlen(site) + strlen(user) + strlen(title) + strlen(pass) + 1;
    if (with_note || with_totp) pl += 2 + (with_note ? strlen(note) : 0);
    if (with_totp) pl += 1 + sizeof kSeed;
    TEST_ASSERT_EQUAL(8 + pl + crypto::kTagLen, e.store.data["e00"].size());
  }
}

void test_fill_confirm_flag_survives_reboot_change_master_and_update() {
  for (int combo = 0; combo < 4; combo++) {
    const bool with_note = combo & 1, with_totp = combo & 2;
    char msg[32];
    snprintf(msg, sizeof msg, "note=%d totp=%d", with_note, with_totp);
    Env e;
    EntryMeta m, f;
    auto intact = [&](Vault& v, bool flag) {
      TEST_ASSERT_TRUE_MESSAGE(v.find(m.id, 36, &f) == Err::Ok, msg);
      TEST_ASSERT_TRUE_MESSAGE(f.no_fill_confirm == flag, msg);
      TEST_ASSERT_TRUE_MESSAGE(f.has_note == with_note, msg);
      TEST_ASSERT_TRUE_MESSAGE(f.has_totp == with_totp, msg);
      if (with_note) {
        char out[kMaxNote + 1];
        TEST_ASSERT_TRUE_MESSAGE(v.note(m.id, 36, out, sizeof out) == Err::Ok, msg);
        TEST_ASSERT_EQUAL_STRING_MESSAGE("eslatma", out, msg);
      }
      if (with_totp) {
        uint8_t seed_out[totp::kMaxSeed];
        size_t len = 0;
        TEST_ASSERT_TRUE_MESSAGE(v.totp_seed(m.id, 36, seed_out, &len, nullptr) == Err::Ok, msg);
        TEST_ASSERT_EQUAL_MESSAGE(sizeof kSeed, len, msg);
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE(kSeed, seed_out, len, msg);
      }
    };
    Vault v(e.store, e.rng);
    v.load();
    v.onboard(kMaster, strlen(kMaster));
    AddParams a = params("example.com", "ali", "pw-123456789");
    a.no_fill_confirm = true;
    if (with_note) a.note = "eslatma";
    if (with_totp) {
      a.totp = kSeed;
      a.totp_len = sizeof kSeed;
    }
    TEST_ASSERT_TRUE_MESSAGE(v.add(a, &m) == Err::Ok, msg);
    TEST_ASSERT_TRUE_MESSAGE(m.no_fill_confirm, msg);
    v.lock();
    TEST_ASSERT_TRUE_MESSAGE(v.unlock(kMaster, strlen(kMaster)) == Err::Ok, msg);
    intact(v, true);
    TEST_ASSERT_TRUE_MESSAGE(v.change_master(kNew, strlen(kNew)) == Err::Ok, msg);
    Vault v2(e.store, e.rng);
    v2.load();
    TEST_ASSERT_TRUE_MESSAGE(v2.unlock(kNew, strlen(kNew)) == Err::Ok, msg);
    intact(v2, true);
    size_t cursor = 0;
    TEST_ASSERT_TRUE_MESSAGE(v2.next(&cursor, &f) && f.no_fill_confirm, msg);  // LIST yo'li
    UpdateParams up;
    up.title = "Yangi nom";  // belgi ko'rsatilmagan: saqlanadi
    EntryMeta u;
    TEST_ASSERT_TRUE_MESSAGE(v2.update(m.id, 36, up, &u) == Err::Ok, msg);
    TEST_ASSERT_TRUE_MESSAGE(u.no_fill_confirm, msg);
    intact(v2, true);
    up = UpdateParams();
    up.has_fill_confirm = true;
    up.fill_confirm = true;
    TEST_ASSERT_TRUE_MESSAGE(v2.update(m.id, 36, up, &u) == Err::Ok, msg);
    TEST_ASSERT_FALSE_MESSAGE(u.no_fill_confirm, msg);
    Vault v3(e.store, e.rng);
    v3.load();
    TEST_ASSERT_TRUE_MESSAGE(v3.unlock(kNew, strlen(kNew)) == Err::Ok, msg);
    intact(v3, false);
  }
}

void test_fill_confirm_rules() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  // secret yozuvda tasdiqni o'chirib bo'lmaydi
  AddParams sa = secret_params("Srv", "root", "rootpw");
  sa.no_fill_confirm = true;
  TEST_ASSERT_TRUE(v.check_add(sa) == Err::InvalidState);
  EntryMeta s, m, cur, out;
  TEST_ASSERT_TRUE(v.add(sa, &s) == Err::InvalidState);
  TEST_ASSERT_EQUAL(0, v.count());
  sa.no_fill_confirm = false;
  TEST_ASSERT_TRUE(v.add(sa, &s) == Err::Ok);
  UpdateParams up;
  up.has_fill_confirm = true;
  up.fill_confirm = false;
  TEST_ASSERT_TRUE(v.check_update(s.id, 36, up, &cur) == Err::InvalidState);
  // yoqiq web yozuv: o'chirish boshqa o'zgarish bilan birga kelmaydi
  TEST_ASSERT_TRUE(v.add(params("example.com", "ali", "pw-123456789"), &m) == Err::Ok);
  for (int field = 0; field < 5; field++) {
    UpdateParams x = up;
    if (field == 0) x.title = "T";
    if (field == 1) x.username = "vali";
    if (field == 2) x.password = "boshqa-parol";
    if (field == 3) x.note = "";
    if (field == 4) x.has_totp = true;
    TEST_ASSERT_TRUE(v.check_update(m.id, 36, x, &cur) == Err::InvalidState);
    TEST_ASSERT_TRUE(v.update(m.id, 36, x, &out) == Err::InvalidState);
  }
  TEST_ASSERT_TRUE(v.find(m.id, 36, &cur) == Err::Ok);
  TEST_ASSERT_FALSE(cur.no_fill_confirm);
  TEST_ASSERT_EQUAL_STRING("", cur.title);
  // faqat has_fill_confirm: yetarli o'zgarish (ikkala qiymat ham); vaqt belgisi "boshqa o'zgarish" emas
  UpdateParams on;
  on.has_fill_confirm = true;
  TEST_ASSERT_TRUE(v.check_update(m.id, 36, on, &cur) == Err::Ok);
  up.has_now = true;
  up.now = 1800000000ULL;
  TEST_ASSERT_TRUE(v.check_update(m.id, 36, up, &cur) == Err::Ok);
  TEST_ASSERT_TRUE(v.update(m.id, 36, up, &out) == Err::Ok);
  TEST_ASSERT_TRUE(out.no_fill_confirm);
  // allaqachon o'chiq yozuvda fill_confirm=false + title: o'chirish emas
  up.title = "T";
  TEST_ASSERT_TRUE(v.check_update(m.id, 36, up, &cur) == Err::Ok);
  TEST_ASSERT_TRUE(v.update(m.id, 36, up, &out) == Err::Ok);
  TEST_ASSERT_TRUE(out.no_fill_confirm);
  TEST_ASSERT_EQUAL_STRING("T", out.title);
}

void test_corrupt_fill_confirm_trailer_rejects_record() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  AddParams a = params("example.com", "ali", "pw-123456789");
  a.no_fill_confirm = true;
  EntryMeta m, f;
  TEST_ASSERT_TRUE(v.add(a, &m) == Err::Ok);
  const std::vector<uint8_t> good = open_e00(e);
  const size_t gn = good.size();
  // belgili, eslatma/TOTP yo'q: ... kind | u16 0 | u8 0 | 0x01
  TEST_ASSERT_EQUAL_UINT8(0, good[gn - 4]);
  TEST_ASSERT_EQUAL_UINT8(0, good[gn - 3]);
  TEST_ASSERT_EQUAL_UINT8(0, good[gn - 2]);
  TEST_ASSERT_EQUAL_UINT8(1, good[gn - 1]);
  std::vector<std::vector<uint8_t>> bad(6, good);
  bad[0].back() = 0;     // bayroq qiymati 0
  bad[1].back() = 2;     // noma'lum qiymat
  bad[2].push_back(1);   // ikkita ortiqcha bayt
  bad[3].pop_back();     // TOTP uzunligi 0, ortidan bayroq yo'q
  bad[4][gn - 2] = 1;    // yaroqsiz TOTP uzunligi
  bad[5][gn - 2] = 20;   // yaroqli TOTP uzunligi, lekin yozuvda faqat 1 bayt qolgan
  for (size_t i = 0; i < bad.size(); i++) {
    seal_e00(e, bad[i]);
    TEST_ASSERT_TRUE_MESSAGE(v.find(m.id, 36, &f) == Err::NotFound, std::to_string(i).c_str());
  }
  seal_e00(e, good);
  TEST_ASSERT_TRUE(v.find(m.id, 36, &f) == Err::Ok);
  TEST_ASSERT_TRUE(f.no_fill_confirm);
  // TOTP'li yozuvda ham ortiqcha bayt faqat bitta va qiymati 1
  TEST_ASSERT_TRUE(v.remove(m.id, 36) == Err::Ok);
  a.totp = kSeed;
  a.totp_len = sizeof kSeed;
  TEST_ASSERT_TRUE(v.add(a, &m) == Err::Ok);
  std::vector<uint8_t> t = open_e00(e);
  t.back() = 2;
  seal_e00(e, t);
  TEST_ASSERT_TRUE(v.find(m.id, 36, &f) == Err::NotFound);
  t.back() = 1;
  t.push_back(1);
  seal_e00(e, t);
  TEST_ASSERT_TRUE(v.find(m.id, 36, &f) == Err::NotFound);
  // TOTP uzunligi qolgan baytlardan katta (seed 20 + bayroq 1 = 21 bayt qolgan)
  t.pop_back();
  const size_t tn = t.size();
  TEST_ASSERT_EQUAL_UINT8(sizeof kSeed, t[tn - 1 - sizeof kSeed - 1]);
  t[tn - 1 - sizeof kSeed - 1] = sizeof kSeed + 2;
  seal_e00(e, t);
  TEST_ASSERT_TRUE(v.find(m.id, 36, &f) == Err::NotFound);
}

namespace kalit {
/// vault.h dagi friend: read_slot'ni bevosita chaqiradi.
struct VaultTestPeer {
  using Plain = Vault::Plain;
  static bool read_slot(Vault& v, int slot, Plain* out) { return v.read_slot(slot, out); }
};
}  // namespace kalit

/// `p` ning hamma baytlari nolmi.
static bool all_zero(const void* p, size_t n) {
  const uint8_t* b = static_cast<const uint8_t*>(p);
  return std::all_of(b, b + n, [](uint8_t x) { return x == 0; });
}

void test_rejected_record_leaves_no_plaintext_in_out() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  AddParams a = params("example.com", "ali", "pw-123456789");
  a.note = "maxfiy eslatma";
  a.totp = kSeed;
  a.totp_len = sizeof kSeed;
  a.no_fill_confirm = true;
  EntryMeta m;
  TEST_ASSERT_TRUE(v.add(a, &m) == Err::Ok);
  const std::vector<uint8_t> good = open_e00(e);
  VaultTestPeer::Plain p;
  // 1) oxirgi bayroq bayti yaroqsiz: barcha maydonlar o'qilgandan keyin rad
  std::vector<uint8_t> flag = good;
  flag.back() = 2;
  seal_e00(e, flag);
  memset(&p, 0xAA, sizeof p);
  TEST_ASSERT_FALSE(VaultTestPeer::read_slot(v, 0, &p));
  TEST_ASSERT_TRUE_MESSAGE(all_zero(&p, sizeof p), "trailer");
  // 2) username uzunligi chegaradan katta: site nusxalangandan keyin rad
  std::vector<uint8_t> user = good;
  const size_t at = 36 + 8 + 2 + strlen("example.com");
  user[at] = 0xff;
  user[at + 1] = 0xff;
  seal_e00(e, user);
  memset(&p, 0xAA, sizeof p);
  TEST_ASSERT_FALSE(VaultTestPeer::read_slot(v, 0, &p));
  TEST_ASSERT_TRUE_MESSAGE(all_zero(&p, sizeof p), "field");
  // 3) juda qisqa ochiq matn: hali hech narsa nusxalanmagan, baribir nollanadi
  seal_e00(e, std::vector<uint8_t>(good.begin(), good.begin() + 40));
  memset(&p, 0xAA, sizeof p);
  TEST_ASSERT_FALSE(VaultTestPeer::read_slot(v, 0, &p));
  TEST_ASSERT_TRUE_MESSAGE(all_zero(&p, sizeof p), "short");
  // yaroqli yozuv o'qiladi
  seal_e00(e, good);
  TEST_ASSERT_TRUE(VaultTestPeer::read_slot(v, 0, &p));
  TEST_ASSERT_EQUAL_STRING("pw-123456789", p.password);
  p.scrub();
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_factory_onboard_unlock_cycle);
  RUN_TEST(test_onboard_rejects_short_master_password);
  RUN_TEST(test_state_survives_reboot);
  RUN_TEST(test_flash_holds_neither_master_password_nor_plaintext_password);
  RUN_TEST(test_credential_round_trip_after_reboot);
  RUN_TEST(test_generated_password_has_requested_length_and_charset);
  RUN_TEST(test_ten_wrong_passwords_wipe_everything);
  RUN_TEST(test_attempt_counter_is_persisted_before_verification);
  RUN_TEST(test_correct_password_resets_the_counter);
  RUN_TEST(test_limits_capacity_entry_and_metadata_budget);
  RUN_TEST(test_remove_frees_the_slot_and_lock_hides_entries);
  RUN_TEST(test_wipe_erases_chk_and_salt_before_anything_else);
  RUN_TEST(test_missing_attempt_counter_fails_closed);
  RUN_TEST(test_zero_attempts_wipes_without_trying_the_password);
  RUN_TEST(test_failed_counter_write_blocks_the_attempt);
  RUN_TEST(test_change_master_switches_key_and_cleans_staging);
  RUN_TEST(test_change_master_crash_before_commit_keeps_old_vault);
  RUN_TEST(test_change_master_crash_midway_through_commit_rolls_forward);
  RUN_TEST(test_change_master_staging_failure_leaves_vault_untouched);
  RUN_TEST(test_verify_master_counts_attempts_and_wipes);
  RUN_TEST(test_secret_entry_round_trip_and_rules);
  RUN_TEST(test_kind_survives_reboot_and_change_master);
  RUN_TEST(test_legacy_record_without_kind_loads_as_web);
  RUN_TEST(test_capacity_counts_both_kinds);
  RUN_TEST(test_full_vault_survives_reload_change_master_and_remove_reuses_slot);
  RUN_TEST(test_updated_at_comes_from_host_time);
  RUN_TEST(test_note_roundtrip_update_clear_and_survives_change_master);
  RUN_TEST(test_note_limits_and_legacy_records_without_note);
  RUN_TEST(test_nine_failures_then_success_resets_and_tenth_failure_is_the_wipe);
  RUN_TEST(test_attempts_survive_reboot_and_reload_never_refills_the_counter);
  RUN_TEST(test_power_cut_after_every_counter_write_still_burns_the_attempt);
  RUN_TEST(test_power_cut_after_successful_verify_keeps_counter_decremented_not_reset_early);
  RUN_TEST(test_failed_reset_write_after_correct_password_does_not_unlock_or_loosen);
  RUN_TEST(test_oversized_and_empty_passwords_are_counted_not_free_probes);
  RUN_TEST(test_verify_master_on_locked_vault_is_refused_without_counting);
  RUN_TEST(test_unlock_counter_is_shared_with_verify_master_and_wipe_is_total);
  RUN_TEST(test_wipe_then_onboard_new_vault_has_no_trace_of_the_old_one);
  RUN_TEST(test_interrupted_wipe_leftovers_are_purged_on_onboard);
  RUN_TEST(test_wipe_while_change_master_staging_exists_leaves_nothing);
  RUN_TEST(test_audit_flags_duplicates_and_weak_passwords);
  RUN_TEST(test_audit_duplicates_need_exact_password_equality);
  RUN_TEST(test_audit_pages_with_cursor_and_summary_stays_global);
  RUN_TEST(test_audit_requires_unlocked_vault);
  RUN_TEST(test_audit_empty_vault_and_after_delete);
  RUN_TEST(test_add_with_pin_and_no_symbol_and_passphrase_generators);
  RUN_TEST(test_add_rejects_invalid_generator_params_before_writing);
  RUN_TEST(test_explicit_password_ignores_generator_params);
  RUN_TEST(test_fill_confirm_defaults_on_and_legacy_records_require_it);
  RUN_TEST(test_unflagged_record_bytes_unchanged);
  RUN_TEST(test_fill_confirm_flag_survives_reboot_change_master_and_update);
  RUN_TEST(test_fill_confirm_rules);
  RUN_TEST(test_corrupt_fill_confirm_trailer_rejects_record);
  RUN_TEST(test_rejected_record_leaves_no_plaintext_in_out);
  return UNITY_END();
}
