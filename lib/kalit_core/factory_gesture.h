#pragma once
// Zavod holatiga qaytarish (kompyutersiz): qisqa bosish, 1 s ichida yana bosib 5 s ushlash -> tasdiq ekrani (10 s).
// Qabul: tugmani qo'yib yuborib, yana 3 s ushlash. Undan oldin qo'yib yuborish = rad. Faqat bosilgan/bosilmagan holat
// o'qiladi, shuning uchun Button::poll() dagi qisqa/uzoq tasdiq qoidalariga ta'sir qilmaydi.
#include <stdint.h>
#include "confirm.h"
#include "hal.h"

namespace kalit {

constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kResetClickMaxMs = 800;    // bundan qisqa = bosish (clic), ushlash emas
constexpr uint32_t kResetClickGapMs = 1000;   // bosishdan keyin ushlashni boshlash muddati
constexpr uint32_t kResetHoldMs = 5000;       // tasdiq ekranini ochadigan ushlash
constexpr uint32_t kResetAcceptHoldMs = 3000; // qabul qilish uchun ushlash
constexpr uint32_t kResetMaxSampleGapMs = 250;  // bundan uzun uzilish: orada nima bo'lgani noma'lum, boshidan

/// Kontakt titrashini yutadi: holat kamida kDebounceMs barqaror bo'lgandagina o'zgaradi. Boshida "bosilgan" deb
/// hisoblanadi, ya'ni avval qo'yib yuborilgani ko'rilishi kerak.
class Debounce {
 public:
  bool update(bool raw, uint32_t now);
  void reset() { *this = Debounce(); }

 private:
  bool stable_ = true;
  bool changing_ = false;
  uint32_t since_ = 0;
};

class FactoryGesture {
 public:
  /// Asosiy tsikldan tez-tez chaqiriladi. Harakat tugallanganda bir marta true.
  bool update(bool down, uint32_t now);
  void reset() { *this = FactoryGesture(); }

 private:
  enum class S { WaitRelease, Ready, Click, Gap, Hold };
  Debounce debounce_;
  S state_ = S::WaitRelease;
  uint32_t since_ = 0, last_sample_ = 0;
  bool sampled_ = false;
};

/// Bloklaydi (kConfirmTimeoutMs). Harakatdan keyin tugma hali bosilgan bo'lsa, avval qo'yib yuborilishi kerak.
ConfirmResult factory_confirm_wait(Button& button, Clock& clock, Led& led, Display* display = nullptr,
                                   Buzzer* buzzer = nullptr);

}  // namespace kalit
