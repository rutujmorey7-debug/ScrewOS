#include "screw/desktop/calculator.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace screw::desktop {

std::string CalculatorEngine::format(long double v) {
  if (v == 0) return "0";  // also turns -0 into 0
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.15Lg", v);
  return buf;
}

long double CalculatorEngine::current() const { return std::strtold(display_.c_str(), nullptr); }

void CalculatorEngine::setValue(long double v) {
  display_ = format(v);
  entering_ = false;
}

void CalculatorEngine::fail(const char* message) {
  display_ = message;
  error_ = true;
  entering_ = false;
  pending_ = Op::None;
  repeatOp_ = Op::None;
  acc_ = 0;
}

bool CalculatorEngine::compute(long double a, Op o, long double b, long double* out) {
  switch (o) {
    case Op::Add: *out = a + b; break;
    case Op::Sub: *out = a - b; break;
    case Op::Mul: *out = a * b; break;
    case Op::Div:
      if (b == 0) {
        fail(a == 0 ? "Result is undefined" : "Cannot divide by zero");
        return false;
      }
      *out = a / b;
      break;
    case Op::None: *out = b; break;
  }
  if (!std::isfinite(static_cast<double>(*out)) || std::fabs(*out) > 1e300L) {
    fail("Overflow");
    return false;
  }
  return true;
}

void CalculatorEngine::digit(int d) {
  if (d < 0 || d > 9) return;
  if (error_) clear();
  if (!entering_) {
    display_ = std::to_string(d);
    entering_ = true;
    return;
  }
  size_t digits = 0;
  for (char c : display_) digits += (c >= '0' && c <= '9') ? 1 : 0;
  if (digits >= 16) return;
  if (display_ == "0") display_ = std::to_string(d);
  else if (display_ == "-0") display_ = "-" + std::to_string(d);
  else display_ += std::to_string(d);
}

void CalculatorEngine::decimalPoint() {
  if (error_) clear();
  if (!entering_) {
    display_ = "0.";
    entering_ = true;
  } else if (display_.find('.') == std::string::npos) {
    display_ += '.';
  }
}

void CalculatorEngine::op(Op o) {
  if (error_) return;
  if (pending_ != Op::None && entering_) {
    long double r = 0;
    if (!compute(acc_, pending_, current(), &r)) return;
    acc_ = r;
    setValue(r);
  } else if (pending_ == Op::None) {
    acc_ = current();
  }
  pending_ = o;
  entering_ = false;
  repeatOp_ = Op::None;
}

void CalculatorEngine::equals() {
  if (error_) return;
  long double r = 0;
  if (pending_ != Op::None) {
    const long double operand = entering_ ? current() : (display_.empty() ? 0 : current());
    if (!compute(acc_, pending_, operand, &r)) return;
    repeatOp_ = pending_;
    repeatOperand_ = operand;
    pending_ = Op::None;
    setValue(r);
  } else if (repeatOp_ != Op::None) {
    if (!compute(current(), repeatOp_, repeatOperand_, &r)) return;
    setValue(r);
  }
  entering_ = false;
}

void CalculatorEngine::clear() {
  display_ = "0";
  acc_ = 0;
  pending_ = Op::None;
  entering_ = false;
  error_ = false;
  repeatOp_ = Op::None;
  repeatOperand_ = 0;
}

void CalculatorEngine::clearEntry() {
  if (error_) {
    clear();
    return;
  }
  display_ = "0";
  entering_ = pending_ != Op::None ? true : false;
}

void CalculatorEngine::backspace() {
  if (error_) {
    clear();
    return;
  }
  if (!entering_) return;  // a result cannot be edited
  display_.pop_back();
  if (display_.empty() || display_ == "-") display_ = "0";
}

void CalculatorEngine::negate() {
  if (error_ || display_ == "0") return;
  if (display_[0] == '-') display_.erase(0, 1);
  else display_.insert(0, "-");
}

void CalculatorEngine::percent() {
  if (error_) return;
  long double v = pending_ != Op::None ? acc_ * current() / 100.0L : 0;
  setValue(v);
  entering_ = true;  // the percentage is the new second operand
}

void CalculatorEngine::squareRoot() {
  if (error_) return;
  const long double v = current();
  if (v < 0) return fail("Invalid input");
  setValue(std::sqrt(v));
  entering_ = true;
}

void CalculatorEngine::reciprocal() {
  if (error_) return;
  const long double v = current();
  if (v == 0) return fail("Cannot divide by zero");
  setValue(1.0L / v);
  entering_ = true;
}

std::string CalculatorEngine::expression() const {
  if (pending_ == Op::None) return {};
  const char sym = pending_ == Op::Add ? '+' : pending_ == Op::Sub ? '-' : pending_ == Op::Mul ? '*' : '/';
  return format(acc_) + " " + sym;
}

}  // namespace screw::desktop
