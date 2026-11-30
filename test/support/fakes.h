#pragma once
// Testlar uchun HAL soxtalari (apparatsiz).
#include <algorithm>
#include <string.h>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
#include "hal.h"

namespace fake {

struct MemStore : kalit::Store {
  std::map<std::string, std::vector<uint8_t>> data;
  std::string crash_after_put;  // shu kalitga yozilgandan keyin exception (elektr o'chishi)
  std::string fail_put;         // shu kalitga put() false qaytaradi (NVS to'lgan)
  bool ready = true;            // false: NVS begin() chaqirilmagan (get() hech narsa topmaydi)
  std::vector<std::string> erased;
  bool get(const char* k, uint8_t* buf, size_t cap, size_t* n) override {
    if (!ready) return false;
    auto it = data.find(k);
    if (it == data.end() || it->second.size() > cap) return false;
    memcpy(buf, it->second.data(), it->second.size());
    *n = it->second.size();
    return true;
  }
  bool put(const char* k, const uint8_t* buf, size_t n) override {
    if (!ready || fail_put == k) return false;
    data[k] = std::vector<uint8_t>(buf, buf + n);
    if (crash_after_put == k) throw std::runtime_error("power cut");
    return true;
  }
  void erase(const char* k) override {
    erased.push_back(k);
    data.erase(k);
  }
  void eraseAll() override {
    erased.push_back("*");
    data.clear();
  }
  bool fail_purge = false;  // jismoniy o'chirish muvaffaqiyatsiz
  int purges = 0;
  bool purge() override {
    purges++;
    eraseAll();
    return !fail_purge;
  }
  bool contains(const std::string& needle) const {
    for (auto& kv : data) {
      auto& v = kv.second;
      if (needle.size() <= v.size() &&
          std::search(v.begin(), v.end(), needle.begin(), needle.end()) != v.end())
        return true;
    }
    return false;
  }
};

struct SeqRng : kalit::Rng {
  uint32_t x = 12345;
  void fill(uint8_t* b, size_t n) override {
    for (size_t i = 0; i < n; i++) {
      x = x * 1664525u + 1013904223u;
      b[i] = (uint8_t)(x >> 24);
    }
  }
};

struct FakeClock : kalit::Clock {
  uint32_t t = 0;
  uint32_t ms() override { return t; }
  void delay_ms(uint32_t d) override { t += d; }
};

struct FakeLed : kalit::Led {
  int toggles = 0;
  bool on = false;
  void set(bool v) override {
    if (v != on) toggles++;
    on = v;
  }
};

struct FakeBuzzer : kalit::Buzzer {
  int chirps = 0;
  int rejects = 0;
  int silent_chirps = 0;  // tugmasiz fill signali (chirp())
  bool on = false;
  void rejected() override { rejects++; }
  void chirp() override { silent_chirps++; }
  void set(bool v) override {
    if (v && !on) chirps++;
    on = v;
  }
};

struct FakeDisplay : kalit::Display {
  // "idle" | "ask:<action>|<site>|<user>|<code>" (masalan "ask:pairverify|||1234", "ask:pair|||1234") | "notice:<text>"
  // | "autofill:<site>|<user>"
  std::vector<std::string> events;
  void idle() override { events.emplace_back("idle"); }
  void ask(const char* a, const char* s, const char* u, const char* c) override {
    events.push_back(std::string("ask:") + a + "|" + (s ? s : "") + "|" + (u ? u : "") + "|" + (c ? c : ""));
  }
  void notice(const char* t) override { events.push_back(std::string("notice:") + t); }
  void autofill(const char* s, const char* u) override {
    events.push_back(std::string("autofill:") + (s ? s : "") + "|" + (u ? u : ""));
  }
};

struct FakeLog : kalit::Log {
  std::vector<std::string> lines;
  void line(const char* s) override { lines.emplace_back(s); }
};

/// Belgilangan vaqtda bosish qaytaradi.
struct TimedButton : kalit::Button {
  FakeClock& clock;
  struct Ev { uint32_t at; kalit::Press p; };
  std::vector<Ev> events;
  struct Hold { uint32_t from, to; };  // [from, to) oralig'ida tugma bosilgan
  std::vector<Hold> holds;
  explicit TimedButton(FakeClock& c) : clock(c) {}
  bool down() override {
    for (const Hold& h : holds)
      if (clock.t >= h.from && clock.t < h.to) return true;
    return false;
  }
  kalit::Press poll() override {
    for (size_t i = 0; i < events.size(); i++) {
      if (events[i].at <= clock.t) {
        kalit::Press p = events[i].p;
        events.erase(events.begin() + i);
        return p;
      }
    }
    return kalit::Press::None;
  }
};

/// Har poll'da navbatdagi bosishni (bo'lsa) qaytaradi, 500 ms guard'dan keyin.
struct AutoButton : kalit::Button {
  FakeClock& clock;
  kalit::Press next = kalit::Press::None;
  uint32_t armed_at = 0;
  explicit AutoButton(FakeClock& c) : clock(c) {}
  bool down() override { return false; }
  kalit::Press poll() override {
    if (next == kalit::Press::None) return kalit::Press::None;
    if (clock.t < armed_at + 600) return kalit::Press::None;
    kalit::Press p = next;
    next = kalit::Press::None;
    return p;
  }
};

}  // namespace fake
