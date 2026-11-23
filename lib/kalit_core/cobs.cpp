#include "cobs.h"

namespace kalit {

namespace {
// Ikki segmentni (a, b) bitta oqim kabi COBS'laydi: b bo'sh bo'lishi mumkin.
size_t encode2(const uint8_t* a, size_t na, const uint8_t* b, size_t nb, uint8_t* out, size_t cap) {
  size_t o = 1, code_idx = 0;
  uint8_t code = 1;
  const size_t total = na + nb;
  for (size_t i = 0; i < total; i++) {
    const uint8_t v = i < na ? a[i] : b[i - na];
    if (v == 0) {
      out[code_idx] = code;
      if (o >= cap) return 0;
      code_idx = o++;
      code = 1;
    } else {
      if (o >= cap) return 0;
      out[o++] = v;
      if (++code == 0xff) {
        out[code_idx] = code;
        if (o >= cap) return 0;
        code_idx = o++;
        code = 1;
      }
    }
  }
  out[code_idx] = code;
  return o;
}
}  // namespace

size_t cobs_encode(const uint8_t* in, size_t n, uint8_t* out, size_t cap) {
  if (cap == 0) return 0;
  return encode2(in, n, nullptr, 0, out, cap);
}

bool cobs_decode(const uint8_t* in, size_t n, uint8_t* out, size_t cap, size_t* out_len) {
  if (n == 0) return false;
  size_t i = 0, o = 0;
  while (i < n) {
    const uint8_t code = in[i++];
    if (code == 0) return false;
    const size_t end = i + code - 1;
    if (end > n) return false;
    for (; i < end; i++) {
      if (in[i] == 0 || o >= cap) return false;
      out[o++] = in[i];
    }
    if (code < 0xff && i < n) {
      if (o >= cap) return false;
      out[o++] = 0;
    }
  }
  *out_len = o;
  return true;
}

uint16_t crc16(const uint8_t* data, size_t n) {
  uint16_t crc = 0xffff;
  for (size_t i = 0; i < n; i++) {
    crc ^= (uint16_t)data[i] << 8;
    for (int k = 0; k < 8; k++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}

size_t encode_frame(const uint8_t* data, size_t n, uint8_t* out, size_t cap) {
  if (cap < 3) return 0;
  const uint16_t crc = crc16(data, n);
  const uint8_t tail[2] = {(uint8_t)(crc >> 8), (uint8_t)(crc & 0xff)};
  out[0] = 0;
  const size_t body = encode2(data, n, tail, 2, out + 1, cap - 2);
  if (body == 0) return 0;
  out[1 + body] = 0;
  return body + 2;
}

size_t FrameAssembler::push(const uint8_t* bytes, size_t n, Handler on_frame, void* ctx) {
  size_t delivered = 0;
  for (size_t i = 0; i < n; i++) {
    const uint8_t b = bytes[i];
    if (b != 0) {
      if (overflow_) continue;
      if (len_ >= kMaxEncoded) {
        overflow_ = true;
        len_ = 0;
      } else {
        enc_[len_++] = b;
      }
      continue;
    }
    const size_t len = len_;
    const bool dropped = overflow_;
    len_ = 0;
    overflow_ = false;
    if (dropped || len == 0) continue;
    size_t dl = 0;
    if (!cobs_decode(enc_, len, dec_, sizeof dec_, &dl)) continue;
    if (dl < 2 || dl - 2 > KALIT_MAX_FRAME) continue;
    const uint16_t got = (uint16_t)((dec_[dl - 2] << 8) | dec_[dl - 1]);
    if (got != crc16(dec_, dl - 2)) continue;
    on_frame(dec_, dl - 2, ctx);
    delivered++;
  }
  return delivered;
}

}  // namespace kalit
