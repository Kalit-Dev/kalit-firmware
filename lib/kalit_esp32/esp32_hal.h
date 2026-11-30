#pragma once
// ESP32 (Arduino) HAL.
#ifdef ARDUINO
#include <Arduino.h>
#include "hal.h"

namespace kalit {
namespace esp32 {

/// UART0 (USB-UART ko'prigi) orqali kadrlar. Log ham shu portga (ASCII), kadrlardan CRC bilan ajraladi.
struct UartLink : Link {
  size_t read(uint8_t* buf, size_t cap) override;
  void write(const uint8_t* buf, size_t n) override;
};

struct SerialLog : Log {
  void line(const char* text) override;
};

/// Himoya holati (faqat log uchun; protokolga chiqarilmaydi).
struct Protection {
  bool flash_encrypted;  // esp_flash_encryption_enabled()
  bool secure_boot;      // esp_secure_boot_enabled() (Arduino bootloader'i bilan odatda false)
  bool nvs_encrypted;    // vault NVS shifrlangan rejimda ochilgan
};

/// NVS — namespace "kalit". Kalitlar <= 15 belgi. Vault 256 yozuvgacha sig'ishi uchun ikkala rejimda ham katta
/// "kvault" bo'limi (partitions.csv) ishlatiladi; Arduino'ning kichik "nvs" bo'limiga TEGILMAYDI.
/// Standart: "kvault" oddiy (shifrlanmagan) NVS. -DKALIT_SECURE_STORAGE: shifrlangan NVS (XTS-AES), kalitlar "nvs_keys"da
/// (flash encryption bilan himoyalangan). Flash encryption yo'q bo'lsa begin() false qaytaradi.
struct NvsStore : Store {
  bool begin();
  /// begin() false qaytargandagi sabab (ASCII, OLED/serial uchun); aks holda nullptr.
  const char* fail_reason() const { return fail_; }
  Protection protection() const;
  bool get(const char* key, uint8_t* buf, size_t cap, size_t* n) override;
  bool put(const char* key, const uint8_t* buf, size_t n) override;
  void erase(const char* key) override;
  void eraseAll() override;
  bool purge() override;

 private:
  const char* fail_ = nullptr;
  bool ready_ = false;      // "kvault" ochilgan
  bool secure_ok_ = false;  // ... va shifrlangan rejimda
  uint32_t h_ = 0;          // nvs_handle_t
};

/// Apparat RNG. begin() SAR ADC shovqin manbasini yoqadi (Wi-Fi/BT o'chiq bo'lganda ham haqiqiy tasodifiylik).
struct EspRng : Rng {
  void begin();
  void fill(uint8_t* buf, size_t n) override;
};

/// BOOT tugmasi va ixtiyoriy tashqi tugma (ikkalasi aktiv LOW, istalgani bosilsa = bosilgan): 30 ms dan qisqa = shovqin, <800 ms = Short (qo'yib yuborilganda), >=800 ms = Long (darhol).
struct BootButton : Button {
  BootButton(int pin, int ext_pin) : pin_(pin), ext_pin_(ext_pin) {}
  void begin();
  Press poll() override;
  bool down() override;

 private:
  enum class S { Idle, Held, WaitRelease };
  int pin_;
  int ext_pin_;
  S state_ = S::Idle;
  uint32_t since_ = 0;
};

/// Onboard LED va tashqi LED (aktiv HIGH) birga yonadi: tashqi LED ulangan-ulanmaganini aniqlab bo'lmaydi.
struct GpioLed : Led {
  GpioLed(int pin, bool active_low, int ext_pin) : pin_(pin), ext_pin_(ext_pin), low_(active_low) {}
  void begin();
  void set(bool on) override;

 private:
  int pin_;
  int ext_pin_;
  bool low_;
};

/// Buzzer: ~2 kHz PWM, past duty (o'rtacha balandlik). Passiv buzzer uchun PWM shart. O'chiq holatda pin LOW.
struct GpioBuzzer : Buzzer {
  explicit GpioBuzzer(int pin) : pin_(pin) {}
  void begin();
  void set(bool on) override;
  /// Rad ohangi: pastga tushuvchi ikki nota (~0.5 s, bloklaydi).
  void rejected() override;
  /// Tugmasiz fill: bitta qisqa chiyillash (kChirpMs, bloklaydi; PWM tayyor bo'lmasa ham shuncha kutadi — LED ko'rinsin).
  void chirp() override;
  /// Yoqilish ohangi (ko'tariluvchi C-E-G-C). Bloklaydi (~0.5 s). Melodiya faqat passiv buzzerda eshitiladi.
  void play_startup();

 private:
  struct Note {
    uint16_t hz, ms;
  };
  void play(const Note* notes, size_t count);
  void tone_on(uint32_t hz);
  int pin_;
  bool on_ = false;
  bool ready_ = false;
};

/// 128x64 I2C OLED (U8g2, 0x3C). SH1106 modul bo'lsa: -DKALIT_OLED_SH1106.
struct OledDisplay : Display {
  OledDisplay(int sda, int scl);
  bool begin();
  void boot(const char* stage, uint8_t pct) override;
  void tick(uint32_t now_ms) override;
  void confirm_tick(uint32_t elapsed_ms, uint32_t total_ms) override;
  void idle() override;
  void ask(const char* action, const char* site, const char* username, const char* code) override;
  void autofill(const char* site, const char* username) override;
  void notice(const char* text) override;
  void notice(const char* text, Notice kind) override;

 struct Impl;  // oled_display.cpp ichida (yordamchi chizish funksiyalari ko'radi)

 private:
  Impl* impl_;
};

struct ArduinoClock : Clock {
  uint32_t ms() override { return millis(); }
  void delay_ms(uint32_t d) override { delay(d); }
};

}  // namespace esp32
}  // namespace kalit
#endif  // ARDUINO
