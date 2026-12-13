#include "screw/explorer/zip_archive.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
#include <zlib.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

#include "screw/explorer/path_utils.h"

namespace screw::explorer {
namespace fs = std::filesystem;

namespace {
std::uint16_t rd16(const unsigned char* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t rd32(const unsigned char* p) { return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24); }
void wr16(std::string& o, std::uint32_t v) { o.push_back(static_cast<char>(v & 0xff)); o.push_back(static_cast<char>((v >> 8) & 0xff)); }
void wr32(std::string& o, std::uint32_t v) { wr16(o, v & 0xffff); wr16(o, v >> 16); }

std::int64_t dosToEpoch(std::uint16_t date, std::uint16_t time) {
  if (date == 0) return 0;
  std::tm tm{};
  tm.tm_year = ((date >> 9) & 0x7f) + 80;
  tm.tm_mon = ((date >> 5) & 0xf) - 1;
  tm.tm_mday = date & 0x1f;
  tm.tm_hour = (time >> 11) & 0x1f;
  tm.tm_min = (time >> 5) & 0x3f;
  tm.tm_sec = (time & 0x1f) * 2;
  tm.tm_isdst = -1;
  const std::time_t t = std::mktime(&tm);
  return t == static_cast<std::time_t>(-1) ? 0 : static_cast<std::int64_t>(t);
}
void epochToDos(std::int64_t epoch, std::uint16_t& date, std::uint16_t& time) {
  std::time_t t = static_cast<std::time_t>(epoch);
  std::tm tm{};
  ::localtime_r(&t, &tm);
  if (tm.tm_year < 80) {
    date = (1 << 5) | 1;
    time = 0;
    return;
  }
  date = static_cast<std::uint16_t>(((tm.tm_year - 80) << 9) | ((tm.tm_mon + 1) << 5) | tm.tm_mday);
  time = static_cast<std::uint16_t>((tm.tm_hour << 11) | (tm.tm_min << 5) | (tm.tm_sec / 2));
}

// A name from the archive is acceptable only if it is a clean relative path.
bool safeRelative(const std::string& name) {
  if (name.empty() || name[0] == '/' || name.find('\0') != std::string::npos || name.find('\\') != std::string::npos) return false;
  std::size_t i = 0;
  while (i <= name.size()) {
    const auto j = name.find('/', i);
    const std::string part = name.substr(i, j == std::string::npos ? std::string::npos : j - i);
    if (part == "..") return false;
    if (j == std::string::npos) break;
    i = j + 1;
  }
  return true;
}
}  // namespace

core::Status ZipArchive::open(const std::string& path, ZipArchive& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return core::Status::failure("cannot open '" + path + "'");
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  if (size < 22) return core::Status::failure("not a ZIP archive (too small)");
  const std::streamoff tailLen = std::min<std::streamoff>(size, 22 + 65535);
  std::string tail(static_cast<std::size_t>(tailLen), '\0');
  in.seekg(size - tailLen);
  in.read(tail.data(), tailLen);
  const auto* t = reinterpret_cast<const unsigned char*>(tail.data());
  std::streamoff eocd = -1;
  for (std::streamoff i = tailLen - 22; i >= 0; --i)
    if (rd32(t + i) == 0x06054b50) {
      eocd = i;
      break;
    }
  if (eocd < 0) return core::Status::failure("not a ZIP archive (no end-of-central-directory record)");
  const unsigned char* e = t + eocd;
  if (rd16(e + 4) != 0 || rd16(e + 6) != 0) return core::Status::failure("multi-disk ZIP archives are not supported");
  const std::uint32_t count = rd16(e + 10), cdSize = rd32(e + 12), cdOff = rd32(e + 16);
  if (count == 0xffff || cdSize == 0xffffffffu || cdOff == 0xffffffffu) return core::Status::failure("ZIP64 archives are not supported");
  if (static_cast<std::streamoff>(cdOff) + cdSize > size) return core::Status::failure("the ZIP archive is damaged (bad directory offset)");
  std::string cd(cdSize, '\0');
  in.seekg(cdOff);
  in.read(cd.data(), cdSize);
  if (!in) return core::Status::failure("the ZIP archive is damaged (cannot read the directory)");
  ZipArchive a;
  a.path_ = path;
  const auto* p = reinterpret_cast<const unsigned char*>(cd.data());
  std::size_t pos = 0;
  for (std::uint32_t i = 0; i < count; ++i) {
    if (pos + 46 > cd.size() || rd32(p + pos) != 0x02014b50) return core::Status::failure("the ZIP archive is damaged (bad directory entry)");
    ZipEntry z;
    const std::uint16_t flags = rd16(p + pos + 8), nameLen = rd16(p + pos + 28), extraLen = rd16(p + pos + 30), commentLen = rd16(p + pos + 32);
    z.method = rd16(p + pos + 10);
    z.modified = dosToEpoch(rd16(p + pos + 14), rd16(p + pos + 12));
    z.crc32 = rd32(p + pos + 16);
    z.compressedSize = rd32(p + pos + 20);
    z.size = rd32(p + pos + 24);
    z.localHeaderOffset = rd32(p + pos + 42);
    z.encrypted = (flags & 1) != 0;
    const std::uint16_t madeBy = rd16(p + pos + 4);
    const std::uint32_t ext = rd32(p + pos + 38);
    if ((madeBy >> 8) == 3) z.unixMode = (ext >> 16) & 07777;
    if (pos + 46 + nameLen + extraLen + commentLen > cd.size()) return core::Status::failure("the ZIP archive is damaged (entry overruns the directory)");
    z.name.assign(cd.data() + pos + 46, nameLen);
    z.isDirectory = !z.name.empty() && z.name.back() == '/';
    a.entries_.push_back(std::move(z));
    pos += 46u + nameLen + extraLen + commentLen;
  }
  out = std::move(a);
  return core::Status::success();
}

std::uint64_t ZipArchive::totalSize() const noexcept {
  std::uint64_t n = 0;
  for (const auto& e : entries_) n += e.size;
  return n;
}

const ZipEntry* ZipArchive::find(const std::string& name) const {
  for (const auto& e : entries_)
    if (e.name == name) return &e;
  return nullptr;
}

std::vector<ZipChild> ZipArchive::list(const std::string& folder) const {
  std::map<std::string, ZipChild> kids;
  for (const auto& e : entries_) {
    if (e.name.compare(0, folder.size(), folder) != 0 || e.name.size() == folder.size()) continue;
    const std::string rest = e.name.substr(folder.size());
    const auto slash = rest.find('/');
    ZipChild c;
    if (slash == std::string::npos) {
      c.name = rest;
      c.path = e.name;
      c.size = e.size;
      c.modified = e.modified;
    } else {
      c.name = rest.substr(0, slash);
      c.path = folder + c.name + "/";
      c.isDirectory = true;
      if (slash + 1 == rest.size()) c.modified = e.modified;
    }
    if (c.name.empty()) continue;
    auto it = kids.find(c.path);
    if (it == kids.end()) kids.emplace(c.path, std::move(c));
    else if (c.modified != 0 && it->second.modified == 0) it->second.modified = c.modified;
  }
  std::vector<ZipChild> out;
  for (auto& [k, v] : kids) out.push_back(std::move(v));
  return out;
}

namespace {
bool readLocalData(std::ifstream& in, const ZipEntry& e, std::uint64_t& dataOffset, std::string& err) {
  unsigned char h[30];
  in.clear();
  in.seekg(static_cast<std::streamoff>(e.localHeaderOffset));
  in.read(reinterpret_cast<char*>(h), 30);
  if (!in || rd32(h) != 0x04034b50) {
    err = "damaged entry header";
    return false;
  }
  dataOffset = e.localHeaderOffset + 30u + rd16(h + 26) + rd16(h + 28);
  return true;
}

// Streams one entry's data through `sink`. Verifies the CRC and the declared size. `limit` caps the output (0 = none).
bool inflateEntry(std::ifstream& in, const ZipEntry& e, const std::function<bool(const char*, std::size_t)>& sink,
                  std::string& err, const std::atomic<bool>* cancel) {
  if (e.encrypted) {
    err = "encrypted entries are not supported";
    return false;
  }
  if (e.method != 0 && e.method != 8) {
    err = "unsupported compression method " + std::to_string(e.method);
    return false;
  }
  std::uint64_t off = 0;
  if (!readLocalData(in, e, off, err)) return false;
  in.clear();
  in.seekg(static_cast<std::streamoff>(off));
  z_stream zs{};
  if (e.method == 8 && inflateInit2(&zs, -15) != Z_OK) {
    err = "zlib failure";
    return false;
  }
  std::vector<unsigned char> inBuf(64 * 1024), outBuf(256 * 1024);
  std::uint64_t remaining = e.compressedSize, produced = 0;
  uLong crc = crc32(0L, Z_NULL, 0);
  bool ok = true, end = false, stopped = false;
  while (ok && !end) {
    if (cancel != nullptr && cancel->load()) {
      err = "cancelled";
      ok = false;
      break;
    }
    const std::size_t want = static_cast<std::size_t>(std::min<std::uint64_t>(remaining, inBuf.size()));
    if (want == 0 && e.method == 0) break;
    in.read(reinterpret_cast<char*>(inBuf.data()), static_cast<std::streamsize>(want));
    const std::size_t got = static_cast<std::size_t>(in.gcount());
    if (got != want) {
      err = "unexpected end of archive";
      ok = false;
      break;
    }
    remaining -= got;
    if (e.method == 0) {
      produced += got;
      crc = crc32(crc, inBuf.data(), static_cast<uInt>(got));
      if (produced > e.size) { err = "entry is larger than declared"; ok = false; break; }
      if (!sink(reinterpret_cast<const char*>(inBuf.data()), got)) { stopped = true; break; }
      if (remaining == 0) end = true;
      continue;
    }
    zs.next_in = inBuf.data();
    zs.avail_in = static_cast<uInt>(got);
    do {
      zs.next_out = outBuf.data();
      zs.avail_out = static_cast<uInt>(outBuf.size());
      const int rc = inflate(&zs, Z_NO_FLUSH);
      if (rc != Z_OK && rc != Z_STREAM_END) {
        err = "corrupt compressed data";
        ok = false;
        break;
      }
      const std::size_t n = outBuf.size() - zs.avail_out;
      produced += n;
      if (produced > e.size) { err = "entry is larger than declared (possible decompression bomb)"; ok = false; break; }
      crc = crc32(crc, outBuf.data(), static_cast<uInt>(n));
      if (n > 0 && !sink(reinterpret_cast<const char*>(outBuf.data()), n)) { stopped = true; end = true; break; }
      if (rc == Z_STREAM_END) { end = true; break; }
    } while (zs.avail_out == 0);
    if (remaining == 0 && !end && ok) end = true;
  }
  if (e.method == 8) inflateEnd(&zs);
  if (!ok) return false;
  if (stopped) return true;  // the caller wanted only the beginning (preview)
  if (produced != e.size) {
    err = "the entry is shorter than declared (the data is damaged)";
    return false;
  }
  if (crc != e.crc32) {
    err = "checksum mismatch (the data is damaged)";
    return false;
  }
  return true;
}
}  // namespace

bool ZipArchive::readEntry(const std::string& name, std::size_t maxBytes, std::string& out, std::string& error) const {
  const ZipEntry* e = find(name);
  if (e == nullptr || e->isDirectory) {
    error = "no such file in the archive";
    return false;
  }
  std::ifstream in(path_, std::ios::binary);
  if (!in) {
    error = "cannot open the archive";
    return false;
  }
  out.clear();
  bool truncated = false;
  const bool ok = inflateEntry(in, *e, [&](const char* d, std::size_t n) {
    if (out.size() + n > maxBytes) {
      out.append(d, maxBytes - out.size());
      truncated = true;
      return false;
    }
    out.append(d, n);
    return true;
  }, error, nullptr);
  return ok || truncated;
}

ZipArchive::ExtractResult ZipArchive::extract(const std::vector<std::string>& names, const std::string& dest, bool overwrite,
                                              const std::atomic<bool>* cancel, const std::function<void(const ZipProgress&)>& progress) const {
  ExtractResult r;
  std::vector<const ZipEntry*> todo;
  std::set<std::string> topLevel;
  for (const auto& e : entries_) {
    bool want = names.empty();
    for (const auto& n : names) {
      if (e.name == n || (!n.empty() && n.back() == '/' && e.name.compare(0, n.size(), n) == 0)) want = true;
    }
    if (!want) continue;
    if (!safeRelative(e.name)) {
      r.errors.push_back("skipped '" + e.name + "': the path is unsafe (absolute or contains ..)");
      continue;
    }
    todo.push_back(&e);
  }
  ZipProgress pr;
  pr.itemsTotal = todo.size();
  for (const auto* e : todo) pr.bytesTotal += e->size;
  std::ifstream in(path_, std::ios::binary);
  if (!in) {
    r.errors.push_back("cannot open the archive");
    return r;
  }
  std::error_code ec;
  fs::create_directories(dest, ec);
  if (ec) {
    r.errors.push_back("cannot create '" + dest + "': " + ec.message());
    return r;
  }
  const std::string base = *normalizePath(dest);
  for (const auto* e : todo) {
    if (cancel != nullptr && cancel->load()) {
      r.cancelled = true;
      break;
    }
    pr.current = e->name;
    if (progress) progress(pr);
    std::string rel = e->name;
    if (e->isDirectory) rel.pop_back();
    const std::string target = base + (base == "/" ? "" : "/") + rel;
    // Refuse to write through a symbolic link that an earlier entry (or the destination) may contain.
    bool viaLink = false;
    {
      fs::path cur = base;
      std::size_t i = 0;
      while (i < rel.size()) {
        const auto j = rel.find('/', i);
        cur /= rel.substr(i, j == std::string::npos ? std::string::npos : j - i);
        struct stat st {};
        if (::lstat(cur.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) { viaLink = true; break; }
        if (j == std::string::npos) break;
        i = j + 1;
      }
    }
    if (viaLink) {
      r.errors.push_back("skipped '" + e->name + "': it would be written through a symbolic link");
      continue;
    }
    const auto slash = rel.find('/');
    topLevel.insert(base + (base == "/" ? "" : "/") + rel.substr(0, slash));
    if (e->isDirectory) {
      fs::create_directories(target, ec);
      if (ec) r.errors.push_back("cannot create '" + target + "': " + ec.message());
      continue;
    }
    fs::create_directories(parentPath(target), ec);
    struct stat st {};
    if (::lstat(target.c_str(), &st) == 0 && !overwrite) {
      ++r.skipped;
      r.errors.push_back("'" + rel + "' already exists");
      continue;
    }
    if (::lstat(target.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
      r.errors.push_back("'" + rel + "' is a folder here");
      continue;
    }
    const std::string tmp = target + ".screw-part";
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
      r.errors.push_back("cannot write '" + rel + "': " + std::strerror(errno));
      continue;
    }
    std::string err;
    bool writeOk = true;
    const bool ok = inflateEntry(in, *e, [&](const char* d, std::size_t n) {
      std::size_t off = 0;
      while (off < n) {
        const ssize_t w = ::write(fd, d + off, n - off);
        if (w < 0) { if (errno == EINTR) continue; writeOk = false; return false; }
        off += static_cast<std::size_t>(w);
      }
      pr.bytesDone += n;
      return true;
    }, err, cancel);
    ::close(fd);
    if (!ok || !writeOk) {
      ::unlink(tmp.c_str());
      if (err == "cancelled") r.cancelled = true;
      else r.errors.push_back("'" + rel + "': " + (writeOk ? err : std::string("write failed: ") + std::strerror(errno)));
      if (r.cancelled) break;
      continue;
    }
    const unsigned mode = e->unixMode != 0 ? (e->unixMode & 0777) : 0644;
    ::chmod(tmp.c_str(), mode & ~06000u);
    if (e->modified != 0) {
      utimbuf ub{static_cast<time_t>(e->modified), static_cast<time_t>(e->modified)};
      ::utime(tmp.c_str(), &ub);
    }
    if (::rename(tmp.c_str(), target.c_str()) != 0) {
      ::unlink(tmp.c_str());
      r.errors.push_back("cannot finish '" + rel + "': " + std::strerror(errno));
      continue;
    }
    ++r.filesDone;
    ++pr.itemsDone;
  }
  r.created.assign(topLevel.begin(), topLevel.end());
  if (progress) progress(pr);
  return r;
}

// ---- creation ----
namespace {
struct Written {
  std::string name;
  std::uint32_t crc = 0;
  std::uint64_t csize = 0, usize = 0, offset = 0;
  std::uint16_t date = 0, time = 0, method = 8;
  unsigned mode = 0644;
  bool dir = false;
};
}  // namespace

ZipCreateResult createZip(const std::vector<std::string>& sources, const std::string& archivePath, const std::atomic<bool>* cancel,
                          const std::function<void(const ZipProgress&)>& progress) {
  ZipCreateResult r;
  struct stat ast {};
  if (::lstat(archivePath.c_str(), &ast) == 0) {
    r.errors.push_back("'" + archivePath + "' already exists");
    return r;
  }
  const std::string tmp = archivePath + ".screw-part";
  std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
  if (!out) {
    r.errors.push_back("cannot create '" + archivePath + "'");
    return r;
  }
  std::vector<Written> written;
  std::uint64_t pos = 0;
  ZipProgress pr;
  auto put = [&](const std::string& s) { out.write(s.data(), static_cast<std::streamsize>(s.size())); pos += s.size(); };

  // Collect files first, so progress has totals.
  struct Item { std::string abs, rel; bool dir; struct stat st; };
  std::vector<Item> items;
  std::function<void(const std::string&, const std::string&)> walk = [&](const std::string& abs, const std::string& rel) {
    struct stat st {};
    if (::lstat(abs.c_str(), &st) != 0) { r.errors.push_back("cannot read '" + abs + "'"); return; }
    if (S_ISLNK(st.st_mode)) return;  // links are skipped, never followed
    if (S_ISDIR(st.st_mode)) {
      items.push_back({abs, rel + "/", true, st});
      std::error_code ec;
      std::vector<std::string> names;
      for (const auto& d : fs::directory_iterator(abs, fs::directory_options::skip_permission_denied, ec)) names.push_back(d.path().filename().string());
      std::sort(names.begin(), names.end());
      for (const auto& n : names) walk(abs + "/" + n, rel + "/" + n);
    } else if (S_ISREG(st.st_mode)) {
      items.push_back({abs, rel, false, st});
      pr.bytesTotal += static_cast<std::uint64_t>(st.st_size);
    }
  };
  for (const auto& s : sources) {
    const auto n = normalizePath(s);
    if (!n) { r.errors.push_back("'" + s + "' is not an absolute path"); continue; }
    walk(*n, baseName(*n));
  }
  pr.itemsTotal = items.size();
  std::vector<unsigned char> buf(128 * 1024), zbuf(128 * 1024);
  for (const auto& it : items) {
    if (cancel != nullptr && cancel->load()) { r.cancelled = true; break; }
    pr.current = it.abs;
    if (progress) progress(pr);
    Written w;
    w.name = it.rel;
    w.dir = it.dir;
    epochToDos(static_cast<std::int64_t>(it.st.st_mtime), w.date, w.time);
    w.mode = it.st.st_mode & 0777;
    w.offset = pos;
    if (it.dir) {
      w.method = 0;
      std::string h;
      wr32(h, 0x04034b50); wr16(h, 20); wr16(h, 0x800); wr16(h, 0); wr16(h, w.time); wr16(h, w.date);
      wr32(h, 0); wr32(h, 0); wr32(h, 0); wr16(h, w.name.size()); wr16(h, 0);
      put(h + w.name);
      written.push_back(w);
      continue;
    }
    if (it.st.st_size >= 0xffffffffLL) { r.errors.push_back("'" + it.abs + "' is 4 GiB or larger; ZIP64 is not supported"); continue; }
    std::ifstream in(it.abs, std::ios::binary);
    if (!in) { r.errors.push_back("cannot read '" + it.abs + "'"); continue; }
    // Header with zeros; patched after the data is known (we can seek in our own output).
    std::string h;
    wr32(h, 0x04034b50); wr16(h, 20); wr16(h, 0x800); wr16(h, 8); wr16(h, w.time); wr16(h, w.date);
    const std::streamoff patchAt = out.tellp() + static_cast<std::streamoff>(14);
    wr32(h, 0); wr32(h, 0); wr32(h, 0); wr16(h, w.name.size()); wr16(h, 0);
    put(h + w.name);
    z_stream zs{};
    deflateInit2(&zs, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
    uLong crc = crc32(0L, Z_NULL, 0);
    bool eof = false, bad = false;
    while (!eof) {
      in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
      const std::size_t got = static_cast<std::size_t>(in.gcount());
      eof = got < buf.size();
      crc = crc32(crc, buf.data(), static_cast<uInt>(got));
      w.usize += got;
      pr.bytesDone += got;
      zs.next_in = buf.data();
      zs.avail_in = static_cast<uInt>(got);
      do {
        zs.next_out = zbuf.data();
        zs.avail_out = static_cast<uInt>(zbuf.size());
        deflate(&zs, eof ? Z_FINISH : Z_NO_FLUSH);
        const std::size_t n = zbuf.size() - zs.avail_out;
        out.write(reinterpret_cast<const char*>(zbuf.data()), static_cast<std::streamsize>(n));
        pos += n;
        w.csize += n;
      } while (zs.avail_out == 0);
      if (cancel != nullptr && cancel->load()) { r.cancelled = true; bad = true; break; }
      if (progress && (pr.bytesDone & 0xfffff) < buf.size()) progress(pr);
    }
    deflateEnd(&zs);
    if (bad) break;
    w.crc = static_cast<std::uint32_t>(crc);
    const std::streamoff endAt = out.tellp();
    std::string patch;
    wr32(patch, w.crc); wr32(patch, static_cast<std::uint32_t>(w.csize)); wr32(patch, static_cast<std::uint32_t>(w.usize));
    out.seekp(patchAt);
    out.write(patch.data(), 12);
    out.seekp(endAt);
    written.push_back(w);
    ++r.files;
    ++pr.itemsDone;
  }
  if (!r.cancelled && written.size() < 0xffff) {
    const std::uint64_t cdStart = pos;
    for (const auto& w : written) {
      std::string c;
      wr32(c, 0x02014b50); wr16(c, (3 << 8) | 20); wr16(c, 20); wr16(c, 0x800); wr16(c, w.method); wr16(c, w.time); wr16(c, w.date);
      wr32(c, w.crc); wr32(c, static_cast<std::uint32_t>(w.csize)); wr32(c, static_cast<std::uint32_t>(w.usize));
      wr16(c, w.name.size()); wr16(c, 0); wr16(c, 0); wr16(c, 0); wr16(c, 0);
      wr32(c, (static_cast<std::uint32_t>((w.dir ? 040000u : 0100000u) | w.mode) << 16) | (w.dir ? 0x10u : 0u));
      wr32(c, static_cast<std::uint32_t>(w.offset));
      put(c + w.name);
    }
    std::string e;
    wr32(e, 0x06054b50); wr16(e, 0); wr16(e, 0); wr16(e, written.size()); wr16(e, written.size());
    wr32(e, static_cast<std::uint32_t>(pos - cdStart)); wr32(e, static_cast<std::uint32_t>(cdStart)); wr16(e, 0);
    put(e);
  } else if (!r.cancelled) {
    r.errors.push_back("too many entries for a ZIP archive without ZIP64");
  }
  out.close();
  if (!r.ok() || !out) {
    ::unlink(tmp.c_str());
    if (r.errors.empty() && !r.cancelled) r.errors.push_back("cannot write the archive");
    return r;
  }
  if (::link(tmp.c_str(), archivePath.c_str()) != 0) {  // link fails if the name appeared meanwhile: never overwrite
    r.errors.push_back("cannot create '" + archivePath + "': " + std::strerror(errno));
    ::unlink(tmp.c_str());
    return r;
  }
  ::unlink(tmp.c_str());
  return r;
}

}  // namespace screw::explorer
