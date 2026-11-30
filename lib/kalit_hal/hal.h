#pragma once
// Apparatga bog'liq bo'lmagan interfeyslar. kalit_core faqat shularni ishlatadi.
#include <stddef.h>
#include <stdint.h>

namespace kalit {

struct Link {
  /// Bloklamaydi: mavjud baytlarni o'qiydi, yo'q bo'lsa 0 qaytaradi.
  virtual size_t read(uint8_t* buf, size_t cap) = 0;
  virtual void write(const uint8_t* buf, size_t n) = 0;
  virtual ~Link() = default;
};

struct Rng {
  virtual void fill(uint8_t* buf, size_t n) = 0;
  virtual ~Rng() = default;
};

/// Doimiy kalit-qiymat xotira (ESP32'da NVS).
struct Store {
  virtual bool get(const char* key, uint8_t* buf, size_t cap, size_t* n) = 0;
  virtual bool put(const char* key, const uint8_t* buf, size_t n) = 0;
  virtual void erase(const char* key) = 0;
  virtual void eraseAll() = 0;
  /// Zavod holati: hammasini o'chiradi va eski baytlar xotirada qolmasligini ta'minlaydi (ESP32: bo'lim jismonan
  /// o'chiriladi). false = to'liq o'chirib bo'lmadi. Standart: eraseAll().
  virtual bool purge() {
    eraseAll();
    return true;
  }
  virtual ~Store() = default;
};

enum class Press { None, Short, Long };

struct Button {
  virtual Press poll() = 0;  // hodisani bir marta qaytaradi
  virtual bool down() = 0;   // hozir bosilganmi (xom holat; zavod holati harakati uchun)
  virtual ~Button() = default;
};

struct Clock {
  virtual uint32_t ms() = 0;
  virtual void delay_ms(uint32_t ms) = 0;  // kutish tsikllarida CPU/watchdog uchun
  virtual ~Clock() = default;
};

/// Tashxis log'i (ASCII, bir qator). ESP32'da Serial, native'da stderr. Kadr oqimidan CRC bilan ajratiladi.
struct Log {
  virtual void line(const char* text) = 0;
  virtual ~Log() = default;
};

/// Ekran (OLED). Joylashuv (layout) apparat tomonida; core faqat nimani ko'rsatishni aytadi.
/// Matnlar ixtiyoriy UTF-8 bo'lishi mumkin: HAL ularni xavfsiz ko'rsatishi (ASCII'ga tozalash, kesish) shart.
enum class Notice { Info, Ok, Reject, Timeout };

struct Display {
  /// Yuklanish bosqichi (haqiqiy init qadamlari): stage = qisqa ASCII nom, pct = 0..100. Animatsiya uchun bloklashi mumkin (qisqa).
  virtual void boot(const char* stage, uint8_t pct) { (void)stage; (void)pct; }
  /// Asosiy tsikldan tez-tez chaqiriladi: kutish/xabar animatsiyasi kadri. Kadr tezligini HAL o'zi cheklaydi.
  virtual void tick(uint32_t now_ms) { (void)now_ms; }
  /// Tasdiq kutilayotganda chaqiriladi: elapsed/total = qolgan vaqt chizig'i uchun.
  virtual void confirm_tick(uint32_t elapsed_ms, uint32_t total_ms) { (void)elapsed_ms; (void)total_ms; }
  /// Kutish holati ("KALIT" / tayyor).
  virtual void idle() = 0;
  /// Tasdiq so'rovi. action: "fill"|"save"|"update"|"delete"|"unconfirm"|"reveal"|"totp"|"master"|"revoke"|"export"|
  /// "import"|"restore"|"pair". site/username/code null bo'lishi mumkin.
  /// action "unconfirm" (v0.12): yozuvning autofill tasdig'ini o'chirish (ADD yoki UPDATE) — sayt va login ko'rsatiladi.
  /// action "pairverify" (v0.11): pairing kodini (2 xona) kompyuterda tanlash — code katta, "Kompyuterda tanlang",
  /// sarlavha "KODNI TANLANG", tugma yo'riqnomasi YO'Q (tugma o'qilmaydi). Taymer (kPairVerifyTimeoutMs) tick() orqali
  /// chiziladi, confirm_tick chaqirilmaydi.
  /// action "factory": zavod holati so'rovi (tugma harakati bilan ochiladi, host so'ramaydi). Boshqaruvi boshqacha:
  /// qo'yib yuborib 3 s ushlash = qabul, qisqa bosish = rad. site/username/code null.
  /// action "pair": match=true dan keyingi tugma bosqichi — sarlavha "YANGI KOMPYUTER", code katta, odatdagi tugma
  /// yo'riqnomasi. Qisqa bosishdan keyin notice("Ulandi").
  virtual void ask(const char* action, const char* site, const char* username, const char* code) = 0;
  /// Qisqa xabar ("Qabul qilindi", "Rad etildi", ...).
  virtual void notice(const char* text) = 0;
  /// Turli xabar (ikonka bilan). Standart: ikonkasiz notice(text).
  virtual void notice(const char* text, Notice kind) { (void)kind; notice(text); }
  /// v0.12: tugmasiz fill signali — qaysi sayt va login uchun parol berilgani. Bloklamaydi; core ~kSilentNoticeMs dan
  /// keyin idle() chaqiradi. Standart: notice(site).
  virtual void autofill(const char* site, const char* username) { (void)username; notice(site); }
  virtual ~Display() = default;
};

struct Led {
  virtual void set(bool on) = 0;
  virtual ~Led() = default;
};

/// Ixtiyoriy buzzer: set(true) = ovoz yoqilgan.
struct Buzzer {
  virtual void set(bool on) = 0;
  /// Foydalanuvchi rad etganda (uzoq bosish) alohida ohang. Qisqa vaqt bloklashi mumkin.
  virtual void rejected() {}
  /// v0.12: tugmasiz fill signali — bitta qisqa chiyillash (~kChirpMs, bloklaydi).
  virtual void chirp() {}
  virtual ~Buzzer() = default;
};

}  // namespace kalit
