#ifdef KALIT_NATIVE
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <string.h>
#include "crypto.h"

namespace kalit {
namespace crypto {

void sha256(const uint8_t* in, size_t n, uint8_t out[kHashLen]) {
  unsigned int len = 0;
  EVP_Digest(in, n, out, &len, EVP_sha256(), nullptr);
}

void hmac_sha256(const uint8_t* key, size_t nkey, const uint8_t* msg, size_t nmsg, uint8_t out[kHashLen]) {
  unsigned int len = 0;
  static const uint8_t empty = 0;
  HMAC(EVP_sha256(), nkey ? key : &empty, (int)nkey, msg ? msg : &empty, nmsg, out, &len);
}

bool pbkdf2_sha256(const uint8_t* pw, size_t npw, const uint8_t* salt, size_t nsalt, uint32_t iterations,
                   uint8_t* out, size_t nout) {
  return PKCS5_PBKDF2_HMAC(reinterpret_cast<const char*>(pw), (int)npw, salt, (int)nsalt, (int)iterations,
                           EVP_sha256(), (int)nout, out) == 1;
}

}  // namespace crypto
}  // namespace kalit
#endif  // KALIT_NATIVE
