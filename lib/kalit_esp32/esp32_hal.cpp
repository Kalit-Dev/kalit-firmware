#ifdef ARDUINO
#include "esp32_hal.h"
#include <esp_system.h>
#include <esp_flash_encrypt.h>
#include <esp_secure_boot.h>
#include <esp_partition.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <string.h>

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

// "kvault": Arduino'ning standart "nvs" bo'limi (20 KB) 256 yozuvga yetmaydi, shuning uchun vault doim alohida katta
// bo'limda va xom nvs_* API bilan. Arduino initArduino() "nvs"ni o'zi ochadi (xato bo'lsa o'chirib tashlaydi) — unga TEGMAYMIZ.
// Secure rejimda bo'lim shifrlangan (flash encryption + nvs_keys); standart rejimda oddiy.
static const char* kVaultPart = "kvault";

[[maybe_unused]] static bool blank_raw(const esp_partition_t* p) {
  uint8_t b[64];
  for (size_t off = 0; off < p->size; off += sizeof b) {
    size_t n = p->size - off < sizeof b ? p->size - off : sizeof b;
    if (esp_partition_read_raw(p, off, b, n) != ESP_OK) return false;
    for (size_t i = 0; i < n; i++)
      if (b[i] != 0xFF) return false;
  }
  return true;
}

static bool open_vault(uint32_t* h, const char** fail) {
  esp_err_t err = nvs_open_from_partition(kVaultPart, "kalit", NVS_READWRITE, (nvs_handle_t*)h);
  if (err != ESP_OK) {
    *fail = "NVS OPEN";
    return false;
  }
  return true;
}

bool NvsStore::begin() {
  secure_ok_ = false;
  ready_ = false;
  fail_ = nullptr;
  const esp_partition_t* vault =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, kVaultPart);
  if (!vault) {
    fail_ = "NO PARTITION";  // eski partitions.csv: to'liq flash kerak (docs/FLASHING.md)
    return false;
  }
#ifndef KALIT_SECURE_STORAGE
  // Bo'sh/yangi bo'lim nvs_flash_init_partition'da o'zi tayyorlanadi. Boshqa xatoda bo'limni O'CHIRMAYMIZ (vault bor bo'lishi mumkin).
  if (nvs_flash_init_partition(kVaultPart) != ESP_OK) {
    fail_ = "NVS INIT";
    return false;
  }
  if (!open_vault(&h_, &fail_)) return false;
  ready_ = true;
  return true;
#else
#ifndef KALIT_SECURE_DEV_NO_FE
  if (!esp_flash_encryption_enabled()) {
    fail_ = "NO FLASH ENC";
    return false;
  }
#endif
  const esp_partition_t* keys =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS, nullptr);
  if (!keys) {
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
  if (!open_vault(&h_, &fail_)) return false;
  ready_ = true;
  secure_ok_ = true;
  return true;
#endif
}

bool NvsStore::get(const char* key, uint8_t* buf, size_t cap, size_t* n) {
  if (!ready_) return false;
  size_t len = 0;
  if (nvs_get_blob(h_, key, nullptr, &len) != ESP_OK || len == 0 || len > cap) return false;
  if (nvs_get_blob(h_, key, buf, &len) != ESP_OK) return false;
  *n = len;
  return true;
}

bool NvsStore::put(const char* key, const uint8_t* buf, size_t n) {
  if (!ready_) return false;
  return nvs_set_blob(h_, key, buf, n) == ESP_OK && nvs_commit(h_) == ESP_OK;
}

void NvsStore::erase(const char* key) {
  if (!ready_) return;
  nvs_erase_key(h_, key);
  nvs_commit(h_);
}

void NvsStore::eraseAll() {
  if (!ready_) return;
  nvs_erase_all(h_);
  nvs_commit(h_);
}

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
