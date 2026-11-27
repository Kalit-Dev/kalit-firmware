#include "cbor.h"

namespace kalit {

void CborWriter::byte(uint8_t b) {
  if (len_ < cap_) buf_[len_++] = b;
  else ok_ = false;
}

void CborWriter::head(uint8_t major, uint64_t arg) {
  const uint8_t m = (uint8_t)(major << 5);
  if (arg < 24) {
    byte(m | (uint8_t)arg);
  } else if (arg <= 0xff) {
    byte(m | 24); byte((uint8_t)arg);
  } else if (arg <= 0xffff) {
    byte(m | 25); byte((uint8_t)(arg >> 8)); byte((uint8_t)arg);
  } else if (arg <= 0xffffffffULL) {
    byte(m | 26);
    for (int i = 3; i >= 0; i--) byte((uint8_t)(arg >> (8 * i)));
  } else {
    byte(m | 27);
    for (int i = 7; i >= 0; i--) byte((uint8_t)(arg >> (8 * i)));
  }
}

void CborWriter::text(const char* s, size_t n) {
  head(3, n);
  if (len_ + n > cap_) {
    ok_ = false;
    return;
  }
  memcpy(buf_ + len_, s, n);
  len_ += n;
}

void CborWriter::bytes(const uint8_t* p, size_t n) {
  head(2, n);
  if (len_ + n > cap_) {
    ok_ = false;
    return;
  }
  if (n) memcpy(buf_ + len_, p, n);
  len_ += n;
}

namespace {

struct Cursor {
  const uint8_t* b;
  size_t n, pos = 0;
};

struct Head {
  uint8_t major;
  uint64_t arg;
  bool simple;  // major 7
};

bool read_head(Cursor& c, Head* h) {
  if (c.pos >= c.n) return false;
  const uint8_t ib = c.b[c.pos++];
  h->major = ib >> 5;
  const uint8_t ai = ib & 0x1f;
  h->simple = h->major == 7;
  if (ai < 24) {
    h->arg = ai;
    return true;
  }
  if (ai > 27) return false;  // 28..30 zahira, 31 = indefinite: qo'llab-quvvatlanmaydi
  const int bytes = 1 << (ai - 24);
  if (c.n - c.pos < (size_t)bytes) return false;
  uint64_t v = 0;
  for (int i = 0; i < bytes; i++) v = (v << 8) | c.b[c.pos++];
  h->arg = v;
  return true;
}

bool skip_item(Cursor& c, int depth);

bool skip_children(Cursor& c, uint64_t count, int depth) {
  for (uint64_t i = 0; i < count; i++)
    if (!skip_item(c, depth + 1)) return false;
  return true;
}

bool skip_item(Cursor& c, int depth) {
  if (depth > 8) return false;
  Head h;
  if (!read_head(c, &h)) return false;
  switch (h.major) {
    case 0: case 1: return true;
    case 2: case 3:
      if (c.n - c.pos < h.arg) return false;
      c.pos += (size_t)h.arg;
      return true;
    case 4: return skip_children(c, h.arg, depth);
    case 5: return h.arg <= 0x7fffffff && skip_children(c, h.arg * 2, depth);
    case 7: return h.arg == 20 || h.arg == 21 || h.arg == 22;  // false/true/null
    default: return false;                                     // tag va boshqalar
  }
}

bool read_text(Cursor& c, Str* out) {
  Head h;
  if (!read_head(c, &h) || h.major != 3 || c.n - c.pos < h.arg) return false;
  out->p = c.b + c.pos;
  out->n = (size_t)h.arg;
  c.pos += (size_t)h.arg;
  return true;
}

bool read_bytes(Cursor& c, Str* out) {
  Head h;
  if (!read_head(c, &h) || h.major != 2 || c.n - c.pos < h.arg) return false;
  out->p = c.b + c.pos;
  out->n = (size_t)h.arg;
  c.pos += (size_t)h.arg;
  return true;
}

bool read_uint(Cursor& c, uint64_t* out) {
  Head h;
  if (!read_head(c, &h) || h.major != 0) return false;
  *out = h.arg;
  return true;
}

/// Faqat bir baytli CBOR false/true (0xf4/0xf5); boshqa tur (son, matn, null, 0xf8 shakli) = xato.
bool read_bool(Cursor& c, bool* out) {
  if (c.pos >= c.n) return false;
  const uint8_t b = c.b[c.pos];
  if (b != 0xf4 && b != 0xf5) return false;
  c.pos++;
  *out = b == 0xf5;
  return true;
}

bool read_map_head(Cursor& c, uint64_t* count) {
  Head h;
  if (!read_head(c, &h) || h.major != 5 || h.arg > 64) return false;
  *count = h.arg;
  return true;
}

bool parse_params(Cursor& c, Request* r) {
  uint64_t count;
  if (!read_map_head(c, &count)) return false;
  for (uint64_t i = 0; i < count; i++) {
    Str key;
    if (!read_text(c, &key)) return false;
    Str* target = nullptr;
    if (key.eq("origin")) target = &r->origin;
    else if (key.eq("site")) target = &r->site;
    else if (key.eq("username")) target = &r->username;
    else if (key.eq("title")) target = &r->title;
    else if (key.eq("password")) target = &r->password;
    else if (key.eq("masterPassword")) target = &r->master_password;
    else if (key.eq("id")) target = &r->entry_id;
    else if (key.eq("oldPassword")) target = &r->old_password;
    else if (key.eq("newPassword")) target = &r->new_password;
    else if (key.eq("kind")) target = &r->kind;
    else if (key.eq("note")) target = &r->note;
    else if (key.eq("passphrase")) target = &r->passphrase;
    else if (key.eq("purpose")) target = &r->purpose;
    if (target) {
      if (!read_text(c, target)) return false;
    } else if (key.eq("generateLength")) {
      uint64_t v;
      if (!read_uint(c, &v) || v > 0xffff) return false;
      r->has_generate_length = true;
      r->generate_length = (uint32_t)v;
    } else if (key.eq("charset") || key.eq("words")) {
      uint64_t v;
      if (!read_uint(c, &v)) return false;
      const uint32_t v32 = v > 0xffff ? 0xffff : (uint32_t)v;  // katta qiymat qurilmada INVALID_STATE
      if (key.eq("charset")) { r->has_charset = true; r->charset = v32; }
      else { r->has_words = true; r->words = v32; }
    } else if (key.eq("count")) {
      uint64_t v;
      if (!read_uint(c, &v)) return false;
      r->has_count = true;
      r->count = v > 0xffff ? 0xffff : (uint32_t)v;  // katta qiymat qurilmada INVALID_STATE
    } else if (key.eq("now")) {
      if (!read_uint(c, &r->now)) return false;
      r->has_now = true;
    } else if (key.eq("cursor")) {
      uint64_t v;
      if (!read_uint(c, &v)) return false;
      r->has_cursor = true;
      r->cursor = v > 0xffff ? 0xffff : (uint32_t)v;  // katta qiymat = oxiridan keyin: bo'sh sahifa
    } else if (key.eq("salt")) {
      if (!read_bytes(c, &r->salt)) return false;
    } else if (key.eq("blob")) {
      if (!read_bytes(c, &r->blob)) return false;
    } else if (key.eq("totp")) {
      if (!read_bytes(c, &r->totp)) return false;
    } else if (key.eq("iter") || key.eq("index")) {
      uint64_t v;
      if (!read_uint(c, &v)) return false;
      const uint32_t v32 = v > 0xffffffffULL ? 0xffffffffu : (uint32_t)v;
      if (key.eq("iter")) { r->has_iter = true; r->iter = v32; }
      else { r->has_index = true; r->index = v32; }
    } else if (key.eq("match")) {
      if (!read_bool(c, &r->match)) return false;
      r->has_match = true;
    } else if (key.eq("fillConfirm")) {
      if (!read_bool(c, &r->fill_confirm)) return false;
      r->has_fill_confirm = true;
    } else if (key.eq("slot")) {
      uint64_t v;
      if (!read_uint(c, &v) || v > 0xffff) return false;
      r->has_slot = true;
      r->slot = (uint32_t)v;
    } else if (!skip_item(c, 1)) {
      return false;
    }
  }
  return true;
}

}  // namespace

bool parse_request(const uint8_t* buf, size_t n, Request* out) {
  if (!buf || n == 0) return false;
  *out = Request();
  Cursor c{buf, n};
  uint64_t count;
  if (!read_map_head(c, &count)) return false;
  for (uint64_t i = 0; i < count; i++) {
    Str key;
    if (!read_text(c, &key)) return false;
    if (key.eq("i")) {
      uint64_t v;
      if (!read_uint(c, &v) || v > 0xffffffffULL) return false;
      out->has_id = true;
      out->id = (uint32_t)v;
    } else if (key.eq("c")) {
      if (!read_text(c, &out->cmd)) return false;
    } else if (key.eq("p")) {
      if (!parse_params(c, out)) return false;
    } else if (!skip_item(c, 1)) {
      return false;
    }
  }
  return out->has_id && out->cmd.set();
}

bool parse_backup_record(const uint8_t* buf, size_t n, BackupRecord* out) {
  *out = BackupRecord();
  if (!buf || n == 0) return false;
  Cursor c{buf, n};
  uint64_t count;
  if (!read_map_head(c, &count) || (count < 5 || count > 8)) return false;
  bool seen[8] = {};
  for (uint64_t i = 0; i < count; i++) {
    Str key;
    if (!read_text(c, &key)) return false;
    int idx = key.eq("s") ? 0 : key.eq("u") ? 1 : key.eq("p") ? 2 : key.eq("t") ? 3 : key.eq("k") ? 4 : key.eq("n") ? 5 : key.eq("o") ? 6 : key.eq("c") ? 7 : -1;
    if (idx < 0 || seen[idx]) return false;
    seen[idx] = true;
    if (idx == 4) {
      if (!read_uint(c, &out->k)) return false;
    } else if (idx == 7) {
      if (!read_uint(c, &out->c) || out->c != 0) return false;
      out->has_c = true;
    } else if (idx == 6) {
      if (!read_bytes(c, &out->o)) return false;
    } else if (!read_text(c, idx == 0 ? &out->s : idx == 1 ? &out->u : idx == 2 ? &out->p : idx == 3 ? &out->t : &out->n)) {
      return false;
    }
  }
  for (int k = 0; k < 5; k++)
    if (!seen[k]) return false;  // s,u,p,t,k majburiy; n,o,c ixtiyoriy
  return c.pos == c.n;
}

bool parse_hello(const uint8_t* buf, size_t n, uint64_t* v, Str* name) {
  if (!buf || n == 0) return false;
  Cursor c{buf, n};
  uint64_t count;
  if (!read_map_head(c, &count)) return false;
  bool has_v = false;
  *name = Str();
  for (uint64_t i = 0; i < count; i++) {
    Str key;
    if (!read_text(c, &key)) return false;
    if (key.eq("v")) {
      if (!read_uint(c, v)) return false;
      has_v = true;
    } else if (key.eq("name")) {
      if (!read_text(c, name)) return false;
    } else if (!skip_item(c, 1)) {
      return false;
    }
  }
  return has_v && name->set();
}

}  // namespace kalit
