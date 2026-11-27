#pragma once
// Jismoniy tasdiq: LED miltillaydi, buzzer javob bo'lguncha har soniyada ikki marta chiyillaydi (rad etilsa alohida ohang); qisqa bosish = qabul, uzoq = rad; 10 s timeout; 500 ms guard.
#include <stdint.h>
#include "hal.h"

namespace kalit {

constexpr uint32_t kConfirmTimeoutMs = 10000;
constexpr uint32_t kPairVerifyTimeoutMs = 30000;  // v0.11: kodni hostda tanlash bosqichi (tugma o'qilmaydi; tugma bosqichi undan keyin)
constexpr uint32_t kGuardMs = 500;
constexpr uint32_t kChirpMs = 80;          // bitta chiyillash va juftlik ichidagi pauza
constexpr uint32_t kChirpPeriodMs = 1000;  // juft chiyillash takrorlanish davri

enum class ConfirmResult { Accept, Reject, Timeout };

/// Bloklaydi. Guard davridagi (<500 ms) bosishlar e'tiborsiz qoldiriladi.
ConfirmResult confirm_wait(Button& button, Clock& clock, Led& led, Display* display = nullptr,
                           Buzzer* buzzer = nullptr);

}  // namespace kalit
