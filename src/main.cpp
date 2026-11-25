// Kalit firmware — klassik ESP32 DevKit. Mantiq: lib/kalit_core, apparat: lib/kalit_esp32.
#include <Arduino.h>
#include "device.h"
#include "esp32_hal.h"
#include "pins.h"

// Vault/dispatcher stack'da bir necha KiB ishlatadi (shifrlangan yozuv buferlari).
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

using namespace kalit;
using namespace kalit::esp32;

static UartLink uart;
static SerialLog logger;
static NvsStore store;
static EspRng rng;
static BootButton button(kPinButton, kPinButtonExt);
static GpioLed led(kPinLed, kLedActiveLow, kPinLedExt);
static GpioBuzzer buzzer(kPinBuzzer);
static OledDisplay oled(kPinOledSda, kPinOledScl);
static ArduinoClock clock_;
static Device device(uart, rng, store, button, clock_, led, logger);

static bool halted = false;

void setup() {
  Serial.setRxBufferSize(2048);
  Serial.begin(115200);
  rng.begin();
  button.begin();
  led.begin();
  buzzer.begin();
  const bool store_ok = store.begin();
  oled.begin();
  const Protection pr = store.protection();
  char line[96];
  snprintf(line, sizeof line, "PROTECT flash_enc=%d nvs_enc=%d secure_boot=%d", pr.flash_encrypted, pr.nvs_encrypted,
           pr.secure_boot);
  logger.line(line);
#ifdef KALIT_SECURE_DEV_NO_FE
  logger.line("WARNING: KALIT_SECURE_DEV_NO_FE — NOT SECURE (bring-up only)");
#endif
  if (!store_ok) {
    // Fail-closed: vault ishga tushmaydi, kadrlarga javob berilmaydi.
    snprintf(line, sizeof line, "SECURE STORAGE FAILED: %s", store.fail_reason() ? store.fail_reason() : "?");
    logger.line(line);
    oled.notice(store.fail_reason() ? store.fail_reason() : "STORAGE", Notice::Reject);
    halted = true;
    return;
  }
  device.set_display(&oled);
  device.set_buzzer(&buzzer);
  device.begin();
  logger.line("KALIT READY");
  buzzer.play_startup();
}

void loop() {
  if (halted) {
    oled.tick(millis());
    delay(100);
    return;
  }
  device.loop();
}
