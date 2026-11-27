#include <unity.h>
#include <string.h>
#include <functional>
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

// ---- Adversarial origin/site tables (TS mirror: kalit-extension site-rules.test.ts; keep in sync) ----
struct OriginCase { const char* origin; const char* host; };  // host == nullptr: must be rejected

static const OriginCase kOriginCases[] = {
    // accepted, normalised
    {"https://example.com", "example.com"},
    {"HTTPS://EXAMPLE.COM", "example.com"},
    {"http://example.com", "example.com"},  // http vs https: scheme is not part of the match (documented)
    {"https://example.com:443", "example.com"},
    {"https://example.com:8080/path?q=1#f", "example.com"},
    {"https://example.com/", "example.com"},
    {"https://example.com?x=1", "example.com"},
    {"https://example.com#frag", "example.com"},
    {"https://a.b.example.com", "a.b.example.com"},
    {"http://localhost:3000", "localhost"},
    {"https://1.2.3.4", "1.2.3.4"},
    {"https://xn--pple-43d.com", "xn--pple-43d.com"},  // punycode stays punycode
    // userinfo / authority tricks
    {"https://example.com@evil.com", nullptr},
    {"https://evil.com@example.com", nullptr},
    {"https://example.com:443@evil.com", nullptr},   // was accepted as example.com before the port fix
    {"https://example.com:x@evil.com", nullptr},     // was accepted as example.com before the port fix
    {"https://example.com:@evil.com", nullptr},
    {"https://user:pw@example.com", nullptr},
    {"https://example.com:80:80", nullptr},
    {"https://example.com:", nullptr},                // empty port
    {"https://example.com:abc", nullptr},
    {"https://example.com:123456", nullptr},          // > 5 digits
    {"https://example.com:80evil.com", nullptr},
    {"https://example.com\\@evil.com", nullptr},      // backslash
    {"https://example.com\\evil.com", nullptr},
    {"https://example.com%2f@evil.com", nullptr},     // percent-encoding
    {"https://example.com%00.evil.com", nullptr},
    {"https://exa mple.com", nullptr},
    {"https://example.com\t.evil.com", nullptr},
    {"https://example.com\n.evil.com", nullptr},
    {"https://[::1]", nullptr},                       // IPv6 literal not supported
    {"https://[::1]:8080", nullptr},
    // dots
    {"https://example.com.", nullptr},                // trailing dot
    {"https://example.com.:443", nullptr},
    {"https://.example.com", nullptr},                // leading dot
    {"https://a..example.com", nullptr},              // empty label
    {"https://.", nullptr},
    {"https://..", nullptr},
    // non-ASCII (IDN homographs must arrive as punycode; raw UTF-8 is refused)
    {"https://\xd0\xb0" "pple.com", nullptr},            // Cyrillic a
    {"https://ex\xc3\xa4" "mple.com", nullptr},
    {"https://example\xe3\x80\x82" "com", nullptr},     // ideographic full stop
    {"https://example\xef\xbc\x8e" "com", nullptr},      // fullwidth full stop
    // schemes
    {"ftp://example.com", nullptr},
    {"file://example.com", nullptr},
    {"javascript://example.com", nullptr},
    {"data:text/html,example.com", nullptr},
    {"chrome-extension://example.com", nullptr},
    {"https:/example.com", nullptr},
    {"https:example.com", nullptr},
    {"//example.com", nullptr},
    {"example.com", nullptr},
    {" https://example.com", nullptr},
    {"xhttps://example.com", nullptr},
    {"https//example.com", nullptr},
    {"", nullptr},
    {"https://", nullptr},
    {"https:///example.com", nullptr},
    {"https://?example.com", nullptr},
    {"https://#example.com", nullptr},
    {"https://:443", nullptr},
};

void test_origin_host_hostile_table() {
  char h[256];
  for (const OriginCase& c : kOriginCases) {
    memset(h, 'X', sizeof h);
    const bool ok = origin_host(c.origin, h, sizeof h);
    char msg[300];
    snprintf(msg, sizeof msg, "origin_host(\"%s\")", c.origin);
    if (c.host) {
      TEST_ASSERT_TRUE_MESSAGE(ok, msg);
      TEST_ASSERT_EQUAL_STRING_MESSAGE(c.host, h, msg);
    } else {
      TEST_ASSERT_FALSE_MESSAGE(ok, msg);
    }
  }
}

void test_origin_host_length_limits() {
  char h[256];
  std::string long_host = "https://" + std::string(255, 'a');  // 255 chars: exactly fits
  TEST_ASSERT_TRUE(origin_host(long_host.c_str(), h, sizeof h));
  TEST_ASSERT_EQUAL(255, strlen(h));
  long_host = "https://" + std::string(256, 'a');  // does not fit: refused, never truncated
  TEST_ASSERT_FALSE(origin_host(long_host.c_str(), h, sizeof h));
  // a truncated host must never be matched: 300-char host whose 255-char prefix is a valid site
  TEST_ASSERT_FALSE(origin_host(("https://" + std::string(300, 'a') + ".com").c_str(), h, sizeof h));
}

struct MatchCase { const char* host; const char* site; bool match; };

static const MatchCase kMatchCases[] = {
    {"example.com", "example.com", true},
    {"www.example.com", "example.com", true},
    {"a.b.c.example.com", "example.com", true},
    {"a.b.example.com", "b.example.com", true},
    {"example.com", "www.example.com", false},        // parent never matches child site
    {"notexample.com", "example.com", false},
    {"example.com.evil.com", "example.com", false},
    {"evil-example.com", "example.com", false},
    {"example.com-evil.com", "example.com", false},
    {"example.co", "example.com", false},
    {"xample.com", "example.com", false},
    {"example.com", "", false},
    {"", "example.com", false},
    {"", "", false},
    {"example.com.", "example.com", false},           // trailing dot never matches
    {"example.com", "example.com.", false},
    {"example.com", "Example.com", false},            // site is case-sensitive (host is lowercased)
    {"localhost", "localhost", true},
    {"app.localhost", "localhost", true},
    {"1.2.3.4", "1.2.3.4", true},
    {"1.2.3.4", "2.3.4", false},                      // IP: no suffix matching
    {"1.2.3.4", "3.4", false},
    {"9.9.3.4", "3.4", false},
    {"evil.3.4", "3.4", false},
    {"1.2.3.4", "1.2.3", false},
    {"11.2.3.4", "1.2.3.4", false},
    {"xn--pple-43d.com", "apple.com", false},
    {"apple.com", "xn--pple-43d.com", false},
};

void test_host_matches_hostile_table() {
  for (const MatchCase& c : kMatchCases) {
    char msg[200];
    snprintf(msg, sizeof msg, "host_matches(\"%s\", \"%s\")", c.host, c.site);
    TEST_ASSERT_EQUAL_MESSAGE(c.match, host_matches(c.host, c.site), msg);
  }
}

struct SiteCase { const char* site; const char* host; bool valid; };

static const SiteCase kSiteCases[] = {
    {"example.com", "example.com", true},
    {"example.com", "login.example.com", true},
    {"login.example.com", "login.example.com", true},
    {"com", "example.com", false},                    // single label
    {"localhost", "localhost", false},                // no dotless sites: localhost entries are impossible
    {"", "example.com", false},
    {".", "example.com", false},
    {".com", "example.com", false},
    {"example.", "example.", false},
    {"example.com.", "example.com.", false},
    {"example..com", "example..com", false},
    {"..", "..", false},
    {"evil.com", "example.com", false},
    {"example.com:8080", "example.com", false},
    {"example.com/path", "example.com", false},
    {"https://example.com", "example.com", false},
    {"user@example.com", "example.com", false},
    {"Example.com", "example.com", false},
    {"EXAMPLE.COM", "example.com", false},
    {"1.2.3.4", "1.2.3.4", true},
    {"3.4", "1.2.3.4", false},                        // IP host: only the full address is a valid site
    {"2.3.4", "1.2.3.4", false},
    {"xn--pple-43d.com", "xn--pple-43d.com", true},
    {"apple.com", "xn--pple-43d.com", false},
    {"pple.com", "xn--pple-43d.com", false},
};

void test_site_valid_hostile_table() {
  for (const SiteCase& c : kSiteCases) {
    char msg[200];
    snprintf(msg, sizeof msg, "site_valid(\"%s\", \"%s\")", c.site, c.host);
    TEST_ASSERT_EQUAL_MESSAGE(c.valid, site_valid(c.site, c.host), msg);
  }
}

// ---- v0.11: PAIR_VERIFY {match: bool} ----
static bool parse_match(const std::function<void(CborWriter&)>& value, Request* r) {
  uint8_t buf[64];
  CborWriter w(buf, sizeof buf);
  w.map(3);
  w.text("i"); w.uint(3);
  w.text("c"); w.text("PAIR_VERIFY");
  w.text("p"); w.map(1);
  w.text("match"); value(w);
  TEST_ASSERT_TRUE(w.ok());
  return parse_request(buf, w.size(), r);
}

void test_parse_request_match_bool() {
  Request r;
  TEST_ASSERT_TRUE(parse_match([](CborWriter& w) { w.boolean(true); }, &r));
  TEST_ASSERT_TRUE(r.has_match);
  TEST_ASSERT_TRUE(r.match);
  TEST_ASSERT_TRUE(parse_match([](CborWriter& w) { w.boolean(false); }, &r));
  TEST_ASSERT_TRUE(r.has_match);
  TEST_ASSERT_FALSE(r.match);
  // kalit yo'q: has_match = false
  uint8_t none[] = {0xa3, 0x61, 0x69, 0x01, 0x61, 0x63, 0x61, 0x58, 0x61, 0x70, 0xa0};  // {"i":1,"c":"X","p":{}}
  TEST_ASSERT_TRUE(parse_request(none, sizeof none, &r));
  TEST_ASSERT_FALSE(r.has_match);
  TEST_ASSERT_FALSE(r.match);
}

void test_parse_request_match_rejects_non_bool() {
  Request r;
  TEST_ASSERT_FALSE(parse_match([](CborWriter& w) { w.uint(1); }, &r));
  TEST_ASSERT_FALSE(parse_match([](CborWriter& w) { w.uint(0); }, &r));
  TEST_ASSERT_FALSE(parse_match([](CborWriter& w) { w.text("true"); }, &r));
  TEST_ASSERT_FALSE(parse_match([](CborWriter& w) { w.null(); }, &r));
  TEST_ASSERT_FALSE(parse_match([](CborWriter& w) { w.map(0); }, &r));
  // 1 baytli "simple value" shakli (0xf8 0x15) — CBOR'da noto'g'ri; rad etiladi
  uint8_t simple1[] = {0xa3, 0x61, 0x69, 0x01, 0x61, 0x63, 0x61, 0x58, 0x61, 0x70,
                       0xa1, 0x65, 'm', 'a', 't', 'c', 'h', 0xf8, 0x15};
  TEST_ASSERT_FALSE(parse_request(simple1, sizeof simple1, &r));
}

// ---- v0.12: fillConfirm (bool) va purpose (text) ----
static bool parse_one_param(const char* key, const std::function<void(CborWriter&)>& value, uint8_t (&buf)[64], Request* r) {
  CborWriter w(buf, sizeof buf);
  w.map(3);
  w.text("i"); w.uint(4);
  w.text("c"); w.text("X");
  w.text("p"); w.map(1);
  w.text(key); value(w);
  TEST_ASSERT_TRUE(w.ok());
  return parse_request(buf, w.size(), r);
}

void test_parse_request_fill_confirm_and_purpose() {
  uint8_t buf[64];
  Request r;
  TEST_ASSERT_TRUE(parse_one_param("fillConfirm", [](CborWriter& w) { w.boolean(false); }, buf, &r));
  TEST_ASSERT_TRUE(r.has_fill_confirm);
  TEST_ASSERT_FALSE(r.fill_confirm);
  TEST_ASSERT_FALSE(r.purpose.set());
  TEST_ASSERT_TRUE(parse_one_param("fillConfirm", [](CborWriter& w) { w.boolean(true); }, buf, &r));
  TEST_ASSERT_TRUE(r.has_fill_confirm);
  TEST_ASSERT_TRUE(r.fill_confirm);
  // kalit yo'q: has_fill_confirm = false, qiymat xavfsiz tomonda (tasdiq so'raladi)
  TEST_ASSERT_TRUE(parse_one_param("purpose", [](CborWriter& w) { w.text("fill"); }, buf, &r));
  TEST_ASSERT_TRUE(r.purpose.eq("fill"));
  TEST_ASSERT_FALSE(r.has_fill_confirm);
  TEST_ASSERT_TRUE(r.fill_confirm);
}

void test_parse_request_fill_confirm_and_purpose_reject_wrong_types() {
  uint8_t buf[64];
  Request r;
  TEST_ASSERT_FALSE(parse_one_param("fillConfirm", [](CborWriter& w) { w.uint(0); }, buf, &r));
  TEST_ASSERT_FALSE(parse_one_param("fillConfirm", [](CborWriter& w) { w.uint(1); }, buf, &r));
  TEST_ASSERT_FALSE(parse_one_param("fillConfirm", [](CborWriter& w) { w.text("false"); }, buf, &r));
  TEST_ASSERT_FALSE(parse_one_param("fillConfirm", [](CborWriter& w) { w.null(); }, buf, &r));
  TEST_ASSERT_FALSE(parse_one_param("purpose", [](CborWriter& w) { w.uint(1); }, buf, &r));
  TEST_ASSERT_FALSE(parse_one_param("purpose", [](CborWriter& w) { w.boolean(true); }, buf, &r));
}

/// Zaxira yozuvi: majburiy 5 kalit + `extra` ta qo'shimcha juftlik (`tail` yozadi).
static bool parse_record(size_t extra, const std::function<void(CborWriter&)>& tail, uint8_t (&buf)[128], BackupRecord* out) {
  CborWriter w(buf, sizeof buf);
  w.map(5 + extra);
  w.text("s"); w.text("a.uz");
  w.text("u"); w.text("ali");
  w.text("p"); w.text("pw");
  w.text("t"); w.text("");
  w.text("k"); w.uint(0);
  tail(w);
  return w.ok() && parse_backup_record(buf, w.size(), out);
}

void test_backup_record_accepts_5_to_8_keys() {
  uint8_t buf[128];
  const uint8_t seed[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
  BackupRecord r;
  TEST_ASSERT_TRUE(parse_record(0, [](CborWriter&) {}, buf, &r));
  TEST_ASSERT_FALSE(r.has_c);  // eski zaxira: tasdiq so'raladi
  TEST_ASSERT_TRUE(parse_record(1, [](CborWriter& w) { w.text("c"); w.uint(0); }, buf, &r));
  TEST_ASSERT_TRUE(r.has_c);
  TEST_ASSERT_EQUAL_UINT64(0, r.c);
  TEST_ASSERT_TRUE(parse_record(2, [](CborWriter& w) { w.text("n"); w.text("q"); w.text("c"); w.uint(0); }, buf, &r));
  TEST_ASSERT_TRUE(r.has_c && r.n.eq("q"));
  TEST_ASSERT_TRUE(parse_record(3, [&](CborWriter& w) {
    w.text("c"); w.uint(0); w.text("n"); w.text("q"); w.text("o"); w.bytes(seed, sizeof seed);
  }, buf, &r));
  TEST_ASSERT_TRUE(r.has_c && r.n.eq("q") && r.o.n == sizeof seed);
  // oldingi yozuvdan qolgan has_c tozalanadi
  TEST_ASSERT_TRUE(parse_record(1, [](CborWriter& w) { w.text("n"); w.text("q"); }, buf, &r));
  TEST_ASSERT_FALSE(r.has_c);
}

void test_backup_record_rejects_bad_confirm_flag() {
  uint8_t buf[128];
  BackupRecord r;
  TEST_ASSERT_FALSE(parse_record(1, [](CborWriter& w) { w.text("c"); w.uint(1); }, buf, &r));
  TEST_ASSERT_FALSE(parse_record(1, [](CborWriter& w) { w.text("c"); w.uint(0x100000000ULL); }, buf, &r));
  TEST_ASSERT_FALSE(parse_record(1, [](CborWriter& w) { w.text("c"); w.boolean(false); }, buf, &r));
  TEST_ASSERT_FALSE(parse_record(1, [](CborWriter& w) { w.text("c"); w.text("0"); }, buf, &r));
  TEST_ASSERT_FALSE(parse_record(2, [](CborWriter& w) { w.text("c"); w.uint(0); w.text("c"); w.uint(0); }, buf, &r));
  TEST_ASSERT_FALSE(parse_record(2, [](CborWriter& w) { w.text("c"); w.uint(0); w.text("x"); w.uint(0); }, buf, &r));
  // 9 kalit (8 tadan ko'p)
  const uint8_t seed[10] = {0};
  TEST_ASSERT_FALSE(parse_record(4, [&](CborWriter& w) {
    w.text("c"); w.uint(0); w.text("n"); w.text("q"); w.text("o"); w.bytes(seed, sizeof seed); w.text("c"); w.uint(0);
  }, buf, &r));
  // "c" majburiy kalit o'rnini bosmaydi: "k" siz 5 kalit
  CborWriter w(buf, sizeof buf);
  w.map(5);
  w.text("s"); w.text("a.uz"); w.text("u"); w.text("ali"); w.text("p"); w.text("pw"); w.text("t"); w.text("");
  w.text("c"); w.uint(0);
  TEST_ASSERT_FALSE(parse_backup_record(buf, w.size(), &r));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_backup_record_accepts_5_to_8_keys);
  RUN_TEST(test_backup_record_rejects_bad_confirm_flag);
  RUN_TEST(test_parse_request_fill_confirm_and_purpose);
  RUN_TEST(test_parse_request_fill_confirm_and_purpose_reject_wrong_types);
  RUN_TEST(test_parse_request_match_bool);
  RUN_TEST(test_parse_request_match_rejects_non_bool);
  RUN_TEST(test_writer_matches_typescript_bytes);
  RUN_TEST(test_writer_integer_widths_and_overflow);
  RUN_TEST(test_parse_request_any_key_order_and_params);
  RUN_TEST(test_parse_request_rejects_bad_input);
  RUN_TEST(test_parse_hello);
  RUN_TEST(test_origin_host);
  RUN_TEST(test_site_rules);
  RUN_TEST(test_origin_host_hostile_table);
  RUN_TEST(test_origin_host_length_limits);
  RUN_TEST(test_host_matches_hostile_table);
  RUN_TEST(test_site_valid_hostile_table);
  return UNITY_END();
}
