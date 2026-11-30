#pragma once
// Parollar ombori. Flash'da faqat: tuz, tekshiruv qiymati (HMAC), urinishlar hisoblagichi va
// ChaChaPoly bilan shifrlangan yozuvlar. Master parol va ochiq parollar hech qachon yozilmaydi.
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "crypto.h"
#include "err.h"
#include "generator.h"
#include "hal.h"
#include "totp.h"

namespace kalit {

constexpr size_t kMaxEntries = 256;
constexpr size_t kMaxSite = 256, kMaxUser = 256, kMaxTitle = 64, kMaxPassword = 512;
/// Maxfiy eslatma (v0.8): UTF-8 bayt. LIST'da yo'q (faqat has_note); faqat GET_NOTE (tugma tasdig'i bilan) qaytaradi.
constexpr size_t kMaxNote = 1024;
/// Flash'dagi bitta shifrlangan yozuvning eng katta hajmi: nonce, ochiq matn (barcha maydonlar va bayroq), AEAD tegi.
constexpr size_t kBlobMax = 8 + 2 * 6 + 36 + kMaxSite + kMaxUser + kMaxTitle + kMaxPassword + 2 + kMaxNote + 1 +
                            totp::kMaxSeed + 1 + 8 + crypto::kTagLen + 16;
/// site+username+title yig'indisi shu chegaradan oshmasin: LIST sahifasi (kListPage ta yozuv) 8 KiB kadrga sig'sin.
constexpr size_t kMetaBudget = 160;
/// LIST bir javobda eng ko'pi bilan shuncha yozuv qaytaradi (kListPage * eng katta meta < 8 KiB).
constexpr size_t kListPage = 16;
constexpr int kMaxAttempts = 10;
constexpr size_t kMinMaster = 12, kMaxMaster = 128;

/// web = domenga bog'langan (autofill); secret = domensiz sir (Wi-Fi, E-IMZO, server): faqat REVEAL_SECRET.
enum class EntryKind : uint8_t { Web = 0, Secret = 1 };

struct EntryMeta {
  char id[37];
  EntryKind kind;
  char site[kMaxSite + 1];
  char username[kMaxUser + 1];
  char title[kMaxTitle + 1];
  uint64_t updated_at;  // unix soniya; qurilmada RTC yo'q: host `now` yuboradi, yubormasa 0
  bool has_note;        // eslatma matni meta'da emas (LIST kadriga sig'maydi va maxfiy)
  bool has_totp;        // TOTP seed biriktirilgan (v0.9); seed o'zi hech qachon qurilmadan chiqmaydi
  bool no_fill_confirm;  // v0.12: autofill tugmasiz (faqat web). Teskari nom: nol / eski yozuv = tasdiq so'raladi
};

/// audit() natijasi: faqat id va bayroqlar (parol/xesh yo'q).
struct AuditItem {
  char id[37];
  bool duplicate;
  bool weak;
};
struct AuditSummary {
  size_t total = 0;       // yozuvlar soni
  size_t duplicates = 0;  // takroriy parolga ega yozuvlar soni (guruhlarda)
  size_t weak = 0;
};
/// AUDIT_PASSWORDS bir javobda eng ko'pi bilan shuncha bayroqli yozuv qaytaradi (~60 bayt/yozuv < 8 KiB kadr).
constexpr size_t kAuditPage = 64;

struct AddParams {
  EntryKind kind = EntryKind::Web;
  const char* site = "";  // secret: bo'sh
  const char* username = "";  // secret: bo'sh bo'lishi mumkin
  const char* title = "";     // web: "" = yo'q; secret: majburiy 1..64
  const char* password = nullptr;  // nullptr = qurilma generatsiya qiladi (HW RNG)
  size_t generate_length = 20;
  uint8_t gen_charset = kCharAll;  // generator: kChar* bayroqlari (generator.h)
  size_t gen_words = 0;            // > 0: diceware passphrase (generate_length/gen_charset e'tiborsiz)
  const char* note = "";  // ixtiyoriy, <= kMaxNote bayt
  uint64_t now = 0;  // host vaqti (unix s); 0 = noma'lum
  const uint8_t* totp = nullptr;  // xom seed, totp::kMinSeed..kMaxSeed bayt (v0.9); nullptr = yo'q
  size_t totp_len = 0;
  bool no_fill_confirm = false;  // v0.12: true faqat web yozuvda mumkin
};

/// null = o'zgarmaydi. title "" = nomni tozalash. Sayt (origin) o'zgarmas.
struct UpdateParams {
  const char* title = nullptr;
  const char* username = nullptr;
  const char* password = nullptr;
  const char* note = nullptr;  // "" = eslatmani o'chirish
  bool has_now = false;  // true bo'lsa updated_at = now
  uint64_t now = 0;
  bool has_totp = false;  // true: seed o'zgaradi; totp_len == 0 = o'chirish (v0.9)
  const uint8_t* totp = nullptr;
  size_t totp_len = 0;
  bool has_fill_confirm = false;  // true: autofill tasdig'i sozlamasi o'zgaradi (v0.12)
  bool fill_confirm = true;       // false = o'chirish; yoqiq yozuvda boshqa o'zgarish bilan birga kelmaydi
};

class Vault {
 public:
  enum class State { Factory, Locked, Unlocked };

  Vault(Store& store, Rng& rng);

  /// Doimiy xotiradan holatni o'qiydi. Konstruktorda EMAS: ESP32'da global Device NVS begin()'dan oldin quriladi.
  void load();

  State state() const { return state_; }
  int attempts_left() const;
  size_t count() const;

  Err onboard(const char* pw, size_t n);
  /// Zavod holati: avval tekshiruv qiymati va tuz, keyin hamma narsa o'chadi. Doim Err::Wiped qaytaradi.
  Err wipe();
  /// Hisoblagich tekshiruvdan OLDIN kamayadi va yoziladi; yozilmasa Err::Internal (cheksiz urinish yo'q).
  /// Hisoblagich 0 yoki yo'q bo'lsa parol tekshirilmaydi: darhol Err::Wiped (fail-closed).
  Err unlock(const char* pw, size_t n);
  void lock();
  /// Ochiq vault'da joriy master parolni tekshiradi (UNLOCK bilan bir xil urinish hisoblagichi; 10-xatoda Err::Wiped).
  Err verify_master(const char* pw, size_t n);
  /// Yangi tuz bilan qayta shifrlaydi (barcha yozuvlar, atomik; vault.cpp'dagi izohga qarang). Oldin verify_master chaqiring.
  Err change_master(const char* new_pw, size_t n);

  /// Ochiq yozuvlar bo'ylab: cursor 0 dan boshlanadi. Qulflangan bo'lsa false.
  bool next(size_t* cursor, EntryMeta* out);
  /// Parol sog'lig'i auditi: ochiq parollar qurilmadan chiqmaydi. Takror = kalitli (bir martalik tasodifiy kalit) qisqa
  /// xesh tengligi; zaif = strength.h entropiyasi < kWeakBits. Faqat bayroqli yozuvlar (slot >= cursor, <= max) qaytadi.
  /// summary butun vault bo'yicha. next_cursor: davomi bor bo'lsa true (cursor'ga shuni bering).
  Err audit(size_t cursor, AuditItem* items, size_t max, size_t* n_items, size_t* next_cursor, bool* more,
            AuditSummary* summary);
  Err find(const char* id, size_t n, EntryMeta* out);
  /// add() ning oldindan tekshiruvi (tasdiqdan oldin chaqiriladi).
  Err check_add(const AddParams& p) const;
  Err add(const AddParams& p, EntryMeta* out);
  /// Eslatma matni (tasdiqdan keyin chaqiring). Eslatma yo'q bo'lsa Err::InvalidState.
  Err note(const char* id, size_t n, char* out, size_t cap);
  Err credential(const char* id, size_t n, char* user, size_t ucap, char* pass, size_t pcap);
  /// Tasdiqdan oldin tekshiradi (id topiladi, hajm chegarasi); cur = joriy meta.
  Err check_update(const char* id, size_t n, const UpdateParams& u, EntryMeta* cur);
  Err update(const char* id, size_t n, const UpdateParams& u, EntryMeta* out);
  /// TOTP seed'ini o'qiydi (faqat qurilma ichida kod hisoblash uchun). Seed yo'q = InvalidState. `meta` ixtiyoriy.
  Err totp_seed(const char* id, size_t n, uint8_t seed[totp::kMaxSeed], size_t* seed_len, EntryMeta* meta);
  Err remove(const char* id, size_t n);

 private:
  /// Bitta yozuvning ochiq matni (faqat RAMda, ishlatib bo'lingach scrub()).
  struct Plain {
    EntryMeta meta;
    char password[kMaxPassword + 1];
    char note[kMaxNote + 1];
    uint8_t totp[totp::kMaxSeed];  // meta.has_totp bo'lsa totp_len bayt amal qiladi
    size_t totp_len;
    void scrub() {
      memset(password, 0, sizeof password);
      memset(note, 0, sizeof note);
      memset(totp, 0, sizeof totp);
      totp_len = 0;
    }
  };
  friend struct VaultTestPeer;  // faqat test/test_vault: read_slot'ni bevosita tekshirish uchun (prod'da aniqlanmagan)
  Err locate(const char* id, size_t n, int* slot);
  bool read_slot(int slot, Plain* out);
  bool write_slot(int slot, const Plain& p, const uint8_t* key_enc, bool staged);
  Err check_password(const char* pw, size_t n, uint8_t enc[32]);
  bool commit_migration();
  void discard_staging();
  void recover_migration();

  Store& store_;
  Rng& rng_;
  State state_ = State::Factory;
  bool used(int slot) const { return occupied_[slot >> 3] & (1u << (slot & 7)); }
  void mark(int slot, bool on);
  uint8_t occupied_[(kMaxEntries + 7) / 8] = {0};
  uint8_t enc_[32] = {0};
};

}  // namespace kalit
