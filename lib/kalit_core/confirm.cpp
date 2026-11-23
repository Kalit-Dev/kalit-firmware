#include "confirm.h"

namespace kalit {

ConfirmResult confirm_wait(Button& button, Clock& clock, Led& led) {
  const uint32_t start = clock.ms();
  ConfirmResult result = ConfirmResult::Timeout;
  for (;;) {
    const uint32_t elapsed = clock.ms() - start;
    if (elapsed >= kConfirmTimeoutMs) break;
    led.set(((elapsed / 250) & 1) == 0);
    const Press p = button.poll();
    if (p != Press::None && elapsed >= kGuardMs) {
      result = (p == Press::Short) ? ConfirmResult::Accept : ConfirmResult::Reject;
      break;
    }
    clock.delay_ms(5);
  }
  led.set(false);
  return result;
}

}  // namespace kalit
