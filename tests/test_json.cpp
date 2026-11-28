#include "screw/core/json.h"
#include "test_framework.h"

using namespace screw::core;

SCREW_TEST(json_parsesNestedDocument) {
  const auto r = parseJson(R"({"id":"a.b","permissions":["storage","network"],"storage":{"persistent":true,"quota":500},"x":null,"f":-1.5e2})");
  CHECK(r.ok());
  const auto& v = *r.value;
  CHECK_EQ(v.find("id")->text, std::string("a.b"));
  CHECK_EQ(v.find("permissions")->items.size(), static_cast<std::size_t>(2));
  CHECK(v.find("storage")->find("persistent")->boolean);
  const std::int64_t quota = v.find("storage")->find("quota")->asInt().value();  // copy: CHECK_EQ binds references
  CHECK_EQ(quota, static_cast<std::int64_t>(500));
  CHECK(v.find("x")->type == JsonValue::Type::Null);
  CHECK(!v.find("f")->asInt().has_value());  // not an integer literal
  CHECK(v.find("nope") == nullptr);
}

SCREW_TEST(json_stringEscapesAndUtf8) {
  const auto r = parseJson(R"({"s":"a\n\t\"\\\/é😀"})");
  CHECK(r.ok());
  CHECK_EQ(r.value->find("s")->text, std::string("a\n\t\"\\/\xc3\xa9\xf0\x9f\x98\x80"));
  CHECK(!parseJson(R"("\ud83d")").ok());          // lone high surrogate
  CHECK(!parseJson(R"("\ude00")").ok());          // lone low surrogate
  CHECK(!parseJson(R"("\u0000")").ok());          // NUL
  CHECK(!parseJson(R"("\x41")").ok());            // invalid escape
  CHECK(!parseJson("\"raw\nnewline\"").ok());     // raw control character
  CHECK(!parseJson("\"bad\xff\"").ok());          // invalid UTF-8
  CHECK(!parseJson("\"overlong\xc0\xaf\"").ok());
  CHECK(!parseJson("\"surrogate\xed\xa0\x80\"").ok());
}

SCREW_TEST(json_rejectsMalformedInput) {
  for (const char* bad : {"", " ", "{", "[", "{\"a\":}", "{\"a\" 1}", "{'a':1}", "[1,]", "{\"a\":1,}", "[1 2]", "01", "1.", ".5",
                          "-", "+1", "1e", "NaN", "Infinity", "tru", "nul", "{\"a\":1}x", "{\"a\":1,\"a\":2}", "// c\n1", "[1]/*c*/"}) {
    CHECK(!parseJson(bad).ok());
  }
  CHECK(parseJson(" \t\r\n[ 1 , 2 ] \n").ok());
  CHECK(parseJson("0").ok());
  CHECK(parseJson("-0.5e+10").ok());
}

SCREW_TEST(json_depthLimitStopsStackExhaustion) {
  std::string deep(10000, '[');
  deep += std::string(10000, ']');
  const auto r = parseJson(deep);
  CHECK(!r.ok());
  CHECK(r.error.find("too deep") != std::string::npos);
  std::string ok(32, '[');
  ok += std::string(32, ']');
  CHECK(parseJson(ok).ok());
  CHECK(!parseJson(std::string(33, '[') + std::string(33, ']')).ok());
  CHECK(parseJson(std::string(5, '[') + std::string(5, ']'), 5).ok());
  CHECK(!parseJson(std::string(6, '[') + std::string(6, ']'), 5).ok());
}

SCREW_TEST(json_writerRoundTrips) {
  JsonValue o = JsonValue::makeObject();
  o.set("name", JsonValue::makeString("q\"uote\n\xc3\xa9"));
  o.set("n", JsonValue::makeInt(-42));
  o.set("ok", JsonValue::makeBool(true));
  o.set("none", JsonValue::makeNull());
  JsonValue& arr = o.set("list", JsonValue::makeArray());
  arr.push(JsonValue::makeInt(1));
  arr.push(JsonValue::makeString("two"));
  o.set("name", JsonValue::makeString("replaced"));  // set() replaces, keeps position
  for (const bool pretty : {false, true}) {
    const auto back = parseJson(toJson(o, pretty));
    CHECK(back.ok());
    CHECK_EQ(toJson(*back.value), toJson(o));
  }
  CHECK_EQ(o.members[0].first, std::string("name"));
  CHECK_EQ(o.members.size(), static_cast<std::size_t>(5));
  CHECK(toJson(o).find('\n') == std::string::npos);  // compact output is one line
}
