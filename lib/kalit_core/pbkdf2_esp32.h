#pragma once
// ESP32 PBKDF2-HMAC-SHA256 variantlari (hammasi bir xil natija beradi). Bench ularni alohida chaqiradi.
#ifdef ARDUINO
#include <stddef.h>
#include <stdint.h>

namespace kalit {
namespace crypto {

/// Umumiy mbedtls (mbedtls_pkcs5_pbkdf2_hmac_ext): taqqoslash va zaxira.
bool pbkdf2_sha256_mbedtls(const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t iterations,
                           uint8_t* out, size_t nout);
/// Midstate + dasturiy compress (O3, ochilgan). Birinchi chaqiruvda mbedtls'ga qarshi 3 iteratsiyali o'z-tekshiruv;
/// mos kelmasa mbedtls'ga qaytadi.
bool pbkdf2_sha256_sw(const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t iterations,
                      uint8_t* out, size_t nout);
/// Midstate + ESP32 HW SHA (dvigatel butun hisoblash davomida band). Klassik ESP32 HW'si holatni yozib bera olmaydi,
/// shuning uchun har HMAC yarmi ipad/opad blokini qayta hisoblaydi (4 HW blok/iter). O'z-tekshiruv va zaxira
/// yuqoridagidek. HW parallel dvigateli bo'lmagan chipda (S3) pbkdf2_sha256_sw'ga teng.
bool pbkdf2_sha256_hw(const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t iterations,
                      uint8_t* out, size_t nout);

}  // namespace crypto
}  // namespace kalit
#endif
