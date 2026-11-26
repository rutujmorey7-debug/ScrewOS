#include "screw/explorer/file_preview.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>

#include "screw/core/permissions.h"

namespace screw::explorer {

namespace {

constexpr std::size_t kSniffBytes = 8192;

std::uint32_t be16(const unsigned char* p) { return (static_cast<std::uint32_t>(p[0]) << 8) | p[1]; }
std::uint32_t be32(const unsigned char* p) { return (be16(p) << 16) | be16(p + 2); }
std::uint32_t le16(const unsigned char* p) { return (static_cast<std::uint32_t>(p[1]) << 8) | p[0]; }
std::uint32_t le32(const unsigned char* p) { return (le16(p + 2) << 16) | le16(p); }

bool startsWith(std::string_view data, std::string_view prefix) {
  return data.size() >= prefix.size() && data.substr(0, prefix.size()) == prefix;
}

/// Length of a valid UTF-8 sequence at data[i], 0 if invalid, or -1 if the data ends inside it.
int utf8Length(std::string_view data, std::size_t i) {
  const auto b0 = static_cast<unsigned char>(data[i]);
  std::size_t need = 0;
  if (b0 < 0x80) return 1;
  if (b0 >= 0xC2 && b0 <= 0xDF) need = 2;
  else if (b0 >= 0xE0 && b0 <= 0xEF) need = 3;
  else if (b0 >= 0xF0 && b0 <= 0xF4) need = 4;
  else return 0;
  if (i + need > data.size()) {
    // Incomplete at the end: acceptable only if the bytes present are valid continuations.
    for (std::size_t k = i + 1; k < data.size(); ++k) {
      if ((static_cast<unsigned char>(data[k]) & 0xC0U) != 0x80U) return 0;
    }
    return -1;
  }
  for (std::size_t k = 1; k < need; ++k) {
    if ((static_cast<unsigned char>(data[i + k]) & 0xC0U) != 0x80U) return 0;
  }
  const auto b1 = static_cast<unsigned char>(data[i + 1]);
  if (b0 == 0xE0 && b1 < 0xA0) return 0;
  if (b0 == 0xED && b1 >= 0xA0) return 0;
  if (b0 == 0xF0 && b1 < 0x90) return 0;
  if (b0 == 0xF4 && b1 >= 0x90) return 0;
  return static_cast<int>(need);
}

std::optional<ImageInfo> parseJpeg(std::string_view data) {
  const auto* p = reinterpret_cast<const unsigned char*>(data.data());
  const std::size_t n = data.size();
  ImageInfo info{"JPEG", std::nullopt, std::nullopt};
  std::size_t i = 2;
  while (i + 4 <= n) {
    if (p[i] != 0xFF) {
      ++i;
      continue;
    }
    while (i < n && p[i] == 0xFF) ++i;  // fill bytes
    if (i >= n) break;
    const unsigned char marker = p[i++];
    if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;  // no length field
    if (marker == 0xD9) break;
    if (i + 2 > n) break;
    const std::uint32_t length = be16(p + i);
    const bool isStartOfFrame = marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
    if (isStartOfFrame) {
      if (i + 7 > n || length < 8) break;
      info.height = be16(p + i + 3);
      info.width = be16(p + i + 5);
      break;
    }
    if (length < 2) break;
    i += length;
  }
  return info;
}

}  // namespace

bool looksLikeText(std::string_view data) {
  if (data.empty()) return true;
  std::size_t controls = 0;
  for (std::size_t i = 0; i < data.size();) {
    const auto c = static_cast<unsigned char>(data[i]);
    if (c == 0) return false;
    if (c < 0x80) {
      if ((c < 0x20 && c != '\t' && c != '\n' && c != '\r' && c != '\f' && c != '\b' && c != 0x1B) || c == 0x7F) {
        ++controls;
      }
      ++i;
      continue;
    }
    const int len = utf8Length(data, i);
    if (len == 0) return false;
    if (len < 0) break;  // incomplete character at the cut: fine
    i += static_cast<std::size_t>(len);
  }
  return controls * 50 <= data.size();  // at most 2 % stray control characters
}

std::optional<ImageInfo> parseImageHeader(std::string_view data) {
  const auto* p = reinterpret_cast<const unsigned char*>(data.data());
  if (startsWith(data, "\x89PNG\r\n\x1a\n")) {
    ImageInfo info{"PNG", std::nullopt, std::nullopt};
    if (data.size() >= 24 && std::memcmp(data.data() + 12, "IHDR", 4) == 0) {
      info.width = be32(p + 16);
      info.height = be32(p + 20);
    }
    return info;
  }
  if (startsWith(data, "\xFF\xD8\xFF")) return parseJpeg(data);
  if (startsWith(data, "GIF87a") || startsWith(data, "GIF89a")) {
    ImageInfo info{"GIF", std::nullopt, std::nullopt};
    if (data.size() >= 10) {
      info.width = le16(p + 6);
      info.height = le16(p + 8);
    }
    return info;
  }
  if (startsWith(data, "BM") && data.size() >= 26) {
    // BITMAPINFOHEADER: width at 18, height at 22 (negative height = top-down).
    ImageInfo info{"BMP", std::nullopt, std::nullopt};
    const auto w = static_cast<std::int32_t>(le32(p + 18));
    const auto h = static_cast<std::int32_t>(le32(p + 22));
    if (w > 0 && h != 0 && h != INT32_MIN) {
      info.width = static_cast<std::uint32_t>(w);
      info.height = static_cast<std::uint32_t>(h < 0 ? -h : h);
    }
    return info;
  }
  if (data.size() >= 12 && startsWith(data, "RIFF") && data.substr(8, 4) == "WEBP") {
    ImageInfo info{"WEBP", std::nullopt, std::nullopt};
    if (data.size() >= 30 && data.substr(12, 4) == "VP8X") {  // extended format stores size-1 in 24 bits
      info.width = (static_cast<std::uint32_t>(p[24]) | (static_cast<std::uint32_t>(p[25]) << 8) |
                    (static_cast<std::uint32_t>(p[26]) << 16)) + 1U;
      info.height = (static_cast<std::uint32_t>(p[27]) | (static_cast<std::uint32_t>(p[28]) << 8) |
                     (static_cast<std::uint32_t>(p[29]) << 16)) + 1U;
    }
    return info;
  }
  return std::nullopt;
}

std::string guessMimeType(std::string_view data, bool text) {
  if (const auto image = parseImageHeader(data)) {
    if (image->format == "PNG") return "image/png";
    if (image->format == "JPEG") return "image/jpeg";
    if (image->format == "GIF") return "image/gif";
    if (image->format == "BMP") return "image/bmp";
    return "image/webp";
  }
  if (startsWith(data, "%PDF-")) return "application/pdf";
  if (startsWith(data, "PK\x03\x04")) return "application/zip";
  if (startsWith(data, "\x1f\x8b")) return "application/gzip";
  if (startsWith(data, "\x7f" "ELF")) return "application/x-executable";
  return text ? "text/plain" : "application/octet-stream";
}

std::string hexDump(std::string_view data) {
  std::string out;
  char line[128];
  for (std::size_t offset = 0; offset < data.size(); offset += 16) {
    const std::size_t count = std::min<std::size_t>(16, data.size() - offset);
    int len = std::snprintf(line, sizeof line, "%08zx  ", offset);
    for (std::size_t i = 0; i < 16; ++i) {
      if (i < count) {
        len += std::snprintf(line + len, sizeof line - static_cast<std::size_t>(len), "%02x ",
                             static_cast<unsigned>(static_cast<unsigned char>(data[offset + i])));
      } else {
        len += std::snprintf(line + len, sizeof line - static_cast<std::size_t>(len), "   ");
      }
      if (i == 7) len += std::snprintf(line + len, sizeof line - static_cast<std::size_t>(len), " ");
    }
    len += std::snprintf(line + len, sizeof line - static_cast<std::size_t>(len), " |");
    out.append(line, static_cast<std::size_t>(len));
    for (std::size_t i = 0; i < count; ++i) {
      const auto c = static_cast<unsigned char>(data[offset + i]);
      out.push_back(c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '.');
    }
    out += "|\n";
  }
  return out;
}

Preview previewFile(const std::string& path, const PreviewOptions& options) {
  Preview preview;
  struct stat st {};
  if (::stat(path.c_str(), &st) != 0) {  // follows symlinks
    preview.kind = PreviewKind::Unreadable;
    preview.note = "cannot inspect '" + path + "': " + std::strerror(errno);
    return preview;
  }
  preview.sizeBytes = static_cast<std::uint64_t>(st.st_size);
  preview.onVirtualFilesystem = core::isVirtualFilesystemPath(path);

  if (S_ISDIR(st.st_mode)) {
    preview.kind = PreviewKind::Directory;
    return preview;
  }
  if (!S_ISREG(st.st_mode)) {
    preview.kind = PreviewKind::Special;
    preview.note = "Not a regular file (device, pipe or socket); it is not opened for previewing.";
    return preview;
  }
  if (preview.onVirtualFilesystem) {
    preview.note = "Kernel interface: the reported size is not the content size; content is generated when read.";
  }

  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
  if (fd < 0) {
    preview.kind = PreviewKind::Unreadable;
    preview.note = std::string("cannot read: ") + std::strerror(errno);
    return preview;
  }

  const std::size_t wanted = std::max(options.maxTextBytes, kSniffBytes + options.hexBytes);
  std::string data;
  data.resize(wanted + 1);  // one extra byte tells us whether there is more
  std::size_t got = 0;
  while (got < data.size()) {
    const ssize_t n = ::read(fd, &data[got], data.size() - got);
    if (n > 0) {
      got += static_cast<std::size_t>(n);
    } else if (n == 0) {
      break;
    } else if (errno != EINTR) {
      const int err = errno;
      ::close(fd);
      preview.kind = PreviewKind::Unreadable;
      preview.note = std::string("cannot read: ") + std::strerror(err);
      return preview;
    }
  }
  ::close(fd);
  data.resize(got);
  const bool hasMore = got > wanted;
  if (hasMore) data.resize(wanted);

  if (data.empty()) {
    preview.kind = PreviewKind::Empty;
    preview.mimeType = "inode/x-empty";
    return preview;
  }

  const std::string_view sniff(data.data(), std::min(data.size(), kSniffBytes));
  const bool text = looksLikeText(sniff);
  preview.mimeType = guessMimeType(sniff, text);

  if (const auto image = parseImageHeader(sniff)) {
    preview.kind = PreviewKind::Image;
    preview.image = image;
    return preview;
  }
  if (text) {
    preview.kind = PreviewKind::Text;
    std::size_t limit = std::min(data.size(), options.maxTextBytes);
    preview.truncated = hasMore || data.size() > options.maxTextBytes;
    if (preview.truncated) {
      // Do not cut inside a multi-byte character.
      while (limit > 0 && (static_cast<unsigned char>(data[limit]) & 0xC0U) == 0x80U) --limit;
    }
    preview.text = data.substr(0, limit);
    return preview;
  }
  preview.kind = PreviewKind::Binary;
  preview.truncated = hasMore || data.size() > options.hexBytes;
  preview.hexDump = hexDump(std::string_view(data).substr(0, options.hexBytes));
  return preview;
}

}  // namespace screw::explorer
