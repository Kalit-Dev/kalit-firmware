#pragma once
// Board pinlari. Klassik ESP32 DevKit (standart) yoki ESP32-C3 Super Mini (-DKALIT_BOARD_C3, env esp32c3).
// kPinButtonExt / kPinLedExt: ixtiyoriy tashqi tugma va LED. Onboard BOOT tugmasi va LED ular bilan parallel ishlaydi,
// ulanmagan bo'lsa hech narsa sozlash shart emas. Tashqi tugma: pin <-> GND. Tashqi LED: pin -> rezistor -> LED -> GND.
// kPinBuzzer: ixtiyoriy buzzer (passiv yoki aktiv, signal aktiv HIGH / PWM).
namespace kalit {
#ifdef KALIT_BOARD_C3
// ESP32-C3 Super Mini: BOOT = GPIO9 (aktiv LOW), onboard LED = GPIO8 (aktiv LOW). Default I2C (8/9) band,
// shuning uchun OLED GPIO4 (SDA) / GPIO5 (SCL) ga ulanadi. USB: native USB-Serial/JTAG (CDC), UART chipi yo'q.
constexpr int kPinButton = 9;
constexpr int kPinLed = 8;
constexpr bool kLedActiveLow = true;
constexpr int kPinButtonExt = 3;
constexpr int kPinLedExt = 10;  // aktiv HIGH
constexpr int kPinBuzzer = 6;
constexpr int kPinOledSda = 4;
constexpr int kPinOledScl = 5;
#else
constexpr int kPinButton = 0;  // BOOT tugmasi (aktiv LOW): qisqa = qabul, uzoq = rad
constexpr int kPinLed = 2;     // onboard LED
constexpr bool kLedActiveLow = false;
constexpr int kPinButtonExt = 27;  // tashqi tugma (aktiv LOW)
constexpr int kPinLedExt = 26;     // tashqi LED (aktiv HIGH)
constexpr int kPinBuzzer = 25;
constexpr int kPinOledSda = 21;  // SSD1306/SH1106 I2C (Wire default)
constexpr int kPinOledScl = 22;
#endif
}  // namespace kalit
