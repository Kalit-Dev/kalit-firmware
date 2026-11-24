#pragma once
// ESP32 (Arduino) HAL.
#ifdef ARDUINO
#include <Arduino.h>
#include <Preferences.h>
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

/// NVS (Preferences) — namespace "kalit". Kalitlar <= 15 belgi.
struct NvsStore : Store {
  bool begin();
  bool get(const char* key, uint8_t* buf, size_t cap, size_t* n) override;
  bool put(const char* key, const uint8_t* buf, size_t n) override;
  void erase(const char* key) override;
  void eraseAll() override;

 private:
  Preferences prefs_;
};

/// Apparat RNG. begin() SAR ADC shovqin manbasini yoqadi (Wi-Fi/BT o'chiq bo'lganda ham haqiqiy tasodifiylik).
struct EspRng : Rng {
  void begin();
  void fill(uint8_t* buf, size_t n) override;
};

/// BOOT tugmasi: 30 ms dan qisqa = shovqin, <800 ms = Short (qo'yib yuborilganda), >=800 ms = Long (darhol).
struct BootButton : Button {
  explicit BootButton(int pin) : pin_(pin) {}
  void begin();
  Press poll() override;

 private:
  enum class S { Idle, Held, WaitRelease };
  int pin_;
  S state_ = S::Idle;
  uint32_t since_ = 0;
};

struct GpioLed : Led {
  explicit GpioLed(int pin) : pin_(pin) {}
  void begin();
  void set(bool on) override;

 private:
  int pin_;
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
