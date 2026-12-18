#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace screw::core {

/// Incremental SHA-256 (FIPS 180-4). Dependency-free; used for backup integrity checks.
/// Not for password hashing.
class Sha256 {
 public:
  Sha256() noexcept { reset(); }

  /// Restarts a new hash computation.
  void reset() noexcept;

  /// Feeds more data. May be called any number of times before finalHex().
  void update(const void* data, std::size_t size) noexcept;
  void update(std::string_view data) noexcept { update(data.data(), data.size()); }

  /// Finishes the computation and returns the 64-character lower-case hex digest.
  /// The object must be reset() before it is reused.
  std::string finalHex() noexcept;

 private:
  void processBlock(const std::uint8_t* block) noexcept;

  std::array<std::uint32_t, 8> state_{};
  std::array<std::uint8_t, 64> buffer_{};
  std::size_t bufferLen_ = 0;
  std::uint64_t totalBytes_ = 0;
};

/// One-shot digest of in-memory data (64 lower-case hex characters).
std::string sha256Hex(std::string_view data);

/// Digest of a file's contents, read in chunks (works for any size). Returns
/// nullopt if the file cannot be opened or read completely.
std::optional<std::string> sha256File(const std::string& path);

}  // namespace screw::core
