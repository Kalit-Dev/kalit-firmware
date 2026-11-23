#pragma once
#include <stdint.h>

namespace kalit {

/// Xato kodlari: protocol.ts `ErrorCode` bilan bir xil nomlar.
enum class Err : uint8_t {
  Ok = 0,
  UserRejected,
  Timeout,
  Busy,
  Locked,
  BadPassword,
  Wiped,
  NotFound,
  OriginMismatch,
  RateLimited,
  NotTrusted,
  InvalidState,
  DeviceKeyChanged,
  Internal,
};

inline const char* err_name(Err e) {
  switch (e) {
    case Err::Ok: return "OK";
    case Err::UserRejected: return "USER_REJECTED";
    case Err::Timeout: return "TIMEOUT";
    case Err::Busy: return "BUSY";
    case Err::Locked: return "LOCKED";
    case Err::BadPassword: return "BAD_PASSWORD";
    case Err::Wiped: return "WIPED";
    case Err::NotFound: return "NOT_FOUND";
    case Err::OriginMismatch: return "ORIGIN_MISMATCH";
    case Err::RateLimited: return "RATE_LIMITED";
    case Err::NotTrusted: return "NOT_TRUSTED";
    case Err::InvalidState: return "INVALID_STATE";
    case Err::DeviceKeyChanged: return "DEVICE_KEY_CHANGED";
    case Err::Internal: return "INTERNAL";
  }
  return "INTERNAL";
}

}  // namespace kalit
