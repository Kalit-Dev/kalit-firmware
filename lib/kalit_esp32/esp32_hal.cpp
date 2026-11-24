#ifdef ARDUINO
#include "esp32_hal.h"
#include <esp_system.h>
#include <esp_flash_encrypt.h>
#include <esp_secure_boot.h>
#ifdef KALIT_SECURE_STORAGE
#include <esp_partition.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <string.h>
#endif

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

Protection NvsStore::protection() const {
  Protection p;
  p.flash_encrypted = esp_flash_encryption_enabled();
  p.secure_boot = esp_secure_boot_enabled();
  p.nvs_encrypted = secure_ok_;
  return p;
}

#ifndef KALIT_SECURE_STORAGE
// ---- Standart (rivojlanish) yo'li: Preferences, o'zgarishsiz ----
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

#else
// ---- Himoyalangan yo'l: "kvault" bo'limida shifrlangan NVS ----
// Arduino initArduino() standart "nvs"ni oddiy rejimda ochadi; shifrlangan bo'limni unga TEGMASLIK uchun alohida
// bo'lim va xom nvs_* API ishlatiladi. Kalit bo'limi faqat flash encryption yoqiqligida o'qiladi/yaratiladi.
static const char* kVaultPart = "kvault";

static bool blank_raw(const esp_partition_t* p) {
  uint8_t b[64];
  for (size_t off = 0; off < p->size; off += sizeof b) {
    size_t n = p->size - off < sizeof b ? p->size - off : sizeof b;
    if (esp_partition_read_raw(p, off, b, n) != ESP_OK) return false;
    for (size_t i = 0; i < n; i++)
      if (b[i] != 0xFF) return false;
  }
  return true;
}

bool NvsStore::begin() {
  secure_ok_ = false;
  fail_ = nullptr;
#ifndef KALIT_SECURE_DEV_NO_FE
  if (!esp_flash_encryption_enabled()) {
    fail_ = "NO FLASH ENC";
    return false;
  }
#endif
  const esp_partition_t* keys =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS, nullptr);
  const esp_partition_t* vault =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, kVaultPart);
  if (!keys || !vault) {
    fail_ = "NO PARTITION";
    return false;
  }
  nvs_sec_cfg_t cfg;
  esp_err_t err = ESP_FAIL;
  if (blank_raw(keys)) {
    // Kalitlar hali yo'q. Faqat vault bo'limi ham bo'sh bo'lsa yangi kalit yaratamiz; aks holda kalit yo'qolgan
    // (vault o'qib bo'lmaydi) — jimgina qayta yaratib ma'lumotni yo'q qilmaymiz.
    if (!blank_raw(vault)) {
      fail_ = "KEYS LOST";
      return false;
    }
    err = nvs_flash_generate_keys(keys, &cfg);
  } else {
    err = nvs_flash_read_security_cfg(keys, &cfg);
  }
  if (err != ESP_OK) {
    fail_ = "KEY ERR";
    return false;
  }
  err = nvs_flash_secure_init_partition(kVaultPart, &cfg);
  memset(&cfg, 0, sizeof cfg);  // kalitlar RAM'da qolmasin (NVS ichki nusxasi alohida)
  if (err != ESP_OK) {
    fail_ = "NVS INIT";
    return false;
  }
  if (nvs_open_from_partition(kVaultPart, "kalit", NVS_READWRITE, &h_) != ESP_OK) {
    fail_ = "NVS OPEN";
    return false;
  }
  secure_ok_ = true;
  return true;
}

bool NvsStore::get(const char* key, uint8_t* buf, size_t cap, size_t* n) {
  if (!secure_ok_) return false;
  size_t len = 0;
  if (nvs_get_blob(h_, key, nullptr, &len) != ESP_OK || len == 0 || len > cap) return false;
  if (nvs_get_blob(h_, key, buf, &len) != ESP_OK) return false;
  *n = len;
  return true;
}

bool NvsStore::put(const char* key, const uint8_t* buf, size_t n) {
  if (!secure_ok_) return false;
  return nvs_set_blob(h_, key, buf, n) == ESP_OK && nvs_commit(h_) == ESP_OK;
}

void NvsStore::erase(const char* key) {
  if (!secure_ok_) return;
  nvs_erase_key(h_, key);
  nvs_commit(h_);
}

void NvsStore::eraseAll() {
  if (!secure_ok_) return;
  nvs_erase_all(h_);
  nvs_commit(h_);
}
#endif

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

void GpioLed::begin() {
  pinMode(pin_, OUTPUT);
  set(false);  // aktiv-LOW LED'da ham boshlang'ich holat o'chiq
}

void GpioLed::set(bool on) { digitalWrite(pin_, (on != low_) ? HIGH : LOW); }

}  // namespace esp32
}  // namespace kalit
#endif  // ARDUINO
