#include <unity.h>
#include <algorithm>
#include <string.h>
#include <string>
#include "../support/fakes.h"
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
  TEST_ASSERT_TRUE(v.onboard("short", 5) == Err::InvalidState);
  TEST_ASSERT_TRUE(v.state() == Vault::State::Factory);
}

void test_state_survives_reboot() {
  Env e;
  {
    Vault v(e.store, e.rng);
    v.onboard(kMaster, strlen(kMaster));
  }
  Vault again(e.store, e.rng);
  TEST_ASSERT_TRUE(again.state() == Vault::State::Locked);
  TEST_ASSERT_TRUE(again.unlock(kMaster, strlen(kMaster)) == Err::Ok);
}

void test_flash_holds_neither_master_password_nor_plaintext_password() {
  Env e;
  Vault v(e.store, e.rng);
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
    v.onboard(kMaster, strlen(kMaster));
    TEST_ASSERT_TRUE(v.add(params("example.com", "ali", "pw-123456789"), &m) == Err::Ok);
  }
  Vault v(e.store, e.rng);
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
    v.onboard(kMaster, strlen(kMaster));
    v.lock();
  }
  e.store.crash_after_put = "att";  // elektr o'chishi: hisoblagich yozilgach, tekshiruvdan OLDIN
  {
    Vault v(e.store, e.rng);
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
  TEST_ASSERT_EQUAL(9, after.attempts_left());  // 10 emas: kamaytirish yozilgan edi
}

void test_correct_password_resets_the_counter() {
  Env e;
  Vault v(e.store, e.rng);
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
  v.onboard(kMaster, strlen(kMaster));
  EntryMeta m;
  for (int i = 0; i < 32; i++) {
    std::string site = "s" + std::to_string(i) + ".example.com";
    TEST_ASSERT_TRUE(v.add(params(site.c_str(), "u", "pw-123456789"), &m) == Err::Ok);
  }
  TEST_ASSERT_TRUE(v.add(params("extra.example.com", "u", "pw-123456789"), &m) == Err::InvalidState);

  Env e2;
  Vault v2(e2.store, e2.rng);
  v2.onboard(kMaster, strlen(kMaster));
  std::string longuser(200, 'u');  // site + username + title > 160
  TEST_ASSERT_TRUE(v2.add(params("example.com", longuser.c_str(), "pw-123456789"), &m) == Err::InvalidState);
}

void test_remove_frees_the_slot_and_lock_hides_entries() {
  Env e;
  Vault v(e.store, e.rng);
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
  return UNITY_END();
}
