#ifdef ARDUINO
#include "esp32_hal.h"
#include <esp_system.h>

extern "C" void bootloader_random_enable(void);

namespace kalit {
namespace esp32 {

size_t UartLink::read(uint8_t* buf, size_t cap) {
  const int avail = Serial.available();
  if (avail <= 0) return 0;
  const size_t n = (size_t)avail < cap ? (size_t)avail : cap;
  return Serial.readBytes(buf, n);
}

void UartLink::write(const uint8_t* buf, size_t n) {
  Serial.write(buf, n);
  Serial.flush();
}

void SerialLog::line(const char* text) {
  Serial.println(text);
  Serial.flush();
}

bool NvsStore::begin() { return prefs_.begin("kalit", false); }

bool NvsStore::get(const char* key, uint8_t* buf, size_t cap, size_t* n) {
  const size_t len = prefs_.getBytesLength(key);
  if (len == 0 || len > cap) return false;
  if (prefs_.getBytes(key, buf, len) != len) return false;
  *n = len;
  return true;
}

bool NvsStore::put(const char* key, const uint8_t* buf, size_t n) { return prefs_.putBytes(key, buf, n) == n; }

void NvsStore::erase(const char* key) { prefs_.remove(key); }

void NvsStore::eraseAll() { prefs_.clear(); }

void EspRng::begin() { bootloader_random_enable(); }

void EspRng::fill(uint8_t* buf, size_t n) { esp_fill_random(buf, n); }

void BootButton::begin() { pinMode(pin_, INPUT_PULLUP); }

Press BootButton::poll() {
  const bool down = digitalRead(pin_) == LOW;
  const uint32_t now = millis();
  switch (state_) {
    case S::Idle:
      if (down) {
        state_ = S::Held;
        since_ = now;
      }
      return Press::None;
    case S::Held:
      if (!down) {
        state_ = S::Idle;
        return (now - since_ >= 30) ? Press::Short : Press::None;
      }
      if (now - since_ >= 800) {
        state_ = S::WaitRelease;
        return Press::Long;
      }
      return Press::None;
    case S::WaitRelease:
      if (!down) state_ = S::Idle;
      return Press::None;
  }
  return Press::None;
}

void GpioLed::begin() { pinMode(pin_, OUTPUT); }

void GpioLed::set(bool on) { digitalWrite(pin_, on ? HIGH : LOW); }

}  // namespace esp32
}  // namespace kalit
#endif  // ARDUINO
