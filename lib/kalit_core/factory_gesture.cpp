#include "factory_gesture.h"

namespace kalit {

bool Debounce::update(bool raw, uint32_t now) {
  if (raw == stable_) {
    changing_ = false;
  } else if (!changing_) {
    changing_ = true;
    since_ = now;
  } else if ((uint32_t)(now - since_) >= kDebounceMs) {
    stable_ = raw;
    changing_ = false;
  }
  return stable_;
}

bool FactoryGesture::update(bool raw, uint32_t now) {
  if (sampled_ && (uint32_t)(now - last_sample_) > kResetMaxSampleGapMs) reset();
  sampled_ = true;
  last_sample_ = now;
  const bool down = debounce_.update(raw, now);
  switch (state_) {
    case S::WaitRelease:
      if (!down) state_ = S::Ready;
      break;
    case S::Ready:
      if (down) {
        state_ = S::Click;
        since_ = now;
      }
      break;
    case S::Click:
      if ((uint32_t)(now - since_) >= kResetClickMaxMs) {
        state_ = S::WaitRelease;  // birinchi bosish uzun: bu bosish emas
      } else if (!down) {
        state_ = S::Gap;
        since_ = now;
      }
      break;
    case S::Gap:
      if ((uint32_t)(now - since_) > kResetClickGapMs) {
        state_ = S::Ready;
      } else if (down) {
        state_ = S::Hold;
        since_ = now;
      }
      break;
    case S::Hold:
      if (!down) {
        // Qisqa bo'lsa bu yana bir bosish edi; uzunroq, lekin 5 s ga yetmagan bo'lsa boshidan.
        state_ = (uint32_t)(now - since_) < kResetClickMaxMs ? S::Gap : S::Ready;
        since_ = now;
      } else if ((uint32_t)(now - since_) >= kResetHoldMs) {
        state_ = S::WaitRelease;
        return true;
      }
      break;
  }
  return false;
}

ConfirmResult factory_confirm_wait(Button& button, Clock& clock, Led& led, Display* display, Buzzer* buzzer) {
  const uint32_t start = clock.ms();
  ConfirmResult result = ConfirmResult::Timeout;
  Debounce debounce;
  bool released = false;  // oynadan oldingi ushlash qabulga hisoblanmaydi
  bool was_down = true;
  bool holding = false;
  uint32_t hold_since = 0;
  for (;;) {
    const uint32_t now = clock.ms();
    const uint32_t elapsed = now - start;
    if (elapsed >= kConfirmTimeoutMs) break;
    const bool down = debounce.update(button.down(), now);
    if (!down) {
      if (holding) {
        result = ConfirmResult::Reject;
        break;
      }
      released = true;
    } else if (released && !was_down && elapsed >= kGuardMs) {
      holding = true;
      hold_since = now;
    }
    was_down = down;
    if (holding && (uint32_t)(now - hold_since) >= kResetAcceptHoldMs) {
      result = ConfirmResult::Accept;
      break;
    }
    // Ushlab turilganda LED uzluksiz yonadi, aks holda tez miltillaydi (oddiy tasdiqdan farqli).
    led.set(holding || ((elapsed / 100) & 1) == 0);
    const uint32_t phase = elapsed % kChirpPeriodMs;
    if (buzzer) buzzer->set(!holding && phase < 3 * kChirpMs && ((phase / kChirpMs) & 1) == 0);
    if (display) display->confirm_tick(elapsed, kConfirmTimeoutMs);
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
