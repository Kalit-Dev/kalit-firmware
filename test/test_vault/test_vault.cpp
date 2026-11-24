#include <unity.h>
#include <algorithm>
#include <string.h>
#include <string>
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

void test_limits_33rd_entry_and_metadata_budget() {
  Env e;
  Vault v(e.store, e.rng);
  v.load();
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  for (int i = 0; i < 32; i++) {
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
  for (int i = 0; i < 16; i++) {
    std::string site = "s" + std::to_string(i) + ".com", t = "t" + std::to_string(i);
    TEST_ASSERT_TRUE(v.add(params(site.c_str(), "u", "p"), &m) == Err::Ok);
    TEST_ASSERT_TRUE(v.add(secret_params(t.c_str(), "u", "p"), &m) == Err::Ok);
  }
  TEST_ASSERT_EQUAL(32, v.count());
  TEST_ASSERT_TRUE(v.add(secret_params("x", "u", "p"), &m) == Err::InvalidState);
  TEST_ASSERT_TRUE(v.add(params("x.com", "u", "p"), &m) == Err::InvalidState);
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
  RUN_TEST(test_limits_33rd_entry_and_metadata_budget);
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
  return UNITY_END();
}
