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
  virtual ~Store() = default;
};

enum class Press { None, Short, Long };

struct Button {
  virtual Press poll() = 0;  // hodisani bir marta qaytaradi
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
struct Display {
  /// Kutish holati ("KALIT" / tayyor).
  virtual void idle() = 0;
  /// Tasdiq so'rovi. action: "pair"|"fill"|"save"|"delete". site/username/code null bo'lishi mumkin.
  virtual void ask(const char* action, const char* site, const char* username, const char* code) = 0;
  /// Qisqa xabar ("Qabul qilindi", "Rad etildi", ...).
  virtual void notice(const char* text) = 0;
  virtual ~Display() = default;
};

struct Led {
  virtual void set(bool on) = 0;
  virtual ~Led() = default;
};

}  // namespace kalit
