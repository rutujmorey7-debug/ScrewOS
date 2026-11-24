#pragma once

#include <cstddef>
#include <optional>
#include <string>

namespace screw::core {

/// Reads a text file in full, up to `maxBytes`. Works for /proc and /sys files
/// whose reported size is zero. Returns nullopt if the file cannot be read.
/// Content beyond `maxBytes` is discarded.
std::optional<std::string> readTextFile(const std::string& path, std::size_t maxBytes = 1U << 20);

}  // namespace screw::core
