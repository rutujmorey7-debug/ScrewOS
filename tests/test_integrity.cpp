#include <unistd.h>

#include <filesystem>
#include <fstream>

#include "screw/core/flat_json.h"
#include "screw/core/sha256.h"
#include "test_framework.h"

using namespace screw::core;
namespace fs = std::filesystem;

// ---- SHA-256 (FIPS 180-4 / NIST test vectors) ------------------------------------------------

SCREW_TEST(sha256_matchesPublishedTestVectors) {
  CHECK_EQ(sha256Hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
  CHECK_EQ(sha256Hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  CHECK_EQ(sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
           std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
  CHECK_EQ(sha256Hex(std::string(1000000, 'a')),
           std::string("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
}

SCREW_TEST(sha256_paddingBoundaries_matchKnownDigests) {
  // 55, 56 and 64 byte inputs exercise the one-block / two-block padding edge cases.
  CHECK_EQ(sha256Hex(std::string(55, 'a')),
           std::string("9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318"));
  CHECK_EQ(sha256Hex(std::string(56, 'a')),
           std::string("b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a"));
  CHECK_EQ(sha256Hex(std::string(64, 'a')),
           std::string("ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb"));
}

SCREW_TEST(sha256_incrementalEqualsOneShotForAnyChunking) {
  std::string data;
  for (int i = 0; i < 1000; ++i) data.push_back(static_cast<char>(i * 31 + 7));  // includes NUL and high bytes
  const std::string expected = sha256Hex(data);
  for (const std::size_t chunk : {1U, 3U, 63U, 64U, 65U, 500U}) {
    Sha256 h;
    for (std::size_t i = 0; i < data.size(); i += chunk) h.update(data.substr(i, chunk));
    CHECK_EQ(h.finalHex(), expected);
  }
  Sha256 reused;
  reused.update("something");
  (void)reused.finalHex();
  reused.reset();
  reused.update("abc");
  CHECK_EQ(reused.finalHex(), sha256Hex("abc"));
}

SCREW_TEST(sha256File_hashesContentsAndReportsErrors) {
  const fs::path dir = fs::temp_directory_path() / ("screw-test-sha-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  const std::string path = (dir / "f.bin").string();
  { std::ofstream(path, std::ios::binary) << "abc"; }
  CHECK(sha256File(path) == sha256Hex("abc"));

  const std::string big = (dir / "big.bin").string();
  { std::ofstream(big, std::ios::binary) << std::string(300000, 'x'); }
  CHECK(sha256File(big) == sha256Hex(std::string(300000, 'x')));

  CHECK(!sha256File((dir / "missing").string()).has_value());
  CHECK(!sha256File(dir.string()).has_value());  // reading a directory fails
  fs::remove_all(dir);
}

// ---- Flat JSON ---------------------------------------------------------------------------------

SCREW_TEST(escapeJsonString_neverEmitsRawControlCharacters) {
  const std::string escaped = escapeJsonString("a\"b\\c\nd\re\tf\x01g\x7f");
  CHECK_EQ(escaped, std::string("a\\\"b\\\\c\\nd\\re\\tf\\u0001g\\u007f"));
  for (const char c : escaped) CHECK(static_cast<unsigned char>(c) >= 0x20 && c != 0x7f);
}

SCREW_TEST(escapeJsonString_keepsValidUtf8AndReplacesInvalidBytes) {
  CHECK_EQ(escapeJsonString("caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80"),
           std::string("caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80"));
  CHECK_EQ(escapeJsonString("a\xFF" "b"), std::string("a\xEF\xBF\xBD" "b"));
  CHECK_EQ(escapeJsonString("\xC0\xAF"), std::string("\xEF\xBF\xBD\xEF\xBF\xBD"));       // overlong '/'
  CHECK_EQ(escapeJsonString("\xED\xA0\x80"), std::string("\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD"));  // surrogate
  CHECK_EQ(escapeJsonString("\xE2\x82"), std::string("\xEF\xBF\xBD\xEF\xBF\xBD"));  // truncated sequence
}

SCREW_TEST(flatJson_roundTripsAwkwardStringsAndNumbers) {
  const std::string nasty("line1\nline2\t\"quoted\" back\\slash \x01 end \xE2\x82\xAC");
  const std::string json = toFlatJson({JsonField::string("path", nasty), JsonField::number("uid", 4294967295ULL),
                                       JsonField::string("empty", ""), JsonField::number("zero", 0)});
  CHECK(json.find('\n') == std::string::npos);  // always a single line
  const auto parsed = parseFlatJson(json);
  CHECK(parsed.has_value());
  if (!parsed) return;
  CHECK_EQ(parsed->at("path"), nasty);
  CHECK_EQ(parsed->at("uid"), std::string("4294967295"));
  CHECK_EQ(parsed->at("empty"), std::string(""));
  CHECK_EQ(parsed->at("zero"), std::string("0"));
}

SCREW_TEST(flatJson_acceptsWhitespaceAndUnicodeEscapes) {
  const auto parsed = parseFlatJson(" { \"a\" : \"x\\u00e9\\u20ac\\/\" , \"n\" : 42 } \n");
  CHECK(parsed.has_value());
  if (parsed) {
    CHECK_EQ(parsed->at("a"), std::string("x\xC3\xA9\xE2\x82\xAC/"));
    CHECK_EQ(parsed->at("n"), std::string("42"));
  }
  CHECK(parseFlatJson("{}").has_value());
}

SCREW_TEST(flatJson_rejectsMalformedAndUnsupportedInput) {
  for (const char* bad : {"", "{", "}", "{\"a\"}", "{\"a\":}", "{\"a\":\"x\"", "{\"a\":\"x\"} trailing",
                          "{\"a\":\"x\",}", "{\"a\":{\"b\":1}}", "{\"a\":[1]}", "{\"a\":true}", "{\"a\":null}",
                          "{\"a\":-1}", "{\"a\":1.5}", "{\"a\":01}", "{\"a\":1e3}", "{\"a\":\"\\q\"}",
                          "{\"a\":\"\\ud800\"}", "{\"a\":\"\\u12\"}", "{\"a\":\"x\ny\"}",
                          "{\"a\":\"1\",\"a\":\"2\"}", "{\"a\":123456789012345678901}", "[\"a\"]", "{a:1}"}) {
    CHECK(!parseFlatJson(bad).has_value());
  }
  CHECK(!parseFlatJson("{\"a\":\"\xFF\"}").has_value());  // invalid UTF-8 inside a string
}
