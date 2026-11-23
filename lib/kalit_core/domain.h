#pragma once
// Domen qoidalari (PSL'siz). TS: src/device/site-rules.ts. Spetsifikatsiya: docs/protocol-v0.2.md §6.
#include <stddef.h>

namespace kalit {

/// http(s) origin'dan kichik harfli host ajratadi (port/yo'l tashlanadi). Userinfo, bo'sh host, sig'maslik -> false.
bool origin_host(const char* origin, char* out, size_t cap);
/// host == site yoki host `.site` bilan tugaydi.
bool host_matches(const char* host, const char* site);
/// site >= 2 label (bo'sh label yo'q) va origin host'ining suffiksi.
bool site_valid(const char* site, const char* host);

}  // namespace kalit
