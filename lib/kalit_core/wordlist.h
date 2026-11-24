#pragma once
// Diceware so'zlari (EFF large, 7776 ta, CC BY 3.0 US). wordlist.cpp scripts/gen_wordlist.py bilan yaratiladi.
#include <stddef.h>

namespace kalit {

constexpr size_t kWordCount = 7776;
constexpr size_t kWordMax = 10;  // eng uzun so'z 9 belgi + NUL
extern const char kWordlist[kWordCount][kWordMax];

}  // namespace kalit
