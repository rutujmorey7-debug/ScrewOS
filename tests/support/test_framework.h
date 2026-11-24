#pragma once

// Minimal dependency-free unit test framework for SCREW Core tests.
//
//   SCREW_TEST(name) { CHECK(cond); CHECK_EQ(a, b); }
//
// Tests register themselves at static-initialization time; test_main.cpp runs
// them all and returns non-zero if any check failed or any test threw.

#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace screw::test {

struct TestCase {
  const char* name;
  void (*fn)();
};

std::vector<TestCase>& registry();
int& failureCount();
void reportFailure(const char* file, int line, const std::string& message);

struct Registrar {
  Registrar(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};

}  // namespace screw::test

#define SCREW_TEST(name)                                         \
  static void name();                                            \
  static ::screw::test::Registrar screw_registrar_##name(#name, &name); \
  static void name()

#define CHECK(cond)                                                                   \
  do {                                                                                \
    if (!(cond)) ::screw::test::reportFailure(__FILE__, __LINE__, "CHECK failed: " #cond); \
  } while (0)

#define CHECK_EQ(actual, expected)                                                    \
  do {                                                                                \
    auto&& screw_a_ = (actual);                                                       \
    auto&& screw_e_ = (expected);                                                     \
    if (!(screw_a_ == screw_e_)) {                                                    \
      std::ostringstream screw_msg_;                                                  \
      screw_msg_ << "CHECK_EQ failed: " #actual " == " #expected "\n    actual:   "    \
                 << screw_a_ << "\n    expected: " << screw_e_;                       \
      ::screw::test::reportFailure(__FILE__, __LINE__, screw_msg_.str());             \
    }                                                                                 \
  } while (0)
