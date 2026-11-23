#pragma once
// Klassik ESP32 DevKit pinlari. ESP32-S3 uchun keyinroq alohida env/pins.
namespace kalit {
constexpr int kPinButton = 0;  // BOOT tugmasi (aktiv LOW): qisqa = qabul, uzoq = rad
constexpr int kPinLed = 2;     // onboard LED
constexpr int kPinOledSda = 21;  // SSD1306/SH1106 I2C (Wire default)
constexpr int kPinOledScl = 22;
}  // namespace kalit
