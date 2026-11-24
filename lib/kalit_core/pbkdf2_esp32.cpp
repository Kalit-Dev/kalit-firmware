// ESP32 uchun tez PBKDF2-HMAC-SHA256. Yadro: pbkdf2_midstate.h (native'da test qilingan).
#ifdef ARDUINO
#include <Arduino.h>
#include <soc/soc_caps.h>
#include <string.h>
#include "pbkdf2_esp32.h"
#include "pbkdf2_midstate.h"

#if SOC_SHA_SUPPORT_PARALLEL_ENG
#include <sha/sha_parallel_engine.h>
#define KALIT_HAVE_HW_SHA 1
#endif

namespace kalit {
namespace crypto {
namespace {

// Loop task'ning WDT'si Arduino'da default o'chiq (loopTaskWDTEnabled=false), IDLE1 ham kuzatilmaydi; shunga qaramay
// har ~8192 iteratsiyada (~25 ms) boshqa tayyor task'larga yo'l beramiz (narxi ~0).
struct SwEsp : pbkdf2ms::SwPrf {
  void tick() { taskYIELD(); }
};

#ifdef KALIT_HAVE_HW_SHA
struct HwEsp : pbkdf2ms::SwPrf {
  alignas(4) uint8_t blk[64];

  void set_key(const uint8_t* pw, size_t npw) {
    pbkdf2ms::SwPrf::set_key(pw, npw);
    memset(blk, 0, sizeof blk);
    blk[32] = 0x80;
    blk[62] = (uint8_t)(((64 + 32) * 8) >> 8);
    blk[63] = (uint8_t)((64 + 32) * 8);
    esp_sha_lock_engine(SHA2_256);  // butun derivatsiya davomida band
    esp_sha_set_mode(SHA2_256);
  }

  void iter(const uint32_t in[8], uint32_t out[8]) {
    for (int i = 0; i < 8; i++) pbkdf2ms::store_be32(blk + 4 * i, in[i]);
    esp_sha_block(SHA2_256, ipad, true);
    esp_sha_block(SHA2_256, blk, false);
    esp_sha_read_digest_state(SHA2_256, blk);  // 32 bayt digest -> blk[0..32); padding o'zgarmaydi
    esp_sha_block(SHA2_256, opad, true);
    esp_sha_block(SHA2_256, blk, false);
    esp_sha_read_digest_state(SHA2_256, blk);
    for (int i = 0; i < 8; i++) out[i] = pbkdf2ms::load_be32(blk + 4 * i);
  }

  void tick() { taskYIELD(); }

  void wipe() {
    esp_sha_unlock_engine(SHA2_256);
    pbkdf2ms::SwPrf::wipe();
    memset(blk, 0, sizeof blk);
  }
};
#endif

template <class Prf>
bool run(const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t it, uint8_t* out, size_t nout) {
  Prf prf;
  return pbkdf2ms::pbkdf2(prf, pw, npw, salt, nsalt, it, out, nout);
}

// Birinchi chaqiruvda: kichik hisob mbedtls bilan solishtiriladi. 0 = tekshirilmagan, 1 = OK, 2 = yaroqsiz.
template <class Prf>
bool usable(int& state) {
  if (state == 0) {
    static const uint8_t pw[] = "kalit-selftest-password-0123456789abcdef-0123456789abcdef-0123456789abcdef";  // > 64 bayt
    static const uint8_t salt[16] = {9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 1, 2, 3, 4, 5, 6};
    uint8_t a[40], b[40];
    const bool ok = run<Prf>(pw, sizeof pw - 1, salt, 16, 3, a, sizeof a) &&
                    pbkdf2_sha256_mbedtls(pw, sizeof pw - 1, salt, 16, 3, b, sizeof b) && memcmp(a, b, sizeof a) == 0;
    state = ok ? 1 : 2;
  }
  return state == 1;
}

}  // namespace

bool pbkdf2_sha256_sw(const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t iterations,
                      uint8_t* out, size_t nout) {
  static int state = 0;
  if (!usable<SwEsp>(state)) return pbkdf2_sha256_mbedtls(pw, npw, salt, nsalt, iterations, out, nout);
  return run<SwEsp>(pw, npw, salt, nsalt, iterations, out, nout);
}

bool pbkdf2_sha256_hw(const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t iterations,
                      uint8_t* out, size_t nout) {
#ifdef KALIT_HAVE_HW_SHA
  static int state = 0;
  if (!usable<HwEsp>(state)) return pbkdf2_sha256_sw(pw, npw, salt, nsalt, iterations, out, nout);
  return run<HwEsp>(pw, npw, salt, nsalt, iterations, out, nout);
#else
  return pbkdf2_sha256_sw(pw, npw, salt, nsalt, iterations, out, nout);
#endif
}

}  // namespace crypto
}  // namespace kalit
#endif  // ARDUINO
