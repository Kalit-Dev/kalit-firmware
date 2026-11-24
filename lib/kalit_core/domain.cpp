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

static bool is_end_of_authority(char c) { return c == 0 || c == '/' || c == '?' || c == '#'; }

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
  // Port: ":" + 1..5 raqam, keyin faqat origin oxiri yoki / ? #. Aks holda "example.com:x@evil.com" kabi
  // authority hiylalari (haqiqiy host evil.com) example.com bo'lib o'tib ketardi.
  if (*p == ':') {
    p++;
    int digits = 0;
    for (; *p >= '0' && *p <= '9'; p++) digits++;
    if (digits < 1 || digits > 5) return false;
  }
  if (!is_end_of_authority(*p)) return false;
  // Bo'sh label (".example.com", "a..b", "example.com.") brauzerda haqiqiy origin bo'la olmaydi: rad etiladi.
  if (out[0] == '.' || out[n - 1] == '.') return false;
  for (size_t i = 1; i < n; i++)
    if (out[i] == '.' && out[i - 1] == '.') return false;
  out[n] = 0;
  return true;
}

/// Faqat raqam va nuqta (IPv4 yoki raqamli "host"): TLD hech qachon raqamli emas, shuning uchun bunday
/// host'ga suffiks (subdomen) qoidasi qo'llanmaydi.
static bool ip_like(const char* s) {
  for (; *s; s++)
    if (!((*s >= '0' && *s <= '9') || *s == '.')) return false;
  return true;
}

bool host_matches(const char* host, const char* site) {
  const size_t hn = strlen(host), sn = strlen(site);
  if (sn == 0 || hn < sn) return false;
  if (strcmp(host, site) == 0) return true;
  if (ip_like(host) || ip_like(site)) return false;  // IP: faqat to'liq tenglik ("1.2.3.4" != "3.4")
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
