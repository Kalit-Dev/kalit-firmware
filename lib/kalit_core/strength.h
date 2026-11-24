#pragma once
// Parol kuchini qurilmada baholash (taxminiy entropiya). Natija hostga faqat bayroq sifatida chiqadi.
#include <stddef.h>
#include <stdint.h>

namespace kalit {

/// Shu qiymatdan past (bit) = zaif.
constexpr uint32_t kWeakBits = 60;

/// Taxminiy entropiya (bit): sinflar hovuzi (a-z 26, A-Z 26, 0-9 10, belgi 33, ASCII'dan tashqari 64) bo'yicha
/// "samarali uzunlik" x log2(hovuz). Arifmetik ketma-ketlik (aaa, 123, cba) 3-belgidan boshlab hisobga olinmaydi;
/// samarali uzunlik 3 x noyob belgilar sonidan oshmaydi; tipik parollar ro'yxati (qwerty, password, parol...) = 0.
/// Lug'at so'zlarini ("correcthorse") bilmaydi: ularni ortiqcha baholaydi. Passphrase'lar uchun xavfsiz tomonga xato.
uint32_t password_entropy_bits(const char* pw, size_t n);
inline bool password_is_weak(const char* pw, size_t n) { return password_entropy_bits(pw, n) < kWeakBits; }

}  // namespace kalit
