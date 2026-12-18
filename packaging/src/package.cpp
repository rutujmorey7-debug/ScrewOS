#include "screw/packaging/package.h"

#include <sys/stat.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "screw/core/atomic_write.h"
#include "screw/core/sha256.h"

namespace screw::packaging {

namespace fs = std::filesystem;
using core::Status;

namespace {

constexpr char kPackageMagic[9] = "SCREWPKG";
constexpr std::size_t kMagicLen = 8;
constexpr std::uint32_t kFormat = 1;
constexpr std::size_t kHashLen = 64;

void putU16(std::string& s, std::uint16_t v) {
  s.push_back(static_cast<char>(v & 0xFF));
  s.push_back(static_cast<char>(v >> 8));
}
void putU32(std::string& s, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}
void putU64(std::string& s, std::uint64_t v) {
  for (int i = 0; i < 8; ++i) s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

struct Reader {
  const std::string& data;
  std::size_t pos;
  std::size_t end;
  std::size_t remaining() const { return end - pos; }
  bool u8(std::uint8_t& v) {
    if (remaining() < 1) return false;
    v = static_cast<std::uint8_t>(data[pos++]);
    return true;
  }
  bool u16(std::uint16_t& v) {
    if (remaining() < 2) return false;
    v = static_cast<std::uint16_t>(static_cast<std::uint8_t>(data[pos]) | (static_cast<std::uint8_t>(data[pos + 1]) << 8));
    pos += 2;
    return true;
  }
  bool u32(std::uint32_t& v) {
    if (remaining() < 4) return false;
    v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(data[pos + static_cast<std::size_t>(i)])) << (8 * i);
    pos += 4;
    return true;
  }
  bool u64(std::uint64_t& v) {
    if (remaining() < 8) return false;
    v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(static_cast<std::uint8_t>(data[pos + static_cast<std::size_t>(i)])) << (8 * i);
    pos += 8;
    return true;
  }
};

std::string lowerAscii(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return s;
}

Status checkArchiveFiles(const std::vector<ArchiveFile>& files, const ArchiveLimits& limits) {
  if (files.size() > limits.maxFiles) return Status::failure("archive has too many files");
  std::uint64_t total = 0;
  std::set<std::string> seen;
  for (const auto& f : files) {
    if (!isSafeRelativePath(f.path)) return Status::failure("unsafe path in archive: '" + f.path + "'");
    if (!seen.insert(lowerAscii(f.path)).second) return Status::failure("duplicate path in archive: '" + f.path + "'");
    if (f.content.size() > limits.maxFileBytes) return Status::failure("file too large: '" + f.path + "'");
    total += f.content.size();
    if (total > limits.maxTotalBytes) return Status::failure("archive is larger than the allowed total size");
  }
  return Status::success();
}

}  // namespace

Status validatePackageFiles(const std::vector<ArchiveFile>& files, Manifest& manifest, const PackageLimits& limits) {
  if (auto st = checkArchiveFiles(files, limits); !st.isOk()) return st;
  const auto it = std::find_if(files.begin(), files.end(), [](const ArchiveFile& f) { return f.path == "manifest.json"; });
  if (it == files.end()) return Status::failure("package has no manifest.json");
  const auto parsed = parseManifest(it->content);
  if (!parsed.ok()) {
    std::string msg = "invalid manifest:";
    for (const auto& e : parsed.errors) msg += "\n  - " + e;
    return Status::failure(msg);
  }
  bool hasEntry = false, hasIcon = parsed.manifest->icon.empty();
  for (const auto& f : files) {
    const auto slash = f.path.find('/');
    const std::string top = f.path.substr(0, slash);
    const bool allowedTop = slash == std::string::npos ? f.path == "manifest.json"
                                                       : (top == "bin" || top == "resources" || top == "modules" || top == "assets");
    if (!allowedTop) {
      return Status::failure("'" + f.path + "' is not allowed: a package may contain only manifest.json and the "
                             "bin/, resources/, modules/ and assets/ folders");
    }
    if (f.path == parsed.manifest->entry) {
      hasEntry = true;
      if (!f.executable) return Status::failure("entry '" + f.path + "' is not marked executable");
    }
    if (f.path == parsed.manifest->icon) hasIcon = true;
  }
  if (!hasEntry) return Status::failure("entry '" + parsed.manifest->entry + "' is not in the package");
  if (!hasIcon) return Status::failure("icon '" + parsed.manifest->icon + "' is not in the package");
  manifest = *parsed.manifest;
  return Status::success();
}

Status encodeArchive(const std::vector<ArchiveFile>& files, const char (&magic)[9], std::string& out, const ArchiveLimits& limits) {
  if (auto st = checkArchiveFiles(files, limits); !st.isOk()) return st;
  std::string bytes(magic, kMagicLen);
  putU32(bytes, kFormat);
  putU32(bytes, static_cast<std::uint32_t>(files.size()));
  for (const auto& f : files) {
    putU16(bytes, static_cast<std::uint16_t>(f.path.size()));
    bytes.push_back(f.executable ? 1 : 0);
    putU64(bytes, f.content.size());
    bytes += f.path;
    bytes += f.content;
  }
  bytes += core::sha256Hex(bytes);
  out = std::move(bytes);
  return Status::success();
}

Status decodeArchive(const std::string& bytes, const char (&magic)[9], std::vector<ArchiveFile>& out, const ArchiveLimits& limits) {
  if (bytes.size() < kMagicLen + 8 + kHashLen || std::memcmp(bytes.data(), magic, kMagicLen) != 0) {
    return Status::failure("not a SCREW archive of the expected kind (bad header)");
  }
  const std::size_t bodyEnd = bytes.size() - kHashLen;
  if (core::sha256Hex(std::string_view(bytes.data(), bodyEnd)) != std::string_view(bytes.data() + bodyEnd, kHashLen)) {
    return Status::failure("archive is corrupted or was modified (checksum mismatch)");
  }
  Reader r{bytes, kMagicLen, bodyEnd};
  std::uint32_t format = 0, count = 0;
  if (!r.u32(format) || !r.u32(count)) return Status::failure("truncated archive header");
  if (format != kFormat) return Status::failure("unsupported archive format version");
  if (count > limits.maxFiles) return Status::failure("archive has too many files");
  std::vector<ArchiveFile> files;
  std::uint64_t total = 0;
  for (std::uint32_t i = 0; i < count; ++i) {
    std::uint16_t pathLen = 0;
    std::uint8_t flags = 0;
    std::uint64_t size = 0;
    if (!r.u16(pathLen) || !r.u8(flags) || !r.u64(size)) return Status::failure("truncated file entry");
    if (flags & ~1U) return Status::failure("unknown flags in file entry");
    if (pathLen == 0 || pathLen > 255 || r.remaining() < pathLen) return Status::failure("bad path length");
    ArchiveFile f;
    f.path.assign(bytes, r.pos, pathLen);
    r.pos += pathLen;
    f.executable = (flags & 1U) != 0;
    // Check against the remaining bytes BEFORE allocating: a forged size cannot cause a huge allocation.
    if (size > r.remaining() || size > limits.maxFileBytes) return Status::failure("file size exceeds the archive or limits");
    total += size;
    if (total > limits.maxTotalBytes) return Status::failure("archive is larger than the allowed total size");
    f.content.assign(bytes, r.pos, static_cast<std::size_t>(size));
    r.pos += static_cast<std::size_t>(size);
    files.push_back(std::move(f));
  }
  if (r.remaining() != 0) return Status::failure("unexpected data after the last file");
  if (auto st = checkArchiveFiles(files, limits); !st.isOk()) return st;
  out = std::move(files);
  return Status::success();
}

Status encodePackage(const Package& pkg, std::string& out, const PackageLimits& limits) {
  Manifest manifest;
  if (auto st = validatePackageFiles(pkg.files, manifest, limits); !st.isOk()) return st;
  return encodeArchive(pkg.files, kPackageMagic, out, limits);
}

Status decodePackage(const std::string& bytes, Package& out, const PackageLimits& limits) {
  std::vector<ArchiveFile> files;
  if (auto st = decodeArchive(bytes, kPackageMagic, files, limits); !st.isOk()) return st;
  Package pkg;
  if (auto st = validatePackageFiles(files, pkg.manifest, limits); !st.isOk()) return st;
  pkg.files = std::move(files);
  out = std::move(pkg);
  return Status::success();
}

Status readPackageFile(const std::string& path, Package& out, const PackageLimits& limits) {
  struct stat st {};
  if (::stat(path.c_str(), &st) != 0) return Status::failure("cannot open '" + path + "': " + std::strerror(errno));
  if (!S_ISREG(st.st_mode)) return Status::failure("'" + path + "' is not a regular file");
  if (static_cast<std::uint64_t>(st.st_size) > limits.maxTotalBytes + 16ULL * 1024 * 1024) {
    return Status::failure("package file is too large");
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) return Status::failure("cannot read '" + path + "'");
  std::ostringstream ss;
  ss << in.rdbuf();
  return decodePackage(ss.str(), out, limits);
}

Status packDirectory(const std::string& directory, const std::string& archivePath, const PackageLimits& limits) {
  std::error_code ec;
  if (!fs::is_directory(directory, ec)) return Status::failure("'" + directory + "' is not a directory");
  Package pkg;
  std::vector<fs::path> paths;
  for (fs::recursive_directory_iterator it(directory, fs::directory_options::none, ec), end; !ec && it != end; it.increment(ec)) {
    const fs::path p = it->path();
    const auto type = it->symlink_status(ec).type();
    if (type == fs::file_type::symlink) return Status::failure("'" + p.string() + "' is a symbolic link; packages cannot contain links");
    if (type == fs::file_type::directory) continue;
    if (type != fs::file_type::regular) return Status::failure("'" + p.string() + "' is not a regular file");
    paths.push_back(p);
  }
  if (ec) return Status::failure("cannot read '" + directory + "': " + ec.message());
  std::sort(paths.begin(), paths.end());
  for (const auto& p : paths) {
    PackageFile f;
    f.path = fs::relative(p, directory, ec).generic_string();
    struct stat st {};
    if (::stat(p.c_str(), &st) != 0) return Status::failure("cannot inspect '" + p.string() + "'");
    f.executable = (st.st_mode & S_IXUSR) != 0;
    if (static_cast<std::uint64_t>(st.st_size) > limits.maxFileBytes) return Status::failure("file too large: '" + f.path + "'");
    std::ifstream in(p, std::ios::binary);
    if (!in) return Status::failure("cannot read '" + p.string() + "'");
    std::ostringstream ss;
    ss << in.rdbuf();
    f.content = ss.str();
    pkg.files.push_back(std::move(f));
  }
  if (auto st = validatePackageFiles(pkg.files, pkg.manifest, limits); !st.isOk()) return st;
  std::string bytes;
  if (auto st = encodePackage(pkg, bytes, limits); !st.isOk()) return st;
  core::AtomicWriteOptions options;
  options.mode = 0644;
  return core::atomicWriteFile(archivePath, bytes, options);
}

}  // namespace screw::packaging
