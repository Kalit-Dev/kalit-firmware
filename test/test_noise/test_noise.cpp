#include <unity.h>
#include <string.h>
#include <vector>
#include "noise_xx.h"
#include "vectors.h"

using namespace kalit;
using Bytes = std::vector<uint8_t>;

static Bytes hex(const char* s) {
  Bytes out;
  for (size_t i = 0; s[i] && s[i + 1]; i += 2) {
    auto nib = [](char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
    out.push_back((uint8_t)((nib(s[i]) << 4) | nib(s[i + 1])));
  }
  return out;
}

static KeyPair keypair(const Bytes& priv) {
  KeyPair k;
  memcpy(k.priv, priv.data(), 32);
  TEST_ASSERT_TRUE(crypto::x25519_public(k.priv, k.pub));
  return k;
}

struct FakeRng : Rng {
  void fill(uint8_t* b, size_t n) override { for (size_t i = 0; i < n; i++) b[i] = (uint8_t)(i + 1); }
};

static Bytes read_ok(NoiseResponder& r, const Bytes& msg) {
  uint8_t payload[256];
  size_t n = 0;
  TEST_ASSERT_TRUE(r.read_message(msg.data(), msg.size(), payload, sizeof payload, &n));
  return Bytes(payload, payload + n);
}

static Bytes write_ok(NoiseResponder& r, const Bytes& payload) {
  uint8_t out[256];
  size_t n = r.write_message(payload.data(), payload.size(), out, sizeof out);
  TEST_ASSERT_GREATER_THAN(0, n);
  return Bytes(out, out + n);
}

static Bytes encrypt(CipherState& c, const Bytes& pt) {
  uint8_t out[256];
  size_t n = c.encrypt(pt.data(), pt.size(), out, sizeof out);
  TEST_ASSERT_GREATER_THAN(0, n);
  return Bytes(out, out + n);
}

static bool decrypt(CipherState& c, const Bytes& ct, Bytes* pt) {
  uint8_t out[256];
  size_t n = 0;
  if (!c.decrypt(ct.data(), ct.size(), out, sizeof out, &n)) return false;
  pt->assign(out, out + n);
  return true;
}

void test_official_vector_responder() {
  FakeRng rng;
  KeyPair s = keypair(hex(V_RESP_STATIC)), e = keypair(hex(V_RESP_EPH));
  Bytes prologue = hex(V_PROLOGUE);
  NoiseResponder r(s, rng, &e, prologue.data(), prologue.size());

  TEST_ASSERT_TRUE(read_ok(r, hex(V_CT_0)) == hex(V_PAYLOAD_0));
  TEST_ASSERT_TRUE(write_ok(r, hex(V_PAYLOAD_1)) == hex(V_CT_1));
  TEST_ASSERT_TRUE(read_ok(r, hex(V_CT_2)) == hex(V_PAYLOAD_2));
  TEST_ASSERT_TRUE(r.complete());
  TEST_ASSERT_TRUE(Bytes(r.handshake_hash(), r.handshake_hash() + 32) == hex(V_HASH));

  CipherState send, recv;
  TEST_ASSERT_TRUE(r.split(send, recv));
  TEST_ASSERT_TRUE(encrypt(send, hex(V_PAYLOAD_3)) == hex(V_CT_3));  // responder -> initiator
  Bytes pt;
  TEST_ASSERT_TRUE(decrypt(recv, hex(V_CT_4), &pt));                // initiator -> responder
  TEST_ASSERT_TRUE(pt == hex(V_PAYLOAD_4));
  TEST_ASSERT_TRUE(encrypt(send, hex(V_PAYLOAD_5)) == hex(V_CT_5));
}

void test_pairing_code_of_vector_hash() {
  char code[5];
  Bytes h = hex(V_HASH);
  pairing_code(h.data(), code);
  TEST_ASSERT_EQUAL_STRING("62", code);  // SAS: 2 xona
}

void test_pairing_code_is_zero_padded_two_digits() {
  char code[5];
  Bytes h(32, 0x0d);  // SHA-256(0x0d*32 || "kalit/pair") BE uint32 % 100 = 5
  pairing_code(h.data(), code);
  TEST_ASSERT_EQUAL_STRING("05", code);
  TEST_ASSERT_EQUAL(0, code[2]);
}

void test_kalit_transcript_matches_typescript() {
  FakeRng rng;
  Bytes sp(32, 3), ep(32, 4);
  KeyPair s = keypair(sp), e = keypair(ep);
  NoiseResponder r(s, rng, &e);  // default prologue "kalit/0.2"

  TEST_ASSERT_EQUAL(0, read_ok(r, hex(T_MSG1)).size());
  TEST_ASSERT_TRUE(write_ok(r, hex(T_MSG2_PAYLOAD)) == hex(T_MSG2));
  TEST_ASSERT_TRUE(read_ok(r, hex(T_MSG3)) == hex(T_MSG3_PAYLOAD));
  TEST_ASSERT_TRUE(Bytes(r.handshake_hash(), r.handshake_hash() + 32) == hex(T_HASH));

  char code[5];
  pairing_code(r.handshake_hash(), code);
  TEST_ASSERT_EQUAL_STRING(T_SAS, code);

  CipherState send, recv;
  TEST_ASSERT_TRUE(r.split(send, recv));
  Bytes pt;
  TEST_ASSERT_TRUE(decrypt(recv, hex(T_REQ), &pt));
  TEST_ASSERT_TRUE(pt == hex(T_CBOR_REQ));
  // initiator static key (0x01*32) ni ham bilishi kerak
  KeyPair init = keypair(Bytes(32, 1));
  TEST_ASSERT_EQUAL_MEMORY(init.pub, r.remote_static(), 32);
}

void test_tampered_handshake_message_fails() {
  FakeRng rng;
  Bytes sp(32, 3), ep(32, 4);
  KeyPair s = keypair(sp), e = keypair(ep);
  NoiseResponder r(s, rng, &e);
  read_ok(r, hex(T_MSG1));
  write_ok(r, hex(T_MSG2_PAYLOAD));
  Bytes bad = hex(T_MSG3);
  bad.back() ^= 1;
  uint8_t payload[64];
  size_t n;
  TEST_ASSERT_FALSE(r.read_message(bad.data(), bad.size(), payload, sizeof payload, &n));
  TEST_ASSERT_FALSE(r.complete());
}

void test_out_of_order_and_short_messages_fail() {
  FakeRng rng;
  Bytes sp(32, 3);
  KeyPair s = keypair(sp);
  NoiseResponder r(s, rng);
  uint8_t out[64];
  TEST_ASSERT_EQUAL(0, r.write_message(nullptr, 0, out, sizeof out));  // msg1 dan oldin yozib bo'lmaydi
  uint8_t shortmsg[10] = {0};
  size_t n;
  TEST_ASSERT_FALSE(r.read_message(shortmsg, sizeof shortmsg, out, sizeof out, &n));
}

void test_replayed_or_flipped_transport_frame_fails() {
  FakeRng rng;
  Bytes sp(32, 3), ep(32, 4);
  KeyPair s = keypair(sp), e = keypair(ep);
  NoiseResponder r(s, rng, &e);
  read_ok(r, hex(T_MSG1));
  write_ok(r, hex(T_MSG2_PAYLOAD));
  read_ok(r, hex(T_MSG3));
  CipherState send, recv;
  TEST_ASSERT_TRUE(r.split(send, recv));
  Bytes pt;
  TEST_ASSERT_TRUE(decrypt(recv, hex(T_REQ), &pt));
  TEST_ASSERT_FALSE(decrypt(recv, hex(T_REQ), &pt));  // replay: nonce oldinga ketgan
  Bytes flipped = hex(T_REQ);
  flipped[0] ^= 1;
  CipherState send2, recv2;
  NoiseResponder r2(s, rng, &e);
  read_ok(r2, hex(T_MSG1));
  write_ok(r2, hex(T_MSG2_PAYLOAD));
  read_ok(r2, hex(T_MSG3));
  TEST_ASSERT_TRUE(r2.split(send2, recv2));
  TEST_ASSERT_FALSE(decrypt(recv2, flipped, &pt));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_official_vector_responder);
  RUN_TEST(test_pairing_code_of_vector_hash);
  RUN_TEST(test_pairing_code_is_zero_padded_two_digits);
  RUN_TEST(test_kalit_transcript_matches_typescript);
  RUN_TEST(test_tampered_handshake_message_fails);
  RUN_TEST(test_out_of_order_and_short_messages_fail);
  RUN_TEST(test_replayed_or_flipped_transport_frame_fails);
  return UNITY_END();
}
