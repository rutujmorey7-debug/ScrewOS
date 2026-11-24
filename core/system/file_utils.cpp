#include "screw/core/file_utils.h"

#include <fstream>

namespace screw::core {

std::optional<std::string> readTextFile(const std::string& path, std::size_t maxBytes) {
  std::ifstream in(path, std::ios::in | std::ios::binary);
  if (!in.is_open()) return std::nullopt;

  std::string out;
  char buffer[4096];
  while (in && out.size() < maxBytes) {
    in.read(buffer, sizeof buffer);
    out.append(buffer, static_cast<std::size_t>(in.gcount()));
  }
  if (in.bad()) return std::nullopt;
  if (out.size() > maxBytes) out.resize(maxBytes);
  return out;
}

}  // namespace screw::core
