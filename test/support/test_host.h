#pragma once
// Test tomoni: Noise INITIATOR (host) va Device bilan jim ishlaydigan "stend". Faqat testlar uchun.
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "cbor.h"
#include "cobs.h"
#include "device.h"
#include "fakes.h"
#include "noise_xx.h"

namespace testhost {

using Bytes = std::vector<uint8_t>;
using namespace kalit;

// ---- minimal CBOR daraxti (testlarda javoblarni o'qish uchun) ----
struct V {
  enum T { U, S, B, N, A, M, Y } t = N;
  uint64_t u = 0;
  std::string s;
  bool b = false;
  std::vector<V> a;
  std::vector<std::pair<std::string, V>> m;
  const V* get(const char* k) const {
    for (auto& kv : m) if (kv.first == k) return &kv.second;
    return nullptr;
  }
};

inline bool parse_v(const uint8_t* b, size_t n, size_t* pos, V* out) {
  if (*pos >= n) return false;
  const uint8_t ib = b[(*pos)++];
  const uint8_t major = ib >> 5, ai = ib & 31;
  uint64_t arg = ai;
  if (ai >= 24) {
    if (ai > 27) return false;
    int bytes = 1 << (ai - 24);
    if (n - *pos < (size_t)bytes) return false;
    arg = 0;
    for (int i = 0; i < bytes; i++) arg = (arg << 8) | b[(*pos)++];
  }
  switch (major) {
    case 0: out->t = V::U; out->u = arg; return true;
    case 2:
      if (n - *pos < arg) return false;
      out->t = V::Y; out->s.assign((const char*)b + *pos, arg); *pos += arg; return true;
    case 3:
      if (n - *pos < arg) return false;
      out->t = V::S; out->s.assign((const char*)b + *pos, arg); *pos += arg; return true;
    case 4:
      out->t = V::A;
      for (uint64_t i = 0; i < arg; i++) { V e; if (!parse_v(b, n, pos, &e)) return false; out->a.push_back(e); }
      return true;
    case 5:
      out->t = V::M;
      for (uint64_t i = 0; i < arg; i++) {
        V k, v;
        if (!parse_v(b, n, pos, &k) || k.t != V::S || !parse_v(b, n, pos, &v)) return false;
        out->m.emplace_back(k.s, v);
      }
      return true;
    case 7:
      if (arg == 20 || arg == 21) { out->t = V::B; out->b = arg == 21; return true; }
      if (arg == 22) { out->t = V::N; return true; }
      return false;
  }
  return false;
}

inline V decode(const Bytes& b) {
  V v;
  size_t pos = 0;
  if (!parse_v(b.data(), b.size(), &pos, &v)) v.t = V::N;
  return v;
}

// ---- Link: host <-> qurilma xotira kanali ----
struct LoopLink : Link {
  Bytes to_device, from_device;
  size_t read(uint8_t* buf, size_t cap) override {
    size_t n = std::min(cap, to_device.size());
    memcpy(buf, to_device.data(), n);
    to_device.erase(to_device.begin(), to_device.begin() + n);
    return n;
  }
  void write(const uint8_t* buf, size_t n) override { from_device.insert(from_device.end(), buf, buf + n); }
};

// ---- Qurilma + soxta HAL'lar ----
struct Rig {
  fake::MemStore store;
  fake::SeqRng rng;
  fake::FakeClock clock;
  fake::TimedButton button;
  fake::FakeLed led;
  fake::FakeLog log;
  fake::FakeDisplay display;
  LoopLink link;
  std::unique_ptr<Device> dev;

  Rig() : button(clock) { boot(); }
  void boot() {
    dev.reset(new Device(link, rng, store, button, clock, led, log));
    dev->set_display(&display);
    dev->begin();
  }
  /// Qurilmaga kadr yuboradi va javob kadrlarini qaytaradi.
  std::vector<Bytes> exchange(const Bytes& payload) {
    Bytes f(payload.size() * 2 + 16);
    f.resize(encode_frame(payload.data(), payload.size(), f.data(), f.size()));
    link.to_device.insert(link.to_device.end(), f.begin(), f.end());
    for (int i = 0; i < 200 && !link.to_device.empty(); i++) dev->loop();
    return drain();
  }
  std::vector<Bytes> drain() {
    struct Col { std::vector<Bytes> v; } c;
    FrameAssembler a;
    a.push(link.from_device.data(), link.from_device.size(),
           [](const uint8_t* d, size_t n, void* ctx) { static_cast<Col*>(ctx)->v.emplace_back(d, d + n); }, &c);
    link.from_device.clear();
    return c.v;
  }
  /// n ms dan keyin berilgan bosish.
  void press_after(uint32_t ms, Press p) { button.events.push_back({clock.t + ms, p}); }
};

// ---- Noise initiator ----
class Host {
 public:
  explicit Host(uint8_t seed) {
    memset(s.priv, seed, 32);
    crypto::x25519_public(s.priv, s.pub);
    memset(e.priv, (uint8_t)(seed + 100), 32);
    crypto::x25519_public(e.priv, e.pub);
  }
  KeyPair s, e;
  Bytes device_pub;
  std::string sas;
  CipherState send, recv;
  bool open = false;
  uint32_t next_id = 1;

  Bytes msg1() {
    init();
    mix_hash(e.pub, 32);
    Bytes out(e.pub, e.pub + 32);
    mix_hash(nullptr, 0);  // bo'sh payload
    return out;
  }

  /// msg2 ni o'qiydi; msg3 ni qaytaradi (bo'sh = xato). hello_v: msg3 payload'idagi versiya.
  Bytes finish(const Bytes& msg2, uint64_t hello_v = 1) {
    if (msg2.size() < 80) return {};
    memcpy(re, msg2.data(), 32);
    mix_hash(re, 32);
    uint8_t dh[32];
    crypto::x25519(e.priv, re, dh);
    mix_key(dh);
    uint8_t rs[48];
    size_t n;
    if (!dec_hash(msg2.data() + 32, 48, rs, &n)) return {};
    device_pub.assign(rs, rs + 32);
    crypto::x25519(e.priv, rs, dh);  // es
    mix_key(dh);
    uint8_t payload[64];
    if (!dec_hash(msg2.data() + 80, msg2.size() - 80, payload, &n)) return {};
    // msg3: s, se
    uint8_t out[160];
    size_t o = enc_hash(s.pub, 32, out);
    crypto::x25519(s.priv, re, dh);  // se
    mix_key(dh);
    uint8_t hello[32];
    CborWriter w(hello, sizeof hello);
    w.map(2); w.text("v"); w.uint(hello_v); w.text("name"); w.text("TestHost");
    o += enc_hash(hello, w.size(), out + o);
    // split: initiator send = k1
    uint8_t k1[32], k2[32];
    hkdf(ck, nullptr, 0, k1, k2);
    send.init(k1);
    recv.init(k2);
    char code[5];
    pairing_code(h, code);
    sas = code;
    open = true;
    return Bytes(out, out + o);
  }

  /// Shifrlangan so'rov (kadr payload'i).
  Bytes request(const char* cmd, const std::function<void(CborWriter&)>& params, uint32_t* id_out = nullptr) {
    uint8_t buf[4096];
    CborWriter w(buf, sizeof buf);
    const uint32_t id = next_id++;
    if (id_out) *id_out = id;
    w.map(3);
    w.text("i"); w.uint(id);
    w.text("c"); w.text(cmd);
    w.text("p");
    params(w);
    uint8_t ct[4200];
    size_t n = send.encrypt(buf, w.size(), ct, sizeof ct);
    return Bytes(ct, ct + n);
  }

  /// Qurilmadan kelgan shifrlangan kadrni ochadi.
  V open_frame(const Bytes& frame) {
    uint8_t pt[8300];
    size_t n = 0;
    if (!recv.decrypt(frame.data(), frame.size(), pt, sizeof pt, &n)) return V();
    return decode(Bytes(pt, pt + n));
  }

 private:
  uint8_t h[32], ck[32], re[32];
  CipherState hs;

  static void hkdf(const uint8_t* ck_, const uint8_t* ikm, size_t n, uint8_t o1[32], uint8_t o2[32]) {
    uint8_t temp[32], buf[33];
    crypto::hmac_sha256(ck_, 32, ikm, n, temp);
    const uint8_t one = 1;
    crypto::hmac_sha256(temp, 32, &one, 1, o1);
    memcpy(buf, o1, 32);
    buf[32] = 2;
    crypto::hmac_sha256(temp, 32, buf, 33, o2);
  }
  void init() {
    memcpy(h, "Noise_XX_25519_ChaChaPoly_SHA256", 32);
    memcpy(ck, h, 32);
    mix_hash((const uint8_t*)"kalit/0.2", 9);
    hs = CipherState();
  }
  void mix_hash(const uint8_t* d, size_t n) {
    Bytes b(h, h + 32);
    if (n) b.insert(b.end(), d, d + n);
    crypto::sha256(b.data(), b.size(), h);
  }
  void mix_key(const uint8_t* dh) {
    uint8_t ck2[32], k[32];
    hkdf(ck, dh, 32, ck2, k);
    memcpy(ck, ck2, 32);
    hs.init(k);
  }
  size_t enc_hash(const uint8_t* pt, size_t n, uint8_t* out) {
    size_t r;
    if (hs.has_key()) r = hs.encrypt(pt, n, out, n + 16, h, 32);
    else { memcpy(out, pt, n); r = n; }
    mix_hash(out, r);
    return r;
  }
  bool dec_hash(const uint8_t* ct, size_t n, uint8_t* out, size_t* outn) {
    if (hs.has_key()) { if (!hs.decrypt(ct, n, out, n, outn, h, 32)) return false; }
    else { memcpy(out, ct, n); *outn = n; }
    mix_hash(ct, n);
    return true;
  }
};

/// Host bilan to'liq handshake. false = muvaffaqiyatsiz.
inline bool connect(Rig& rig, Host& host, uint64_t hello_v = 1) {
  auto r1 = rig.exchange(host.msg1());
  if (r1.size() != 1) return false;
  Bytes m3 = host.finish(r1[0], hello_v);
  if (m3.empty()) return false;
  rig.exchange(m3);
  return true;
}

struct Reply {
  V response;                 // {i, ok, r|e}
  std::vector<V> events;      // {ev, d?}
  bool ok() const { const V* o = response.get("ok"); return o && o->b; }
  std::string error() const { const V* e = response.get("e"); return e ? e->s : ""; }
  const V* result() const { return response.get("r"); }
};

inline Reply call(Rig& rig, Host& host, const char* cmd, const std::function<void(CborWriter&)>& params = [](CborWriter& w) { w.map(0); }) {
  auto frames = rig.exchange(host.request(cmd, params));
  Reply rep;
  for (auto& f : frames) {
    V v = host.open_frame(f);
    if (v.get("ev")) rep.events.push_back(v);
    else if (v.get("ok")) rep.response = v;
  }
  return rep;
}

// ---- ikki bosqichli oqimlar (v0.11: PAIR_HOST javobi kechiktiriladi) ----

inline std::vector<V> open_all(Host& host, const std::vector<Bytes>& frames) {
  std::vector<V> out;
  for (auto& f : frames) out.push_back(host.open_frame(f));  // nonce tartibi: ketma-ket
  return out;
}

/// So'rov yuboradi, javob kutmaydi: darhol chiqqan kadrlarni (hodisa/javob) qaytaradi.
inline std::vector<V> send(Rig& rig, Host& host, const char* cmd, const std::function<void(CborWriter&)>& params = [](CborWriter& w) { w.map(0); }, uint32_t* id_out = nullptr) {
  return open_all(host, rig.exchange(host.request(cmd, params, id_out)));
}

/// Bitta loop() iteratsiyasi (taymerlar uchun) va chiqqan kadrlar.
inline std::vector<V> pump(Rig& rig, Host& host) {
  rig.dev->loop();
  return open_all(host, rig.drain());
}

/// Kadrlar ichidan id'li javob (bo'lmasa bo'sh) va barcha hodisalar.
inline Reply reply_for(const std::vector<V>& frames, uint32_t id) {
  Reply rep;
  for (auto& v : frames) {
    if (v.get("ev")) rep.events.push_back(v);
    else if (v.get("ok") && v.get("i") && v.get("i")->u == id) rep.response = v;
  }
  return rep;
}

/// id'li javob kadrlar ichidagi o'rni (yo'q = -1).
inline int index_of_response(const std::vector<V>& frames, uint32_t id) {
  for (size_t k = 0; k < frames.size(); k++)
    if (!frames[k].get("ev") && frames[k].get("i") && frames[k].get("i")->u == id) return (int)k;
  return -1;
}

inline void params_match(CborWriter& w, bool match) {
  w.map(1);
  w.text("match"); w.boolean(match);
}

/// To'liq pairing: PAIR_HOST -> (verify hodisasi) -> PAIR_VERIFY{match} -> (match=true bo'lsa) tugma bosqichi.
/// button: tugma bosqichidagi bosish (guard'dan keyin; Press::None = bosilmaydi).
/// Qaytaradi: PAIR_HOST javobi; events = barcha hodisalar. verify_out: PAIR_VERIFY javobi.
inline Reply pair_host(Rig& rig, Host& host, bool match = true, Reply* verify_out = nullptr, Press button = Press::Short) {
  uint32_t pid = 0, vid = 0;
  std::vector<V> all = send(rig, host, "PAIR_HOST", [](CborWriter& w) { w.map(0); }, &pid);
  if (index_of_response(all, pid) >= 0) return reply_for(all, pid);  // ishonchli host: darhol javob
  if (match && button != Press::None) rig.press_after(600, button);
  std::vector<V> second = send(rig, host, "PAIR_VERIFY", [&](CborWriter& w) { params_match(w, match); }, &vid);
  all.insert(all.end(), second.begin(), second.end());
  if (verify_out) *verify_out = reply_for(all, vid);
  return reply_for(all, pid);
}

}  // namespace testhost
