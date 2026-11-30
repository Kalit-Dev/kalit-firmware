#pragma once
// Native (host kompyuter) HAL: interop testi va qurilmasiz ishga tushirish uchun.
// Link = stdin/stdout (COBS kadrlari), Log = stderr, Store = papkadagi fayllar.
#include <chrono>
#include <string>
#include "hal.h"

namespace kalit {
namespace native {

/// Tasdiq guard'idan (500 ms) keyin bosish uchun kutish.
constexpr uint32_t kGuardWaitMs = 600;

struct StdioLink : Link {
  bool eof = false;
  size_t read(uint8_t* buf, size_t cap) override;
  void write(const uint8_t* buf, size_t n) override;
};

struct StderrLog : Log {
  void line(const char* text) override;
};

struct FileStore : Store {
  explicit FileStore(std::string dir);
  bool get(const char* key, uint8_t* buf, size_t cap, size_t* n) override;
  bool put(const char* key, const uint8_t* buf, size_t n) override;
  void erase(const char* key) override;
  void eraseAll() override;

 private:
  std::string path(const char* key) const;
  std::string dir_;
};

struct OsRng : Rng {
  void fill(uint8_t* buf, size_t n) override;
};

struct SteadyClock : Clock {
  uint32_t ms() override;
  void delay_ms(uint32_t ms) override;
};

struct NullLed : Led {
  void set(bool) override {}
};

/// --auto-confirm: tasdiq so'ralganda guard'dan keyin avtomatik qisqa (accept) yoki uzoq (reject) bosish.
struct AutoButton : Button {
  AutoButton(Clock& clock, Press press) : clock_(clock), press_(press) {}
  Press poll() override;
  bool down() override { return false; }  // interop binari zavod holati harakatini bajarmaydi

 private:
  Clock& clock_;
  Press press_;
  bool armed_ = false;
  uint32_t armed_at_ = 0;
};

}  // namespace native
}  // namespace kalit
