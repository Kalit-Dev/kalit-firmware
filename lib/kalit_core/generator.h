#pragma once
// Parol generatori (qurilmada, HW RNG): belgilar to'plami (bayroqlar) yoki diceware passphrase.
#include <stddef.h>
#include <stdint.h>
#include "hal.h"

namespace kalit {

constexpr uint8_t kCharLower = 1, kCharUpper = 2, kCharDigit = 4, kCharSymbol = 8;
constexpr uint8_t kCharAll = kCharLower | kCharUpper | kCharDigit | kCharSymbol;
/// To'liq to'plam (standart) uchun eng kam uzunlik; boshqa to'plamlar (PIN, simvolsiz...) uchun kamroq.
constexpr size_t kGenMinFull = 12, kGenMinCustom = 4, kGenMax = 64;
constexpr size_t kWordsMin = 4, kWordsMax = 10, kWordsDefault = 6;

struct GenSpec {
  uint8_t charset = kCharAll;  // kChar* bayroqlari (words == 0 bo'lganda)
  size_t length = 20;
  size_t words = 0;  // > 0: diceware passphrase ("so'z-so'z-..."), charset/length e'tiborsiz
};

/// charset bo'sh yoki noma'lum bit; uzunlik/so'z soni chegaradan tashqari bo'lsa false.
bool gen_valid(const GenSpec& s);
/// out >= kGenMax+1 va passphrase uchun >= kWordsMax*kWordMax bayt. Qaytaradi: uzunlik (0 = xato).
/// Belgilar rejimi: har tanlangan sinfdan kamida bitta belgi kafolatlanadi; yagona raqam sinfi = "0123456789",
/// aralash to'plamlarda o'xshash belgilar (0/O, 1/l/I) chiqarib tashlanadi.
size_t gen_password(Rng& rng, const GenSpec& s, char* out, size_t cap);

}  // namespace kalit
