#pragma once

#include <string>

namespace screw::desktop {

/// Standard (immediate-execution) calculator logic, like the classic desktop calculator:
/// "2 + 3 * 4 =" gives 20 because each operator completes the pending operation first.
/// Pure logic, no UI: the Calculator app and the tests both drive it through these calls.
class CalculatorEngine {
 public:
  enum class Op { None, Add, Sub, Mul, Div };

  void digit(int d);          ///< 0..9
  void decimalPoint();
  void op(Op o);
  void equals();              ///< Pressing it again repeats the last operation.
  void clear();               ///< C: everything.
  void clearEntry();          ///< CE: only the number being typed.
  void backspace();
  void negate();
  void percent();             ///< With a pending operation: that percentage of the first operand.
  void squareRoot();
  void reciprocal();

  const std::string& display() const noexcept { return display_; }
  /// The running expression, e.g. "2 +". Empty when idle.
  std::string expression() const;
  bool hasError() const noexcept { return error_; }

  static std::string format(long double value);  ///< Up to 15 significant digits, no trailing zeros.

 private:
  long double current() const;
  void setValue(long double v);
  void fail(const char* message);
  bool compute(long double a, Op o, long double b, long double* out);

  std::string display_ = "0";
  long double acc_ = 0;
  Op pending_ = Op::None;
  bool entering_ = false;  ///< The display holds digits the user is typing (not a result).
  bool error_ = false;
  Op repeatOp_ = Op::None;
  long double repeatOperand_ = 0;
};

}  // namespace screw::desktop
