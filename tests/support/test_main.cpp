#include <exception>

#include "test_framework.h"

namespace screw::test {

std::vector<TestCase>& registry() {
  static std::vector<TestCase> tests;
  return tests;
}

int& failureCount() {
  static int count = 0;
  return count;
}

void reportFailure(const char* file, int line, const std::string& message) {
  ++failureCount();
  std::cerr << "  " << file << ":" << line << ": " << message << "\n";
}

}  // namespace screw::test

int main() {
  using namespace screw::test;
  int failedTests = 0;
  for (const TestCase& test : registry()) {
    const int before = failureCount();
    try {
      test.fn();
    } catch (const std::exception& e) {
      reportFailure(__FILE__, __LINE__, std::string("unexpected exception: ") + e.what());
    } catch (...) {
      reportFailure(__FILE__, __LINE__, "unexpected non-standard exception");
    }
    const bool passed = failureCount() == before;
    if (!passed) ++failedTests;
    std::cout << (passed ? "[ PASS ] " : "[ FAIL ] ") << test.name << "\n";
  }
  std::cout << registry().size() - static_cast<std::size_t>(failedTests) << "/" << registry().size()
            << " tests passed\n";
  return failedTests == 0 ? 0 : 1;
}
