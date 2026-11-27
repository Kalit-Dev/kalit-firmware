#pragma once
// CBOR'ning kichik qismi: map, array, text, uint, bool, null. Faqat aniq (definite) uzunliklar.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace kalit {

class CborWriter {
 public:
  CborWriter(uint8_t* buf, size_t cap) : buf_(buf), cap_(cap) {}
  void map(size_t n) { head(5, n); }
  void array(size_t n) { head(4, n); }
  void text(const char* s) { text(s, strlen(s)); }
  void text(const char* s, size_t n);
  void bytes(const uint8_t* p, size_t n);
  void uint(uint64_t v) { head(0, v); }
  void boolean(bool v) { byte(v ? 0xf5 : 0xf4); }
  void null() { byte(0xf6); }
  bool ok() const { return ok_; }
  size_t size() const { return len_; }

 private:
  void byte(uint8_t b);
  void head(uint8_t major, uint64_t arg);
  uint8_t* buf_;
  size_t cap_, len_ = 0;
  bool ok_ = true;
};

/// Kirish buferiga ko'rsatkich (nusxa emas): bufer tirik turguncha amal qiladi.
struct Str {
  const uint8_t* p = nullptr;
  size_t n = 0;
  bool set() const { return p != nullptr; }
  bool eq(const char* s) const { return p && n == strlen(s) && memcmp(p, s, n) == 0; }
};

struct Request {
  bool has_id = false;
  uint32_t id = 0;
  Str cmd;
  // Ma'lum parametrlar (boshqa kalitlar tashlab ketiladi)
  Str origin, site, username, title, password, master_password, entry_id, old_password, new_password, kind;
  Str note;  // text (v0.8): ADD_ENTRY / UPDATE_ENTRY
  Str passphrase;    // text (EXPORT_BEGIN / RESTORE_BEGIN)
  Str salt, blob;    // bytes (RESTORE_BEGIN / RESTORE_ENTRY)
  Str totp;          // bytes (v0.9): TOTP seed; set() && n == 0 = o'chirish (UPDATE_ENTRY)
  bool has_iter = false, has_index = false;
  uint32_t iter = 0, index = 0;  // katta qiymat 0xffffffff ga qisqartiriladi (qurilmada INVALID_STATE)
  bool has_slot = false;
  uint32_t slot = 0;
  bool has_count = false;
  uint32_t count = 0;
  bool has_now = false;  // host vaqti, unix soniya (v0.7): ADD/UPDATE/RESTORE_ENTRY yozuvga updatedAt qo'yadi
  uint64_t now = 0;
  bool has_cursor = false;  // LIST sahifasi (v0.7)
  uint32_t cursor = 0;
  bool has_generate_length = false;
  uint32_t generate_length = 0;
  bool has_charset = false;  // generator belgilar bayroqlari (kChar*), v0.10
  uint32_t charset = 0;
  bool has_words = false;  // diceware so'zlar soni, v0.10
  uint32_t words = 0;
  bool has_match = false, match = false;  // PAIR_VERIFY {match: bool}, v0.11
  // ADD/UPDATE_ENTRY {fillConfirm: bool}, v0.12. Yo'q bo'lsa: ADD — tasdiq so'raladi (true), UPDATE — o'zgarmaydi.
  bool has_fill_confirm = false, fill_confirm = true;
  Str purpose;  // text (v0.12): GET_CREDENTIAL {purpose: "fill"}
};

/// {i, c, p} so'rovini ajratadi (kalit tartibi ixtiyoriy). Buzilgan/to'liq bo'lmasa false.
bool parse_request(const uint8_t* buf, size_t n, Request* out);
/// Zaxira yozuvi (ochilgan): {"s","u","p","t": text, "k": uint, "n": text?, "o": bytes?, "c": 0?}.
/// "n" (eslatma, v0.8), "o" (TOTP seed, v0.9) va "c" (autofill tasdig'i o'chirilgan, v0.12) ixtiyoriy: yo'q = eski zaxira.
/// 5..8 kalit, takror yo'q, boshqa kalit yo'q; "c" qiymati faqat 0.
struct BackupRecord {
  Str s, u, p, t, n;
  Str o;  // TOTP seed, bytes (v0.9), ixtiyoriy
  uint64_t k = 0;
  bool has_c = false;  // false = tasdiq so'raladi
  uint64_t c = 0;
};
bool parse_backup_record(const uint8_t* buf, size_t n, BackupRecord* out);
/// Handshake payload: {v:uint, name:text}.
bool parse_hello(const uint8_t* buf, size_t n, uint64_t* v, Str* name);

}  // namespace kalit
