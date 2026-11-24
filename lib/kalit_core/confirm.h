#pragma once
// Jismoniy tasdiq: LED miltillaydi; qisqa bosish = qabul, uzoq = rad; 10 s timeout; 500 ms guard.
#include <stdint.h>
#include "hal.h"

namespace kalit {

constexpr uint32_t kConfirmTimeoutMs = 10000;
constexpr uint32_t kGuardMs = 500;

enum class ConfirmResult { Accept, Reject, Timeout };

/// Bloklaydi. Guard davridagi (<500 ms) bosishlar e'tiborsiz qoldiriladi.
ConfirmResult confirm_wait(Button& button, Clock& clock, Led& led, Display* display = nullptr);

}  // namespace kalit
