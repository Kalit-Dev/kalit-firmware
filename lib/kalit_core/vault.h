#pragma once
// Parollar ombori. Flash'da faqat: tuz, tekshiruv qiymati (HMAC), urinishlar hisoblagichi va
// ChaChaPoly bilan shifrlangan yozuvlar. Master parol va ochiq parollar hech qachon yozilmaydi.
#include <stddef.h>
#include <stdint.h>
#include "err.h"
#include "hal.h"

namespace kalit {

constexpr size_t kMaxEntries = 32;
constexpr size_t kMaxSite = 256, kMaxUser = 256, kMaxTitle = 64, kMaxPassword = 512;
/// site+username+title yig'indisi shu chegaradan oshmasin: LIST javobi 8 KiB kadrga sig'sin.
constexpr size_t kMetaBudget = 160;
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
  uint64_t updated_at;  // qurilmada RTC yo'q: hozircha 0
};

struct AddParams {
  EntryKind kind = EntryKind::Web;
  const char* site = "";  // secret: bo'sh
  const char* username = "";  // secret: bo'sh bo'lishi mumkin
  const char* title = "";     // web: "" = yo'q; secret: majburiy 1..64
  const char* password = nullptr;  // nullptr = qurilma generatsiya qiladi (HW RNG)
  size_t generate_length = 20;
};

/// null = o'zgarmaydi. title "" = nomni tozalash. Sayt (origin) o'zgarmas.
struct UpdateParams {
  const char* title = nullptr;
  const char* username = nullptr;
  const char* password = nullptr;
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
  Err find(const char* id, size_t n, EntryMeta* out);
  /// add() ning oldindan tekshiruvi (tasdiqdan oldin chaqiriladi).
  Err check_add(const AddParams& p) const;
  Err add(const AddParams& p, EntryMeta* out);
  Err credential(const char* id, size_t n, char* user, size_t ucap, char* pass, size_t pcap);
  /// Tasdiqdan oldin tekshiradi (id topiladi, hajm chegarasi); cur = joriy meta.
  Err check_update(const char* id, size_t n, const UpdateParams& u, EntryMeta* cur);
  Err update(const char* id, size_t n, const UpdateParams& u, EntryMeta* out);
  Err remove(const char* id, size_t n);

 private:
  struct Plain;
  Err wipe();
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
  uint32_t occupied_ = 0;
  uint8_t enc_[32] = {0};
};

}  // namespace kalit
