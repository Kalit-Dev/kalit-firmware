// SHA-256, HMAC va PBKDF2: ESP32'ning ichki mbedtls'i (HW tezlatilgan SHA).
#ifdef ARDUINO
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/sha256.h>
#include "crypto.h"
#include "pbkdf2_esp32.h"

namespace kalit {
namespace crypto {

void sha256(const uint8_t* in, size_t n, uint8_t out[kHashLen]) {
  static const uint8_t empty = 0;
  mbedtls_sha256(n ? in : &empty, n, out, 0);
}

void hmac_sha256(const uint8_t* key, size_t nkey, const uint8_t* msg, size_t nmsg, uint8_t out[kHashLen]) {
  static const uint8_t empty = 0;
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), nkey ? key : &empty, nkey, nmsg ? msg : &empty, nmsg,
                  out);
}

bool pbkdf2_sha256_mbedtls(const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t iterations,
                           uint8_t* out, size_t nout) {
  return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, pw, npw, salt, nsalt, iterations, (uint32_t)nout, out) == 0;
}

// Tanlov (build flag): -DKALIT_PBKDF2_MBEDTLS (umumiy mbedtls), -DKALIT_PBKDF2_HW (HW SHA, 4 blok/iter),
// aks holda (default) midstate + optimallashtirilgan dasturiy compress. Tafsilot: README "Performance".
bool pbkdf2_sha256(const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t iterations,
                   uint8_t* out, size_t nout) {
#if defined(KALIT_PBKDF2_MBEDTLS)
  return pbkdf2_sha256_mbedtls(pw, npw, salt, nsalt, iterations, out, nout);
#elif defined(KALIT_PBKDF2_HW)
  return pbkdf2_sha256_hw(pw, npw, salt, nsalt, iterations, out, nout);
#else
  return pbkdf2_sha256_sw(pw, npw, salt, nsalt, iterations, out, nout);
#endif
}

}  // namespace crypto
}  // namespace kalit
#endif  // ARDUINO
