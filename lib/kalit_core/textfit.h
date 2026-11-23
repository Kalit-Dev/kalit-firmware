#pragma once
// Ekranga sig'adigan xavfsiz matn: ASCII'ga tozalash + o'rtadan qisqartirish.
#include <stddef.h>

namespace kalit {

/// `in` ni `out` ga yozadi: 0x20..0x7E dan boshqa baytlar '?' ga almashadi; uzunligi `cols` dan oshsa
/// o'rtasi ".." bilan qisqartiriladi (domen oxiri/TLD ko'rinib turishi uchun boshi va oxiri saqlanadi).
/// `out` doim NUL bilan tugaydi. Talab: out_cap >= cols + 1.
void fit_text(const char* in, char* out, size_t out_cap, size_t cols);

}  // namespace kalit
