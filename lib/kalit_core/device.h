#pragma once
// Qurilma: kadr -> Noise handshake -> buyruq dispatcher. Protokol: docs/protocol-v0.2.md (kalit-extension).
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include "cbor.h"
#include "cobs.h"
#include "confirm.h"
#include "factory_gesture.h"
#include "hal.h"
#include "noise_xx.h"
#include "vault.h"

namespace kalit {

constexpr size_t kMaxHosts = 4;

class Device {
 public:
  static constexpr const char* kFirmware = "1.5.0";

  Device(Link& link, Rng& rng, Store& store, Button& button, Clock& clock, Led& led, Log& log);

  /// Qurilma kaliti va vault holatini yuklaydi (yo'q bo'lsa yaratadi).
  void begin();
  /// Ixtiyoriy ekran (nullptr = yo'q). begin() dan oldin o'rnating.
  void set_display(Display* d) { display_ = d; }
  /// Ixtiyoriy buzzer (nullptr = yo'q).
  void set_buzzer(Buzzer* b) { buzzer_ = b; }
  /// Bitta iteratsiya: portdan o'qiydi va tayyor kadrlarni qayta ishlaydi. Tasdiq paytida bloklaydi.
  void loop();

 private:
  enum class Conn { Idle, Handshake, Open };

  static void frame_thunk(const uint8_t* data, size_t n, void* self);
  void on_frame(const uint8_t* data, size_t n);
  bool start_handshake(const uint8_t* msg, size_t n);
  bool finish_handshake(const uint8_t* msg, size_t n);
  void reset_conn();
  // Import sessiyasi: bitta tugma tasdig'i bilan count ta ADD_ENTRY (faqat ADD_ENTRY yengillashadi).
  void end_import(bool notify);
  bool import_expired() const { return import_active_ && (int32_t)(clock_.ms() - import_deadline_) >= 0; }

  // Shifrlangan zaxira sessiyasi (protokol v0.6): EXPORT_* yoki RESTORE_* (bir vaqtda faqat bittasi, import bilan ham emas).
  enum class Backup { None, Export, Restore };
  void auto_lock();
  void end_backup(const char* notice);  // kalit nolga yoziladi; notice != nullptr bo'lsa OLED xabari
  bool backup_expired() const { return backup_ != Backup::None && (int32_t)(clock_.ms() - backup_deadline_) >= 0; }

  // Pairing (protokol v0.11): PAIR_HOST bloklamaydi; javob PAIR_VERIFY (yoki verify taymeri) dan keyin yuboriladi.
  // Verify bosqichida tugma o'qilmaydi; tugma bosqichi faqat PAIR_VERIFY{match:true} dan keyin.
  void finish_pair(bool match, uint32_t verify_id);
  void cancel_pair(Err e);  // verify taymeri: PAIR_HOST'ga xato javobi
  void drop_pair();         // kanal yopildi: javobsiz tozalash
  bool pair_expired() const { return pair_pending_ && (int32_t)(clock_.ms() - pair_deadline_) >= 0; }

  void handle_request(const uint8_t* cbor, size_t n);
  void dispatch(const Request& r);

  bool trusted() const;
  bool host_slot_free(int* slot) const;
  void load_hosts();
  void save_host(int slot);
  /// Hostlar, sessiyalar va xotirani tozalab, yangi qurilma kaliti yaratadi. false = xotirani to'liq o'chirib bo'lmadi.
  bool factory_reset();
  /// Tugma harakati (factory_gesture.h) tugallandi: tasdiq oynasi, qabul qilinsa to'liq tozalash. Bloklaydi.
  void offer_factory_reset();
  // TOTP vaqt pog'onasi (v0.9): qurilma ko'rgan eng katta tasdiqlangan host vaqti; orqaga qaytarishdan himoya.
  void load_time_floor();
  void accept_time(uint64_t now);

  ConfirmResult confirm(const char* action, const char* site, const char* username, const char* code);
  /// v0.12: tugmasiz fill qurilmada ko'rinadi va eshitiladi. Parol javobi yuborilgandan KEYIN chaqiriladi.
  void signal_autofill(const char* site, const char* username);
  void send_cbor(const CborWriter& w);
  void respond_error(uint32_t id, Err e);
  void respond_empty(uint32_t id);
  void send_event_simple(const char* name);

  Link& link_;
  Rng& rng_;
  Store& store_;
  Button& button_;
  Clock& clock_;
  Led& led_;
  Log& log_;
  Display* display_ = nullptr;
  Buzzer* buzzer_ = nullptr;
  bool import_active_ = false;
  uint32_t import_left_ = 0, import_added_ = 0, import_deadline_ = 0;
  Backup backup_ = Backup::None;
  uint8_t backup_key_[32] = {0};
  uint32_t backup_count_ = 0, backup_deadline_ = 0;
  uint8_t restore_seen_[(kMaxEntries + 7) / 8] = {0};  // qabul qilingan indekslar bitmaskasi
  uint32_t restore_done_ = 0, restore_added_ = 0, restore_skipped_ = 0;
  uint64_t time_floor_ = 0, time_floor_saved_ = 0;
  bool time_floor_loaded_ = false;
  uint32_t last_activity_ = 0;  // oxirgi so'rov / tasdiq vaqti (auto-lock uchun)
  uint32_t notice_until_ = 0;  // 0 = xabar yo'q; aks holda idle() ga qaytish vaqti
  // Oxirgi tugmasiz fill (v0.12). reset_conn / lock bularni tozalamaydi: qayta ulanish oraliqni nolga tushirmaydi.
  bool silent_used_ = false;
  uint32_t silent_at_ = 0;
  void show_notice(const char* text, Notice kind = Notice::Info);
  // Signal ekrani oynasi (kSilentNoticeMs): uni faqat boshqa buyruqning tasdiq ekrani almashtiradi. Tugmasiz hodisalar
  // (kanal uzilishi, sessiya tugashi va ularning xabarlari) uni muddatidan oldin o'chirmaydi. Faqat meta saqlanadi.
  uint32_t af_until_ = 0;  // 0 = oyna yo'q
  char af_site_[kMaxSite + 1] = {0}, af_user_[kMaxUser + 1] = {0};
  bool autofill_active() const { return af_until_ && (int32_t)(clock_.ms() - af_until_) < 0; }
  void forget_autofill();
  void go_idle();  // kutish ekrani; signal oynasi ochiq bo'lsa signal ekrani qayta chiziladi
  void show_event_notice(const char* text, Notice kind);  // tugma bosilmagan hodisa xabari: oyna ochiqligida ko'rsatilmaydi
  FactoryGesture gesture_;
  Vault vault_;
  FrameAssembler assembler_;

  KeyPair device_key_{};
  uint8_t hosts_[kMaxHosts][32];
  bool host_used_[kMaxHosts] = {false, false, false, false};

  Conn conn_ = Conn::Idle;
  std::optional<NoiseResponder> hs_;
  CipherState send_, recv_;
  uint8_t host_key_[32] = {0};
  char sas_[5] = {0};
  bool pair_pending_ = false;
  uint32_t pair_id_ = 0, pair_deadline_ = 0;
  uint8_t pair_key_[32] = {0};  // PAIR_HOST paytidagi host_key_: faqat shu kalit pin qilinadi

  uint8_t out_[KALIT_MAX_FRAME + 256];
  uint8_t ct_[KALIT_MAX_FRAME + crypto::kTagLen + 16];
};

}  // namespace kalit
