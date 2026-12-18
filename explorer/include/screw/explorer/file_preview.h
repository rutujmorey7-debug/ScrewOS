#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "screw/core/status.h"

namespace screw::explorer {

enum class PreviewKind {
  Directory,
  Empty,       ///< A regular file with no content.
  Text,        ///< Valid UTF-8 without binary control characters.
  Image,       ///< A recognised image format (header parsed; pixels are not decoded here).
  Binary,      ///< Anything else that is readable: shown as a hex dump.
  Special,     ///< Device, FIFO or socket: never opened, because opening can block or have side effects.
  Unreadable   ///< Permission denied or I/O error; see `note`.
};

struct ImageInfo {
  std::string format;  ///< "PNG", "JPEG", "GIF", "BMP" or "WEBP".
  std::optional<std::uint32_t> width;   ///< Empty when the header could not be parsed (e.g. WEBP variants).
  std::optional<std::uint32_t> height;
};

struct PreviewOptions {
  std::size_t maxTextBytes = 64 * 1024;
  std::size_t hexBytes = 512;
};

struct Preview {
  PreviewKind kind = PreviewKind::Unreadable;
  std::string mimeType;        ///< Best guess from the first bytes ("text/plain", "image/png", ...).
  std::string text;            ///< Kind::Text: the beginning of the file, cut on a character boundary.
  std::string hexDump;         ///< Kind::Binary: "offset  hex bytes  |ascii|" lines.
  std::optional<ImageInfo> image;
  std::uint64_t sizeBytes = 0; ///< From stat(2); not meaningful for kernel interfaces.
  bool truncated = false;      ///< The file has more content than was loaded.
  bool onVirtualFilesystem = false;
  std::string note;            ///< Explanation for Special/Unreadable and for kernel interfaces.
};

/// Previews `path`, following symbolic links. Reads at most maxTextBytes (text) or the first
/// 8 KiB plus hexBytes (classification and hex dump); never reads a whole large file.
/// Only regular files and directories are ever opened.
Preview previewFile(const std::string& path, const PreviewOptions& options = {});

/// Parses PNG, JPEG, GIF, BMP and WEBP headers from the first bytes of a file. Returns nullopt
/// if `data` is not a recognised image.
std::optional<ImageInfo> parseImageHeader(std::string_view data);

/// MIME type from magic bytes (PNG, JPEG, GIF, BMP, WEBP, PDF, ZIP, GZIP, ELF), otherwise
/// "text/plain" if the data looks like text and "application/octet-stream" if not.
std::string guessMimeType(std::string_view data, bool looksLikeText);

/// True if `data` is valid UTF-8 (an incomplete character at the very end is tolerated because
/// previews cut files at arbitrary points), contains no NUL and few control characters.
bool looksLikeText(std::string_view data);

/// Classic hex dump: 16 bytes per line with offsets and an ASCII column.
std::string hexDump(std::string_view data);

}  // namespace screw::explorer
