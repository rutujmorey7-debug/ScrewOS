#include "screw/desktop/calculator.h"
#include "test_framework.h"

using screw::desktop::CalculatorEngine;
using Op = CalculatorEngine::Op;

namespace {
void type(CalculatorEngine& c, const char* digits) {
  for (const char* p = digits; *p; ++p) {
    if (*p == '.') c.decimalPoint();
    else c.digit(*p - '0');
  }
}
}  // namespace

SCREW_TEST(calc_basicArithmetic) {
  CalculatorEngine c;
  type(c, "12"); c.op(Op::Add); type(c, "3"); c.equals();
  CHECK_EQ(c.display(), std::string("15"));
  c.clear();
  type(c, "9"); c.op(Op::Sub); type(c, "12"); c.equals();
  CHECK_EQ(c.display(), std::string("-3"));
  c.clear();
  type(c, "6"); c.op(Op::Mul); type(c, "7"); c.equals();
  CHECK_EQ(c.display(), std::string("42"));
  c.clear();
  type(c, "1"); c.op(Op::Div); type(c, "8"); c.equals();
  CHECK_EQ(c.display(), std::string("0.125"));
}

SCREW_TEST(calc_immediateExecutionAndRepeat) {
  CalculatorEngine c;
  type(c, "2"); c.op(Op::Add); type(c, "3"); c.op(Op::Mul);
  CHECK_EQ(c.display(), std::string("5"));  // the pending + was completed first
  CHECK_EQ(c.expression(), std::string("5 *"));
  type(c, "4"); c.equals();
  CHECK_EQ(c.display(), std::string("20"));
  c.clear();
  type(c, "2"); c.op(Op::Add); type(c, "3"); c.equals(); c.equals(); c.equals();
  CHECK_EQ(c.display(), std::string("11"));  // 2+3=5, then +3 twice
}

SCREW_TEST(calc_decimalsAndFloatingPointNoise) {
  CalculatorEngine c;
  type(c, "0.1"); c.op(Op::Add); type(c, "0.2"); c.equals();
  CHECK_EQ(c.display(), std::string("0.3"));
  c.clear();
  c.decimalPoint(); type(c, "5");
  CHECK_EQ(c.display(), std::string("0.5"));
  c.decimalPoint();  // a second point is ignored
  CHECK_EQ(c.display(), std::string("0.5"));
}

SCREW_TEST(calc_errorsAreReportedAndRecover) {
  CalculatorEngine c;
  type(c, "7"); c.op(Op::Div); type(c, "0"); c.equals();
  CHECK(c.hasError());
  CHECK_EQ(c.display(), std::string("Cannot divide by zero"));
  c.op(Op::Add); c.equals();  // ignored while in error
  CHECK(c.hasError());
  type(c, "5");  // typing starts over
  CHECK(!c.hasError());
  CHECK_EQ(c.display(), std::string("5"));
  c.clear();
  type(c, "9"); c.negate(); c.squareRoot();
  CHECK_EQ(c.display(), std::string("Invalid input"));
  c.clear();
  c.reciprocal();
  CHECK_EQ(c.display(), std::string("Cannot divide by zero"));
  c.clear();
  type(c, "0"); c.op(Op::Div); type(c, "0"); c.equals();
  CHECK_EQ(c.display(), std::string("Result is undefined"));
}

SCREW_TEST(calc_unaryFunctions) {
  CalculatorEngine c;
  type(c, "16"); c.squareRoot();
  CHECK_EQ(c.display(), std::string("4"));
  c.reciprocal();
  CHECK_EQ(c.display(), std::string("0.25"));
  c.negate();
  CHECK_EQ(c.display(), std::string("-0.25"));
  c.negate();
  CHECK_EQ(c.display(), std::string("0.25"));
  c.clear();
  type(c, "200"); c.op(Op::Add); type(c, "10"); c.percent(); c.equals();
  CHECK_EQ(c.display(), std::string("220"));  // 10% of 200 is 20
}

SCREW_TEST(calc_editingKeys) {
  CalculatorEngine c;
  type(c, "123");
  c.backspace();
  CHECK_EQ(c.display(), std::string("12"));
  c.backspace(); c.backspace();
  CHECK_EQ(c.display(), std::string("0"));
  type(c, "5"); c.op(Op::Add); type(c, "9"); c.clearEntry();
  CHECK_EQ(c.display(), std::string("0"));
  type(c, "1"); c.equals();
  CHECK_EQ(c.display(), std::string("6"));  // CE kept the 5 +
  c.clear();
  type(c, "00012");
  CHECK_EQ(c.display(), std::string("12"));  // no leading zeros
  type(c, "34567890123456789");
  CHECK_EQ(c.display().size(), static_cast<std::size_t>(16));  // input length is capped
  c.clear();
  CHECK_EQ(CalculatorEngine::format(-0.0L), std::string("0"));
  CHECK_EQ(CalculatorEngine::format(1e20L), std::string("1e+20"));
}

SCREW_TEST(calc_overflowIsAnError) {
  CalculatorEngine c;
  type(c, "9999999999999999");
  for (int i = 0; i < 30; ++i) {
    c.op(Op::Mul);
    type(c, "9999999999999999");
    c.equals();
    if (c.hasError()) break;
    c.op(Op::Mul);
    c.op(Op::Mul);
  }
  CHECK(c.hasError() || c.display().size() < 30);  // never prints inf/nan
  CHECK(c.display().find("inf") == std::string::npos && c.display().find("nan") == std::string::npos);
}
