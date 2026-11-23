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
static BootButton button(kPinButton);
static GpioLed led(kPinLed);
static OledDisplay oled(kPinOledSda, kPinOledScl);
static ArduinoClock clock_;
static Device device(uart, rng, store, button, clock_, led, logger);

void setup() {
  Serial.setRxBufferSize(2048);
  Serial.begin(115200);
  rng.begin();
  button.begin();
  led.begin();
  store.begin();
  oled.begin();
  device.set_display(&oled);
  device.begin();
  logger.line("KALIT READY");
}

void loop() { device.loop(); }
