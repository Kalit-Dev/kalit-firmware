#ifdef ARDUINO
#include <Arduino.h>
#include <U8g2lib.h>
#include <string.h>
#include "confirm.h"
#include "esp32_hal.h"
#include "textfit.h"

// OLED UI: minimal va jiddiy. Animatsiya faqat tasdiq kutilganda (qolgan vaqt chizig'i). Kutish ekrani
// statik; burn-in himoyasi sifatida har 30 s da bir necha pixelga siljiydi va 60 s dan keyin xira bo'ladi.
// Barcha matn ASCII'ga tozalanadi (fit_text): sayt nomi o'rtasidan qisqartiriladi, domen oxiri doim ko'rinadi.

namespace kalit {
namespace esp32 {

#ifdef KALIT_OLED_SH1106
using Panel = U8G2_SH1106_128X64_NONAME_F_HW_I2C;
#else
using Panel = U8G2_SSD1306_128X64_NONAME_F_HW_I2C;
#endif

static constexpr size_t kCols = 21;  // u8g2_font_6x10: 6 px * 21 = 126 px
static constexpr uint8_t kContrastFull = 180;
static constexpr uint8_t kContrastDim = 6;
static constexpr uint32_t kDimAfterMs = 60000;
static constexpr uint32_t kIdleCheckMs = 1000;  // kutish ekrani faqat holat o'zgarganda qayta chiziladi
static constexpr uint32_t kFrameMs = 100;       // tasdiq chizig'i: 10 fps yetarli

enum class Mode { Idle, Ask, Notice };

struct OledDisplay::Impl {
  Panel u8g2;
  Mode mode = Mode::Idle;
  uint32_t since = 0;
  uint32_t last_check = 0;
  uint8_t drift_slot = 0;
  bool dim = false;
  char title[20] = {0};
  char l1[kCols + 1] = {0}, l2[kCols + 1] = {0}, user[kCols + 1] = {0}, code[8] = {0};
  bool has_code = false;
  bool verify = false;  // v0.11 "pairverify": kod hostda tanlanadi, tugma yo'riqnomasi yo'q, taymer tick() da
  bool factory = false;  // "factory": zavod holati, boshqa tugma yo'riqnomasi
  char note[kCols + 1] = {0};
  Notice kind = Notice::Info;

  Impl(int sda, int scl) : u8g2(U8G2_R0, U8X8_PIN_NONE, (uint8_t)scl, (uint8_t)sda) {}
};

static void centered(Panel& d, int y, const char* s, int dx = 0, int dy = 0) {
  d.drawStr((128 - d.getStrWidth(s)) / 2 + dx, y + dy, s);
}

// ---- ekranlar ----------------------------------------------------------------------------------

static void draw_boot(Panel& d, const char* stage, int pct) {
  d.clearBuffer();
  d.setFont(u8g2_font_logisoso16_tr);
  centered(d, 34, "KALIT");
  d.drawHLine(34, 44, 60);                       // yupqa izi
  d.drawHLine(34, 44, (60 * pct) / 100);
  d.drawHLine(34, 45, (60 * pct) / 100);         // progress (2 px)
  d.setFont(u8g2_font_5x7_tf);
  char buf[24];
  fit_text(stage, buf, sizeof buf, 20);
  centered(d, 58, buf);
  d.sendBuffer();
}

static void draw_idle(Panel& d, int slot) {
  static const int8_t kDrift[4][2] = {{0, 0}, {2, 1}, {1, 2}, {-2, 1}};
  const int dx = kDrift[slot][0], dy = kDrift[slot][1];
  d.clearBuffer();
  d.setFont(u8g2_font_logisoso20_tr);
  centered(d, 36, "KALIT", dx, dy);
  d.drawHLine(44 + dx, 43 + dy, 40);
  d.setFont(u8g2_font_6x10_tf);
  centered(d, 56, "Tayyor", dx, dy);
  d.sendBuffer();
}

static void draw_ask(OledDisplay::Impl& s, uint32_t elapsed, uint32_t total) {
  Panel& d = s.u8g2;
  const uint32_t left = elapsed >= total ? 0 : total - elapsed;

  d.clearBuffer();
  d.setFont(u8g2_font_6x10_tf);
  d.drawBox(0, 0, 128, 12);
  d.setDrawColor(0);
  // Sarlavha chapda, qolgan soniya o'ngda: ikkalasi hech qachon ustma-ust tushmaydi.
  char sec[6];
  snprintf(sec, sizeof sec, "%us", (unsigned)((left + 999) / 1000));
  const int sec_w = d.getStrWidth(sec);
  d.drawStr(126 - sec_w, 10, sec);
  char head[24];
  size_t n = strlen(s.title);
  if (n >= sizeof head) n = sizeof head - 1;
  memcpy(head, s.title, n);
  head[n] = 0;
  while (n > 0 && 2 + d.getStrWidth(head) > 126 - sec_w - 6) head[--n] = 0;  // 6 px bo'sh joy
  d.drawStr(2, 10, head);
  d.setDrawColor(1);

  if (s.has_code) {
    d.setFont(u8g2_font_logisoso24_tn);
    centered(d, 44, s.code);
  } else {
    // Matn bloki vertikal markazlashadi: 1 qatorli saytda bo'sh joy ikki tomonga teng bo'linadi.
    d.setFont(u8g2_font_6x10_tf);
    const bool two = s.l2[0] != 0;
    d.drawStr(1, two ? 25 : 30, s.l1);
    if (two) d.drawStr(1, 37, s.l2);
    if (s.user[0]) d.drawStr(1, two ? 49 : 44, s.user);
  }

  // Qolgan vaqt: yupqa chiziq chapga qisqaradi; pastda yo'riqnoma.
  d.drawHLine(0, 54, (int)(((uint64_t)128 * left) / total));
  d.setFont(u8g2_font_5x7_tf);
  if (s.verify) {
    centered(d, 63, "Kompyuterda tanlang");  // tugma o'qilmaydi: tanlov kompyuterda, keyin tugma bosqichi ("pair")
  } else if (s.factory) {
    d.drawStr(1, 63, "3s ushlang: OK");
    d.drawStr(127 - d.getStrWidth("Qisqa: Rad"), 63, "Qisqa: Rad");
  } else {
    d.drawStr(1, 63, "Qisqa: OK");
    d.drawStr(127 - d.getStrWidth("Uzoq: Rad"), 63, "Uzoq: Rad");
  }
  d.sendBuffer();
}

static void draw_notice(OledDisplay::Impl& s) {
  Panel& d = s.u8g2;
  d.clearBuffer();
  const int cx = 64, cy = 22;
  if (s.kind != Notice::Info) {
    d.drawCircle(cx, cy, 14);
    switch (s.kind) {
      case Notice::Ok:
        d.drawLine(57, 23, 62, 28); d.drawLine(57, 24, 62, 29);
        d.drawLine(62, 28, 72, 16); d.drawLine(62, 29, 72, 17);
        break;
      case Notice::Reject:
        d.drawLine(58, 16, 70, 28); d.drawLine(58, 17, 70, 29);
        d.drawLine(70, 16, 58, 28); d.drawLine(70, 17, 58, 29);
        break;
      default:  // Timeout: soat
        d.drawLine(cx, cy, cx, cy - 9);
        d.drawLine(cx, cy, cx + 6, cy);
        break;
    }
  }
  d.setFont(u8g2_font_6x10_tf);
  centered(d, s.kind == Notice::Info ? 36 : 56, s.note);
  d.sendBuffer();
}

/// Tugmasiz fill: sarlavha, sayt (2 qatorgacha) va login. Statik; muddatini core boshqaradi (keyin idle()).
static void draw_autofill(OledDisplay::Impl& s) {
  Panel& d = s.u8g2;
  d.clearBuffer();
  d.setFont(u8g2_font_6x10_tf);
  d.drawBox(0, 0, 128, 12);
  d.setDrawColor(0);
  centered(d, 10, "AVTO TO'LDIRISH");
  d.setDrawColor(1);
  const bool two = s.l2[0] != 0;
  d.drawStr(1, two ? 28 : 34, s.l1);
  if (two) d.drawStr(1, 40, s.l2);
  if (s.user[0]) d.drawStr(1, two ? 56 : 52, s.user);
  d.sendBuffer();
}

/// Sayt 2 qatorgacha (42 belgi, o'rtasi qisqartiriladi), keyin foydalanuvchi nomi.
static void set_site_user(OledDisplay::Impl& s, const char* site, const char* username) {
  char buf[2 * kCols + 1];
  fit_text(site ? site : "", buf, sizeof buf, 2 * kCols);
  const size_t n = strlen(buf);
  memset(s.l1, 0, sizeof s.l1);  // butun qator tozalanadi: qisqa nom ortida oldingi sayt qoldig'i ko'rinmasin
  memset(s.l2, 0, sizeof s.l2);
  memcpy(s.l1, buf, n < kCols ? n : kCols);
  if (n > kCols) memcpy(s.l2, buf + kCols, n - kCols);
  fit_text(username ? username : "", s.user, sizeof s.user, kCols);
}

// ---- Display interfeysi ------------------------------------------------------------------------

OledDisplay::OledDisplay(int sda, int scl) : impl_(new Impl(sda, scl)) {}

bool OledDisplay::begin() {
  Panel& d = impl_->u8g2;
  const bool ok = d.begin();
  d.setBusClock(400000);
  d.setContrast(kContrastFull);
  return ok;
}

void OledDisplay::boot(const char* stage, uint8_t pct) {
  if (pct > 100) pct = 100;
  draw_boot(impl_->u8g2, stage, pct);
  if (pct == 100) delay(200);
}

static void wake(OledDisplay::Impl& s) {
  if (s.dim) {
    s.dim = false;
    s.u8g2.setContrast(kContrastFull);
  }
}

void OledDisplay::idle() {
  Impl& s = *impl_;
  s.mode = Mode::Idle;
  s.since = millis();
  s.last_check = s.since;
  s.drift_slot = 0;
  wake(s);
  draw_idle(s.u8g2, 0);
}

void OledDisplay::tick(uint32_t now) {
  Impl& s = *impl_;
  if (s.mode == Mode::Ask && s.verify) {  // verify bosqichi bloklamaydi: taymer chizig'i shu yerda
    if (s.last_check && now - s.last_check < kFrameMs) return;
    s.last_check = now ? now : 1;
    draw_ask(s, now - s.since, kPairVerifyTimeoutMs);
    return;
  }
  if (s.mode != Mode::Idle) return;  // tasdiq: confirm_tick; xabar: statik
  if (now - s.last_check < kIdleCheckMs) return;
  s.last_check = now;
  const uint8_t slot = (uint8_t)(((now - s.since) / 30000) & 3);
  const bool want_dim = now - s.since >= kDimAfterMs;
  if (slot == s.drift_slot && want_dim == s.dim) return;  // o'zgarish yo'q: qayta chizilmaydi
  s.drift_slot = slot;
  if (want_dim != s.dim) {
    s.dim = want_dim;
    s.u8g2.setContrast(want_dim ? kContrastDim : kContrastFull);
  }
  draw_idle(s.u8g2, slot);
}

void OledDisplay::ask(const char* action, const char* site, const char* username, const char* code) {
  Impl& s = *impl_;
  const char* title = "TASDIQ";
  s.verify = !strcmp(action, "pairverify");
  s.factory = !strcmp(action, "factory");
  if (s.factory) title = "FACTORY RESET";
  else if (s.verify) title = "KODNI TANLANG";
  else if (!strcmp(action, "pair")) title = "YANGI KOMPYUTER";
  else if (!strcmp(action, "fill")) title = "PAROL KIRITISH";
  else if (!strcmp(action, "save")) title = "SAQLASH";
  else if (!strcmp(action, "delete")) title = "O'CHIRISH";
  else if (!strcmp(action, "master")) title = "MASTER PAROL";
  else if (!strcmp(action, "update")) title = "YANGILASH";
  else if (!strcmp(action, "unconfirm")) title = "TASDIQSIZ QILISH";
  else if (!strcmp(action, "reveal")) title = "PAROLNI KO'RISH";
  else if (!strcmp(action, "import")) title = "IMPORT";
  else if (!strcmp(action, "revoke")) title = "HOSTNI UZISH";
  else if (!strcmp(action, "export")) title = "ZAXIRA";
  else if (!strcmp(action, "restore")) title = "TIKLASH";
  else if (!strcmp(action, "totp")) title = "2FA KODI";
  strncpy(s.title, title, sizeof s.title - 1);
  s.title[sizeof s.title - 1] = 0;

  s.has_code = code != nullptr;
  s.l1[0] = s.l2[0] = s.user[0] = s.code[0] = 0;
  if (code) {
    fit_text(code, s.code, sizeof s.code, 2);  // SAS: 2 xona
  } else if (s.factory) {
    fit_text("Hamma ma'lumot", s.l1, sizeof s.l1, kCols);
    fit_text("O'CHIRILADI!", s.l2, sizeof s.l2, kCols);
    fit_text("Avval qo'yib yuboring", s.user, sizeof s.user, kCols);
  } else {
    set_site_user(s, site, username);
  }

  s.mode = Mode::Ask;
  s.since = millis();
  s.last_check = 0;
  wake(s);
  draw_ask(s, 0, s.verify ? kPairVerifyTimeoutMs : kConfirmTimeoutMs);
}

void OledDisplay::confirm_tick(uint32_t elapsed, uint32_t total) {
  Impl& s = *impl_;
  if (s.mode != Mode::Ask || s.verify) return;
  const uint32_t now = millis();
  if (s.last_check && now - s.last_check < kFrameMs) return;
  s.last_check = now ? now : 1;
  draw_ask(s, elapsed, total ? total : 1);
}

void OledDisplay::autofill(const char* site, const char* username) {
  Impl& s = *impl_;
  set_site_user(s, site, username);
  s.mode = Mode::Notice;
  wake(s);
  draw_autofill(s);
}

void OledDisplay::notice(const char* text) { notice(text, Notice::Info); }

void OledDisplay::notice(const char* text, Notice kind) {
  Impl& s = *impl_;
  fit_text(text, s.note, sizeof s.note, kCols);
  s.kind = kind;
  s.mode = Mode::Notice;
  wake(s);
  draw_notice(s);
}

}  // namespace esp32
}  // namespace kalit
#endif  // ARDUINO
