#ifdef ARDUINO
#include <U8g2lib.h>
#include <string.h>
#include "esp32_hal.h"
#include "textfit.h"

namespace kalit {
namespace esp32 {

#ifdef KALIT_OLED_SH1106
using Panel = U8G2_SH1106_128X64_NONAME_F_HW_I2C;
#else
using Panel = U8G2_SSD1306_128X64_NONAME_F_HW_I2C;
#endif

struct OledDisplay::Impl {
  Panel u8g2;
  Impl(int sda, int scl) : u8g2(U8G2_R0, U8X8_PIN_NONE, (uint8_t)scl, (uint8_t)sda) {}
};

static constexpr size_t kCols = 21;  // u8g2_font_6x10: 6 px * 21 = 126 px

OledDisplay::OledDisplay(int sda, int scl) : impl_(new Impl(sda, scl)) {}

bool OledDisplay::begin() {
  const bool ok = impl_->u8g2.begin();
  impl_->u8g2.setContrast(180);
  return ok;
}

static void centered(Panel& d, int y, const char* s) {
  d.drawStr((128 - d.getStrWidth(s)) / 2, y, s);
}

void OledDisplay::idle() {
  Panel& d = impl_->u8g2;
  d.clearBuffer();
  d.setFont(u8g2_font_logisoso20_tr);
  centered(d, 38, "KALIT");
  d.setFont(u8g2_font_6x10_tf);
  centered(d, 58, "Tayyor");
  d.sendBuffer();
}

void OledDisplay::ask(const char* action, const char* site, const char* username, const char* code) {
  Panel& d = impl_->u8g2;
  const char* title = "TASDIQ";
  if (!strcmp(action, "pair")) title = "ULASH (PAIR)";
  else if (!strcmp(action, "fill")) title = "PAROL KIRITISH";
  else if (!strcmp(action, "save")) title = "SAQLASH";
  else if (!strcmp(action, "delete")) title = "O'CHIRISH";

  d.clearBuffer();
  d.setFont(u8g2_font_6x10_tf);
  d.drawBox(0, 0, 128, 12);
  d.setDrawColor(0);
  centered(d, 10, title);
  d.setDrawColor(1);

  char buf[2 * kCols + 1];
  if (code) {
    char c[8];
    fit_text(code, c, sizeof c, 4);
    d.setFont(u8g2_font_logisoso24_tn);
    centered(d, 44, c);
    d.setFont(u8g2_font_6x10_tf);
  } else {
    // Sayt 2 qatorgacha (42 belgi, o'rtasi qisqartiriladi), keyin foydalanuvchi nomi.
    fit_text(site, buf, sizeof buf, 2 * kCols);
    char l1[kCols + 1] = {0}, l2[kCols + 1] = {0};
    const size_t n = strlen(buf);
    memcpy(l1, buf, n < kCols ? n : kCols);
    if (n > kCols) memcpy(l2, buf + kCols, n - kCols);
    d.drawStr(0, 25, l1);
    d.drawStr(0, 36, l2);
    char u[kCols + 1];
    fit_text(username, u, sizeof u, kCols);
    d.drawStr(0, 49, u);
  }
  d.drawHLine(0, 52, 128);
  d.drawStr(0, 63, "Qisqa:OK  Uzoq:Rad");
  d.sendBuffer();
}

void OledDisplay::notice(const char* text) {
  Panel& d = impl_->u8g2;
  char t[kCols + 1];
  fit_text(text, t, sizeof t, kCols);
  d.clearBuffer();
  d.setFont(u8g2_font_7x13B_tf);
  centered(d, 36, t);
  d.sendBuffer();
}

}  // namespace esp32
}  // namespace kalit
#endif  // ARDUINO
