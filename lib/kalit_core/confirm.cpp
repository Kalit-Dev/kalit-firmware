#include "confirm.h"

namespace kalit {

ConfirmResult confirm_wait(Button& button, Clock& clock, Led& led, Display* display, Buzzer* buzzer) {
  const uint32_t start = clock.ms();
  ConfirmResult result = ConfirmResult::Timeout;
  for (;;) {
    const uint32_t elapsed = clock.ms() - start;
    if (elapsed >= kConfirmTimeoutMs) break;
    led.set(((elapsed / 250) & 1) == 0);
    // Har davrda ikki chiyillash: [0, 80) va [160, 240) ms.
    const uint32_t phase = elapsed % kChirpPeriodMs;
    if (buzzer) buzzer->set(phase < 3 * kChirpMs && ((phase / kChirpMs) & 1) == 0);
    if (display) display->confirm_tick(elapsed, kConfirmTimeoutMs);
    const Press p = button.poll();
    if (p != Press::None && elapsed >= kGuardMs) {
      result = (p == Press::Short) ? ConfirmResult::Accept : ConfirmResult::Reject;
      break;
    }
    clock.delay_ms(5);
  }
  led.set(false);
  if (buzzer) {
    buzzer->set(false);
    if (result == ConfirmResult::Reject) buzzer->rejected();
  }
  return result;
}

}  // namespace kalit
