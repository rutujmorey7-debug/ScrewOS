#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>

#include "screw/explorer/file_preview.h"
#include "test_framework.h"

using namespace screw::explorer;
namespace fs = std::filesystem;

namespace {
fs::path makeTempDir() {
  const auto dir = fs::temp_directory_path() / ("screw-test-prev-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}
void write(const fs::path& p, const std::string& content) { std::ofstream(p, std::ios::binary) << content; }
std::string pngHeader(std::uint32_t w, std::uint32_t h) {
  std::string s("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR", 16);
  for (std::uint32_t v : {w, h}) {
    s.push_back(static_cast<char>(v >> 24)); s.push_back(static_cast<char>(v >> 16));
    s.push_back(static_cast<char>(v >> 8)); s.push_back(static_cast<char>(v));
  }
  return s;
}
}  // namespace

SCREW_TEST(looksLikeText_utf8Rules) {
  CHECK(looksLikeText("hello\nworld\t!"));
  CHECK(looksLikeText("caf\xc3\xa9"));
  CHECK(looksLikeText("caf\xc3"));                        // cut mid-character: tolerated
  CHECK(!looksLikeText("bad\xff" "byte"));
  CHECK(!looksLikeText(std::string_view("nul\0byte", 8)));
  CHECK(!looksLikeText("\xc0\xaf"));                       // overlong encoding
  CHECK(!looksLikeText("\xed\xa0\x80"));                   // surrogate
  CHECK(!looksLikeText("\x01\x02\x03\x04\x05\x06\x07"));   // control characters
}

SCREW_TEST(parseImageHeader_dimensions) {
  const auto png = parseImageHeader(pngHeader(640, 480));
  CHECK(png.has_value());
  if (png) { CHECK_EQ(png->format, std::string("PNG")); CHECK_EQ(*png->width, 640U); CHECK_EQ(*png->height, 480U); }
  const auto gif = parseImageHeader(std::string("GIF89a") + std::string("\x20\x01\x10\x00", 4));
  CHECK(gif.has_value());
  if (gif) { CHECK_EQ(*gif->width, 288U); CHECK_EQ(*gif->height, 16U); }
  // JPEG: SOI, APP0 (length 4), SOF0 length 11, precision, height 300, width 500
  const std::string jpg("\xff\xd8\xff\xe0\x00\x04\x00\x00\xff\xc0\x00\x0b\x08\x01\x2c\x01\xf4\x03\x00", 19);
  const auto j = parseImageHeader(jpg);
  CHECK(j.has_value());
  if (j) { CHECK_EQ(*j->width, 500U); CHECK_EQ(*j->height, 300U); }
  CHECK(!parseImageHeader("plain text").has_value());
  CHECK(!parseImageHeader("").has_value());
  // truncated headers must not crash or read out of bounds
  CHECK(parseImageHeader(std::string("\x89PNG\r\n\x1a\n", 8)).has_value());
  CHECK(parseImageHeader(std::string("\xff\xd8\xff", 3)).has_value());
}

SCREW_TEST(hexDump_format) {
  const std::string d = hexDump(std::string("AB\x00\xff", 4));
  CHECK_EQ(d.substr(0, 8), std::string("00000000"));
  CHECK(d.find("41 42 00 ff") != std::string::npos);
  CHECK(d.find("|AB..|") != std::string::npos);
}

SCREW_TEST(previewFile_textBinaryImageEmptyDirectory) {
  const auto dir = makeTempDir();
  write(dir / "t.txt", "hello \xe2\x9c\x93");
  write(dir / "b.bin", std::string("\x7f" "ELF\0\1\2\3", 8));
  write(dir / "i.png", pngHeader(3, 4));
  write(dir / "e", "");
  auto t = previewFile((dir / "t.txt").string());
  CHECK(t.kind == PreviewKind::Text);
  CHECK_EQ(t.text, std::string("hello \xe2\x9c\x93"));
  CHECK_EQ(t.mimeType, std::string("text/plain"));
  auto b = previewFile((dir / "b.bin").string());
  CHECK(b.kind == PreviewKind::Binary);
  CHECK_EQ(b.mimeType, std::string("application/x-executable"));
  CHECK(!b.hexDump.empty());
  auto i = previewFile((dir / "i.png").string());
  CHECK(i.kind == PreviewKind::Image);
  CHECK(i.image.has_value());
  CHECK(previewFile((dir / "e").string()).kind == PreviewKind::Empty);
  CHECK(previewFile(dir.string()).kind == PreviewKind::Directory);
  CHECK(previewFile((dir / "missing").string()).kind == PreviewKind::Unreadable);
  fs::remove_all(dir);
}

SCREW_TEST(previewFile_truncatesOnCharacterBoundary) {
  const auto dir = makeTempDir();
  std::string s;
  for (int i = 0; i < 100; ++i) s += "\xc3\xa9";  // 200 bytes of 2-byte characters
  write(dir / "u.txt", s);
  PreviewOptions o;
  o.maxTextBytes = 51;  // odd: would split a character
  // maxTextBytes is below the sniff size, but the file (200 B) still exceeds it
  const auto p = previewFile((dir / "u.txt").string(), o);
  CHECK(p.kind == PreviewKind::Text);
  CHECK(p.truncated);
  CHECK(looksLikeText(p.text));
  CHECK(p.text.size() <= 51);
  CHECK_EQ(p.text.size() % 2, static_cast<std::size_t>(0));  // never ends inside a 2-byte character
  CHECK_EQ(p.text.size(), static_cast<std::size_t>(50));
  fs::remove_all(dir);
}

SCREW_TEST(previewFile_neverOpensFifo) {
  const auto dir = makeTempDir();
  const auto fifo = dir / "pipe";
  CHECK(::mkfifo(fifo.c_str(), 0600) == 0);
  const auto p = previewFile(fifo.string());  // would block forever if opened for reading
  CHECK(p.kind == PreviewKind::Special);
  fs::remove_all(dir);
}

SCREW_TEST(previewFile_procFileFlaggedVirtual) {
  if (!fs::exists("/proc/self/status")) return;
  const auto p = previewFile("/proc/self/status");
  CHECK(p.onVirtualFilesystem);
  CHECK(!p.note.empty());
  CHECK(p.kind == PreviewKind::Text);
}
