#pragma once
// TOTP (RFC 6238): HMAC-SHA1, 30 s qadam, 6 raqam. Qurilmada RTC yo'q: vaqtni host beradi (docs/protocol-v0.9.md).
#include <stddef.h>
#include <stdint.h>

namespace kalit {
namespace totp {

constexpr size_t kMinSeed = 10;  // 80 bit: ba'zi servislar shuncha beradi (RFC 4226 >= 128 bit tavsiya qiladi)
constexpr size_t kMaxSeed = 64;
constexpr uint32_t kPeriod = 30;
constexpr size_t kDigits = 6;

/// SHA-1 (faqat HMAC-SHA1 uchun; TOTP standarti shuni talab qiladi, yangi xavfsizlik chegarasi sifatida ishlatilmaydi).
void sha1(const uint8_t* in, size_t n, uint8_t out[20]);
void hmac_sha1(const uint8_t* key, size_t nkey, const uint8_t* msg, size_t nmsg, uint8_t out[20]);

/// HOTP (RFC 4226) kesilgan 6 raqamli kod, `out` = "dddddd\0".
void hotp6(const uint8_t* seed, size_t nseed, uint64_t counter, char out[kDigits + 1]);
/// TOTP: counter = unix_s / 30. `valid_for` = shu kod yana necha soniya amal qiladi (1..30).
void code(const uint8_t* seed, size_t nseed, uint64_t unix_s, char out[kDigits + 1], uint32_t* valid_for);

}  // namespace totp
}  // namespace kalit
