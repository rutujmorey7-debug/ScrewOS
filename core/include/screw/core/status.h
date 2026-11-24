#pragma once

#include <string>
#include <utility>

namespace screw::core {

/// Result of an operation that can fail without producing a value.
///
/// SCREW Core does not use exceptions for expected failures (missing files,
/// malformed configuration, ...). Callers must inspect the returned Status.
class [[nodiscard]] Status {
 public:
  /// A successful result.
  static Status success() { return Status(true, std::string()); }

  /// A failed result carrying a human-readable explanation.
  static Status failure(std::string message) { return Status(false, std::move(message)); }

  bool isOk() const noexcept { return ok_; }
  explicit operator bool() const noexcept { return ok_; }

  /// Empty on success; describes the problem on failure.
  const std::string& message() const noexcept { return message_; }

 private:
  Status(bool ok, std::string message) : ok_(ok), message_(std::move(message)) {}

  bool ok_;
  std::string message_;
};

}  // namespace screw::core
