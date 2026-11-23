#include <unity.h>
#include <string.h>
#include <string>
#include <vector>
#include "cbor.h"
#include "domain.h"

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

void test_writer_matches_typescript_bytes() {
  uint8_t buf[64];
  CborWriter w(buf, sizeof buf);
  w.map(3);
  w.text("c"); w.text("GET_STATUS");
  w.text("i"); w.uint(1);
  w.text("p"); w.map(0);
  TEST_ASSERT_TRUE(w.ok());
  Bytes expect = hex("a361636a4745545f5354415455536169016170a0");  // docs/protocol-v0.2.md §7
  TEST_ASSERT_TRUE(Bytes(buf, buf + w.size()) == expect);
}

void test_writer_integer_widths_and_overflow() {
  uint8_t buf[32];
  CborWriter w(buf, sizeof buf);
  w.uint(23); w.uint(24); w.uint(256); w.uint(70000); w.uint(5000000000ULL);
  TEST_ASSERT_TRUE(w.ok());
  TEST_ASSERT_TRUE(Bytes(buf, buf + w.size()) == hex("17" "1818" "190100" "1a00011170" "1b000000012a05f200"));
  uint8_t tiny[2];
  CborWriter o(tiny, sizeof tiny);
  o.text("too long for buffer");
  TEST_ASSERT_FALSE(o.ok());
}

void test_parse_request_any_key_order_and_params() {
  // {"p": {"origin":"https://a.b","site":"a.b","username":"ali","generateLength":20,"zzz":[1,2,{"x":1}]}, "i": 7, "c": "ADD_ENTRY"}
  uint8_t buf[256];
  CborWriter w(buf, sizeof buf);
  w.map(3);
  w.text("p"); w.map(5);
  w.text("origin"); w.text("https://a.b");
  w.text("site"); w.text("a.b");
  w.text("username"); w.text("ali");
  w.text("generateLength"); w.uint(20);
  w.text("zzz"); w.array(3); w.uint(1); w.uint(2); w.map(1); w.text("x"); w.uint(1);
  w.text("i"); w.uint(7);
  w.text("c"); w.text("ADD_ENTRY");
  TEST_ASSERT_TRUE(w.ok());
  Request r;
  TEST_ASSERT_TRUE(parse_request(buf, w.size(), &r));
  TEST_ASSERT_TRUE(r.has_id);
  TEST_ASSERT_EQUAL_UINT32(7, r.id);
  TEST_ASSERT_TRUE(r.cmd.eq("ADD_ENTRY"));
  TEST_ASSERT_TRUE(r.origin.eq("https://a.b"));
  TEST_ASSERT_TRUE(r.site.eq("a.b"));
  TEST_ASSERT_TRUE(r.username.eq("ali"));
  TEST_ASSERT_FALSE(r.title.set());
  TEST_ASSERT_TRUE(r.has_generate_length);
  TEST_ASSERT_EQUAL_UINT32(20, r.generate_length);
}

void test_parse_request_rejects_bad_input() {
  Request r;
  uint8_t truncated[] = {0xa3, 0x61, 0x63, 0x6a, 0x47};
  TEST_ASSERT_FALSE(parse_request(truncated, sizeof truncated, &r));
  uint8_t not_map[] = {0x81, 0x01};
  TEST_ASSERT_FALSE(parse_request(not_map, sizeof not_map, &r));
  uint8_t indefinite[] = {0xbf, 0xff};  // indefinite-length map
  TEST_ASSERT_FALSE(parse_request(indefinite, sizeof indefinite, &r));
  uint8_t missing_cmd[] = {0xa1, 0x61, 0x69, 0x01};  // {"i":1}
  TEST_ASSERT_FALSE(parse_request(missing_cmd, sizeof missing_cmd, &r));
  TEST_ASSERT_FALSE(parse_request(nullptr, 0, &r));
}

void test_parse_hello() {
  Bytes h = hex("a2617601646e616d65664368726f6d65");  // {v:1, name:"Chrome"}
  uint64_t v = 0;
  Str name;
  TEST_ASSERT_TRUE(parse_hello(h.data(), h.size(), &v, &name));
  TEST_ASSERT_EQUAL_UINT64(1, v);
  TEST_ASSERT_TRUE(name.eq("Chrome"));
  Bytes bad = hex("a1617601");  // name yo'q
  TEST_ASSERT_FALSE(parse_hello(bad.data(), bad.size(), &v, &name));
}

void test_origin_host() {
  char h[64];
  TEST_ASSERT_TRUE(origin_host("https://accounts.google.com", h, sizeof h));
  TEST_ASSERT_EQUAL_STRING("accounts.google.com", h);
  TEST_ASSERT_TRUE(origin_host("http://localhost:3000", h, sizeof h));
  TEST_ASSERT_EQUAL_STRING("localhost", h);
  TEST_ASSERT_TRUE(origin_host("HTTPS://Example.COM/path?q", h, sizeof h));
  TEST_ASSERT_EQUAL_STRING("example.com", h);
  TEST_ASSERT_FALSE(origin_host("ftp://example.com", h, sizeof h));
  TEST_ASSERT_FALSE(origin_host("nonsense", h, sizeof h));
  TEST_ASSERT_FALSE(origin_host("https://evil.com@good.com", h, sizeof h));  // userinfo yo'q
  TEST_ASSERT_FALSE(origin_host("https://", h, sizeof h));
  char tiny[4];
  TEST_ASSERT_FALSE(origin_host("https://accounts.google.com", tiny, sizeof tiny));
}

void test_site_rules() {
  TEST_ASSERT_TRUE(site_valid("google.com", "accounts.google.com"));
  TEST_ASSERT_TRUE(site_valid("google.com", "google.com"));
  TEST_ASSERT_FALSE(site_valid("com", "google.com"));
  TEST_ASSERT_FALSE(site_valid("evil.com", "google.com"));
  TEST_ASSERT_FALSE(site_valid("oogle.com", "google.com"));
  TEST_ASSERT_FALSE(site_valid(".com", "google.com"));
  TEST_ASSERT_TRUE(host_matches("google.com", "google.com"));
  TEST_ASSERT_TRUE(host_matches("mail.google.com", "google.com"));
  TEST_ASSERT_FALSE(host_matches("notgoogle.com", "google.com"));
  TEST_ASSERT_FALSE(host_matches("google.com.evil.io", "google.com"));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_writer_matches_typescript_bytes);
  RUN_TEST(test_writer_integer_widths_and_overflow);
  RUN_TEST(test_parse_request_any_key_order_and_params);
  RUN_TEST(test_parse_request_rejects_bad_input);
  RUN_TEST(test_parse_hello);
  RUN_TEST(test_origin_host);
  RUN_TEST(test_site_rules);
  return UNITY_END();
}
