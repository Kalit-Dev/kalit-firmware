#include <unity.h>
#include <string.h>
#include <vector>
#include "cobs.h"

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

static Bytes pattern(size_t n) {
  Bytes b(n);
  for (size_t i = 0; i < n; i++) b[i] = (uint8_t)((i * 37 + 11) % 256);
  return b;
}

struct Collected { std::vector<Bytes> frames; };
static void collect(const uint8_t* f, size_t n, void* ctx) {
  static_cast<Collected*>(ctx)->frames.emplace_back(f, f + n);
}
static Bytes frame(const Bytes& data) {
  Bytes out(data.size() * 2 + 16);
  size_t n = encode_frame(data.data(), data.size(), out.data(), out.size());
  out.resize(n);
  return out;
}

void test_cobs_round_trips() {
  for (size_t n : {0u, 1u, 3u, 254u, 255u, 300u}) {
    Bytes data = pattern(n);
    Bytes enc(n + n / 254 + 2), dec(n + 2);
    size_t el = cobs_encode(data.data(), n, enc.data(), enc.size());
    TEST_ASSERT_GREATER_THAN(0, el);
    for (size_t i = 0; i < el; i++) TEST_ASSERT_NOT_EQUAL(0, enc[i]);
    size_t dl = 0;
    TEST_ASSERT_TRUE(cobs_decode(enc.data(), el, dec.data(), dec.size(), &dl));
    TEST_ASSERT_EQUAL(n, dl);
    if (n) TEST_ASSERT_EQUAL_MEMORY(data.data(), dec.data(), n);
  }
}

void test_cobs_decode_rejects_bad_input() {
  uint8_t out[8];
  size_t n;
  const uint8_t zero_inside[] = {3, 1, 0, 2};
  const uint8_t overrun[] = {5, 1, 2};
  TEST_ASSERT_FALSE(cobs_decode(zero_inside, sizeof zero_inside, out, sizeof out, &n));
  TEST_ASSERT_FALSE(cobs_decode(overrun, sizeof overrun, out, sizeof out, &n));
  TEST_ASSERT_FALSE(cobs_decode(zero_inside, 0, out, sizeof out, &n));
}

void test_crc16_check_value() {
  const char* s = "123456789";
  TEST_ASSERT_EQUAL_HEX16(0x29b1, crc16((const uint8_t*)s, 9));
}

void test_encode_frame_matches_typescript_transcript() {
  // docs/protocol-v0.2.md §7: Noise ciphertext 'req' va uning kadri (TS bilan bir xil bayt).
  Bytes req = hex("3eccf2ca863ef8d5207926016a5eabd08bcf846d1bcc2b368628b9c24b0f271fd26e9b3c");
  Bytes expected = hex("00273eccf2ca863ef8d5207926016a5eabd08bcf846d1bcc2b368628b9c24b0f271fd26e9b3ce51600");
  TEST_ASSERT_TRUE(frame(req) == expected);
}

void test_assembler_single_split_and_multiple() {
  FrameAssembler a;
  Collected c;
  Bytes f = frame({9, 0, 8, 7});
  TEST_ASSERT_EQUAL(0, a.push(f.data(), 2, collect, &c));
  TEST_ASSERT_EQUAL(1, a.push(f.data() + 2, f.size() - 2, collect, &c));
  TEST_ASSERT_TRUE(c.frames[0] == Bytes({9, 0, 8, 7}));

  Bytes two = frame({1});
  Bytes second = frame({2});
  two.insert(two.end(), second.begin(), second.end());
  Collected c2;
  TEST_ASSERT_EQUAL(2, a.push(two.data(), two.size(), collect, &c2));
  TEST_ASSERT_TRUE(c2.frames[1] == Bytes({2}));
}

void test_assembler_drops_log_lines_and_bad_frames() {
  FrameAssembler a;
  Collected c;
  const char* log = "I (123) boot: ready\n";
  Bytes in(log, log + strlen(log));
  Bytes f = frame({4, 5});
  in.insert(in.end(), f.begin(), f.end());
  a.push(in.data(), in.size(), collect, &c);
  TEST_ASSERT_EQUAL(1, c.frames.size());
  TEST_ASSERT_TRUE(c.frames[0] == Bytes({4, 5}));

  // log qatori '\n' bilan tugab, 0x00 dan oldin kelganda ham (to'g'ri COBS bo'lsa ham) CRC tashlaydi
  Collected c2;
  const char* log2 = "E (9) nvs: err\n";
  Bytes in2(log2, log2 + strlen(log2));
  in2.push_back(0);
  Bytes f2 = frame({7});
  in2.insert(in2.end(), f2.begin(), f2.end());
  a.push(in2.data(), in2.size(), collect, &c2);
  TEST_ASSERT_EQUAL(1, c2.frames.size());
  TEST_ASSERT_TRUE(c2.frames[0] == Bytes({7}));

  // noto'g'ri CRC
  Bytes bad = {0, 4, 1, 2, 3, 1, 1, 0};
  Collected c3;
  a.push(bad.data(), bad.size(), collect, &c3);
  TEST_ASSERT_EQUAL(0, c3.frames.size());
}

void test_assembler_drops_oversize_and_recovers() {
  FrameAssembler a;
  Collected c;
  Bytes big = frame(pattern(KALIT_MAX_FRAME + 1));
  // encode_frame buferi katta bo'lishi kerak; yuqoridagi frame() 2x+16 yetadi
  a.push(big.data(), big.size(), collect, &c);
  TEST_ASSERT_EQUAL(0, c.frames.size());
  Bytes ok = frame({1});
  a.push(ok.data(), ok.size(), collect, &c);
  TEST_ASSERT_EQUAL(1, c.frames.size());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_cobs_round_trips);
  RUN_TEST(test_cobs_decode_rejects_bad_input);
  RUN_TEST(test_crc16_check_value);
  RUN_TEST(test_encode_frame_matches_typescript_transcript);
  RUN_TEST(test_assembler_single_split_and_multiple);
  RUN_TEST(test_assembler_drops_log_lines_and_bad_frames);
  RUN_TEST(test_assembler_drops_oversize_and_recovers);
  return UNITY_END();
}
