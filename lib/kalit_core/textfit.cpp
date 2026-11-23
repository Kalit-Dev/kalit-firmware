#include "textfit.h"
#include <string.h>

namespace kalit {

void fit_text(const char* in, char* out, size_t out_cap, size_t cols) {
  if (out_cap == 0) return;
  if (!in) in = "";
  if (cols + 1 > out_cap) cols = out_cap - 1;
  const size_t n = strlen(in);
  auto clean = [](char c) { return (c >= 0x20 && c <= 0x7E) ? c : '?'; };
  if (n <= cols) {
    for (size_t i = 0; i < n; i++) out[i] = clean(in[i]);
    out[n] = 0;
    return;
  }
  if (cols < 5) {  // ".." + kamida 1+2 belgi sig'masa oddiy kesish
    for (size_t i = 0; i < cols; i++) out[i] = clean(in[i]);
    out[cols] = 0;
    return;
  }
  const size_t keep = cols - 2;
  const size_t head = keep / 2 + keep % 2;
  const size_t tail = keep - head;
  size_t o = 0;
  for (size_t i = 0; i < head; i++) out[o++] = clean(in[i]);
  out[o++] = '.';
  out[o++] = '.';
  for (size_t i = n - tail; i < n; i++) out[o++] = clean(in[i]);
  out[o] = 0;
}

}  // namespace kalit
