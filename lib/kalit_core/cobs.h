#pragma once
// Kalit kadr formati: 0x00 | COBS(data || CRC16) | 0x00   (docs/protocol-v0.2.md §2)
#include <stddef.h>
#include <stdint.h>

#ifndef KALIT_MAX_FRAME
#define KALIT_MAX_FRAME 8192  // dekodlangan data uchun maksimum
#endif

namespace kalit {

/// COBS kodlash (0x00 ajratgichsiz). Sig'masa 0 qaytaradi.
size_t cobs_encode(const uint8_t* in, size_t n, uint8_t* out, size_t cap);
/// COBS dekodlash. Ichida 0x00 bo'lsa, blok oshib ketsa, bo'sh kirish yoki sig'masa false.
bool cobs_decode(const uint8_t* in, size_t n, uint8_t* out, size_t cap, size_t* out_len);

/// CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF).
uint16_t crc16(const uint8_t* data, size_t n);

/// To'liq kadr: 0x00 | COBS(data||crc) | 0x00. Sig'masa 0 qaytaradi.
size_t encode_frame(const uint8_t* data, size_t n, uint8_t* out, size_t cap);

/// Oqimdan kadrlarni ajratadi; buzilgan, oversize va log qatorlarini jim tashlaydi.
class FrameAssembler {
 public:
  using Handler = void (*)(const uint8_t* data, size_t n, void* ctx);
  /// Yetkazilgan kadrlar sonini qaytaradi.
  size_t push(const uint8_t* bytes, size_t n, Handler on_frame, void* ctx);

 private:
  static constexpr size_t kWithCrc = KALIT_MAX_FRAME + 2;
  static constexpr size_t kMaxEncoded = kWithCrc + (kWithCrc + 253) / 254 + 1;
  uint8_t enc_[kMaxEncoded];
  uint8_t dec_[kWithCrc + 1];
  size_t len_ = 0;
  bool overflow_ = false;
};

}  // namespace kalit
