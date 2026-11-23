#include "domain.h"
#include <string.h>

namespace kalit {

static bool ieq_prefix(const char* s, const char* prefix) {
  for (; *prefix; s++, prefix++) {
    char c = *s;
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    if (c != *prefix) return false;
  }
  return true;
}

bool origin_host(const char* origin, char* out, size_t cap) {
  const char* p;
  if (ieq_prefix(origin, "https://")) p = origin + 8;
  else if (ieq_prefix(origin, "http://")) p = origin + 7;
  else return false;
  size_t n = 0;
  for (; *p && *p != '/' && *p != ':' && *p != '?' && *p != '#'; p++) {
    char c = *p;
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-';
    if (!ok) return false;  // '@' (userinfo) va boshqa belgilar rad etiladi
    if (n + 1 >= cap) return false;
    out[n++] = c;
  }
  if (n == 0) return false;
  out[n] = 0;
  return true;
}

bool host_matches(const char* host, const char* site) {
  const size_t hn = strlen(host), sn = strlen(site);
  if (sn == 0 || hn < sn) return false;
  if (strcmp(host, site) == 0) return true;
  return hn > sn && host[hn - sn - 1] == '.' && strcmp(host + hn - sn, site) == 0;
}

bool site_valid(const char* site, const char* host) {
  const size_t n = strlen(site);
  if (n == 0 || site[0] == '.' || site[n - 1] == '.') return false;
  int dots = 0;
  for (size_t i = 0; i < n; i++) {
    if (site[i] == '.') {
      if (i > 0 && site[i - 1] == '.') return false;
      dots++;
    }
  }
  if (dots < 1) return false;
  return host_matches(host, site);
}

}  // namespace kalit
