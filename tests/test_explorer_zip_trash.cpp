// Recycle Bin management (list / restore / delete / empty), ZIP reading, extraction safety and creation, makeFile.
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "screw/explorer/file_operations.h"
#include "screw/explorer/trash_bin.h"
#include "screw/explorer/zip_archive.h"
#include "test_framework.h"

using namespace screw::explorer;
namespace fs = std::filesystem;

namespace {
fs::path tempDir(const char* tag) {
  const auto d = fs::temp_directory_path() / (std::string("screw-test-zt-") + tag + "-" + std::to_string(::getpid()));
  fs::remove_all(d);
  fs::create_directories(d);
  return d;
}
void write(const fs::path& p, const std::string& c) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << c;
}
std::string read(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}
void le16(std::string& o, unsigned v) { o.push_back(char(v & 255)); o.push_back(char((v >> 8) & 255)); }
void le32(std::string& o, unsigned v) { le16(o, v & 0xffff); le16(o, v >> 16); }
// Hand-built single-entry stored ZIP with an arbitrary (possibly hostile) name, independent of createZip().
std::string storedZip(const std::string& name, const std::string& data) {
  const unsigned crc = static_cast<unsigned>(crc32(0L, reinterpret_cast<const Bytef*>(data.data()), static_cast<uInt>(data.size())));
  std::string z;
  le32(z, 0x04034b50); le16(z, 20); le16(z, 0); le16(z, 0); le16(z, 0); le16(z, (1 << 5) | 1);
  le32(z, crc); le32(z, static_cast<unsigned>(data.size())); le32(z, static_cast<unsigned>(data.size()));
  le16(z, static_cast<unsigned>(name.size())); le16(z, 0);
  z += name + data;
  const unsigned cd = static_cast<unsigned>(z.size());
  le32(z, 0x02014b50); le16(z, 20); le16(z, 20); le16(z, 0); le16(z, 0); le16(z, 0); le16(z, (1 << 5) | 1);
  le32(z, crc); le32(z, static_cast<unsigned>(data.size())); le32(z, static_cast<unsigned>(data.size()));
  le16(z, static_cast<unsigned>(name.size())); le16(z, 0); le16(z, 0); le16(z, 0); le16(z, 0); le32(z, 0); le32(z, 0);
  z += name;
  const unsigned cdSize = static_cast<unsigned>(z.size()) - cd;
  le32(z, 0x06054b50); le16(z, 0); le16(z, 0); le16(z, 1); le16(z, 1); le32(z, cdSize); le32(z, cd); le16(z, 0);
  return z;
}
}  // namespace

SCREW_TEST(trash_list_restore_delete_empty) {
  const auto d = tempDir("trash");
  const std::string trash = (d / "Trash").string();
  write(d / "docs/a.txt", "alpha");
  write(d / "docs/dir/b.txt", "bravo");
  OperationOptions o;
  o.trashRoot = trash;
  CHECK(trashItems({(d / "docs/a.txt").string(), (d / "docs/dir").string()}, o).ok());
  CHECK(!fs::exists(d / "docs/a.txt"));
  auto list = listTrash(trash);
  CHECK(list.size() == 2);
  const TrashEntry* a = nullptr;
  const TrashEntry* dir = nullptr;
  for (const auto& e : list) {
    if (e.originalName == "a.txt") a = &e;
    if (e.originalName == "dir") dir = &e;
  }
  CHECK(a != nullptr && dir != nullptr);
  CHECK(a->originalPath == (d / "docs/a.txt").string());
  CHECK(a->sizeBytes == 5 && !a->isDirectory && dir->isDirectory);
  CHECK(a->deletedAt > 1600000000);
  // Restore refuses to overwrite.
  write(d / "docs/a.txt", "newer");
  auto r = restoreFromTrash({*a}, ConflictPolicy::Fail, trash);
  CHECK(!r.ok());
  CHECK(read(d / "docs/a.txt") == "newer");
  r = restoreFromTrash({*a}, ConflictPolicy::KeepBoth, trash);
  CHECK(r.ok() && fs::exists(d / "docs/a (copy).txt") && read(d / "docs/a (copy).txt") == "alpha");
  r = restoreFromTrash({*dir}, ConflictPolicy::Fail, trash);
  CHECK(r.ok() && read(d / "docs/dir/b.txt") == "bravo");
  CHECK(listTrash(trash).empty());
  // Missing parent is re-created.
  write(d / "x/y/z.txt", "z");
  CHECK(trashItems({(d / "x/y/z.txt").string()}, o).ok());
  fs::remove_all(d / "x");
  list = listTrash(trash);
  CHECK(list.size() == 1);
  CHECK(restoreFromTrash(list, ConflictPolicy::Fail, trash).ok() && read(d / "x/y/z.txt") == "z");
  // Delete and empty.
  write(d / "k1", "1");
  write(d / "k2/inner", "2");
  CHECK(trashItems({(d / "k1").string(), (d / "k2").string()}, o).ok());
  list = listTrash(trash);
  CHECK(list.size() == 2);
  CHECK(deleteFromTrash({list[0]}, trash).ok());
  CHECK(listTrash(trash).size() == 1);
  CHECK(emptyTrash(trash).ok());
  CHECK(listTrash(trash).empty());
  CHECK(fs::is_empty(d / "Trash/files") && fs::is_empty(d / "Trash/info"));
  // A forged entry must not delete outside the trash.
  write(d / "victim", "keep");
  TrashEntry bad;
  bad.storedName = "../victim";
  CHECK(!deleteFromTrash({bad}, trash).ok());
  CHECK(fs::exists(d / "victim"));
  fs::remove_all(d);
}

SCREW_TEST(zip_create_list_extract_roundtrip) {
  const auto d = tempDir("zip");
  write(d / "src/top.txt", std::string(100000, 'a') + "end");
  write(d / "src/sub/inner.bin", std::string("\x00\x01\x02 binary \xff", 13));
  fs::create_directories(d / "src/emptydir");
  fs::create_symlink("top.txt", d / "src/link");
  write(d / "single.txt", "single file");
  const std::string zip = (d / "out.zip").string();
  auto c = createZip({(d / "src").string(), (d / "single.txt").string()}, zip);
  CHECK(c.ok());
  CHECK(!createZip({(d / "single.txt").string()}, zip).ok());  // never overwrites
  ZipArchive a;
  const auto st = ZipArchive::open(zip, a);
  CHECK(st.isOk());
  auto root = a.list("");
  CHECK(root.size() == 2);  // src/ and single.txt
  auto src = a.list("src/");
  bool hasTop = false, hasSub = false, hasEmpty = false, hasLink = false;
  for (const auto& k : src) {
    hasTop |= k.name == "top.txt" && !k.isDirectory && k.size == 100003;
    hasSub |= k.name == "sub" && k.isDirectory;
    hasEmpty |= k.name == "emptydir" && k.isDirectory;
    hasLink |= k.name == "link";
  }
  CHECK(hasTop && hasSub && hasEmpty && !hasLink);
  const ZipEntry* top = a.find("src/top.txt");
  CHECK(top != nullptr && top->method == 8 && top->compressedSize < 2000);
  std::string text, err;
  CHECK(a.readEntry("src/top.txt", 10, text, err));
  CHECK(text == std::string(10, 'a'));
  const auto x = a.extract({}, (d / "out").string(), false);
  CHECK(x.ok());
  CHECK(read(d / "out/src/top.txt") == std::string(100000, 'a') + "end");
  CHECK(read(d / "out/single.txt") == "single file");
  CHECK(fs::is_directory(d / "out/src/emptydir"));
  CHECK(read(d / "out/src/sub/inner.bin") == std::string("\x00\x01\x02 binary \xff", 13));
  // A second extraction does not overwrite.
  write(d / "out/single.txt", "mine");
  const auto x2 = a.extract({"single.txt"}, (d / "out").string(), false);
  CHECK(!x2.ok() && x2.skipped == 1 && read(d / "out/single.txt") == "mine");
  const auto x3 = a.extract({"single.txt"}, (d / "out").string(), true);
  CHECK(x3.ok() && read(d / "out/single.txt") == "single file");
  // Partial extraction of one folder.
  const auto x4 = a.extract({"src/sub/"}, (d / "part").string(), false);
  CHECK(x4.ok() && fs::exists(d / "part/src/sub/inner.bin") && !fs::exists(d / "part/src/top.txt"));
  // The archive is also valid for an independent reader.
  if (std::system("command -v python3 >/dev/null 2>&1") == 0) {
    const std::string cmd = "python3 -c \"import zipfile,sys; z=zipfile.ZipFile(sys.argv[1]); assert z.testzip() is None; assert 'src/top.txt' in z.namelist()\" '" + zip + "'";
    CHECK(std::system(cmd.c_str()) == 0);
  }
  fs::remove_all(d);
}

SCREW_TEST(zip_extraction_refuses_unsafe_paths_and_bad_data) {
  const auto d = tempDir("zipbad");
  for (const char* evil : {"../escape.txt", "/abs.txt", "a/../../escape.txt", "a\\b.txt"}) {
    write(d / "evil.zip", storedZip(evil, "pwned"));
    ZipArchive a;
    CHECK(ZipArchive::open((d / "evil.zip").string(), a).isOk());
    const auto r = a.extract({}, (d / "dest").string(), true);
    CHECK(!r.ok());
    CHECK(!fs::exists(d / "escape.txt"));
    CHECK(!fs::exists("/abs.txt"));
  }
  // Corrupt data: CRC mismatch is detected and no file is left behind.
  std::string z = storedZip("good.txt", "hello world");
  z[30 + 8] ^= 0x55;  // flip a data byte
  write(d / "crc.zip", z);
  ZipArchive a;
  CHECK(ZipArchive::open((d / "crc.zip").string(), a).isOk());
  const auto r = a.extract({}, (d / "dest2").string(), false);
  CHECK(!r.ok());
  CHECK(!fs::exists(d / "dest2/good.txt") && !fs::exists(d / "dest2/good.txt.screw-part"));
  // Not a zip / truncated.
  write(d / "no.zip", "this is not a zip file at all, just text padding.........");
  ZipArchive b;
  CHECK(!ZipArchive::open((d / "no.zip").string(), b).isOk());
  write(d / "cut.zip", storedZip("x", "y").substr(0, 40));
  CHECK(!ZipArchive::open((d / "cut.zip").string(), b).isOk());
  // Extraction does not write through a symlink inside the destination.
  fs::create_directories(d / "dest3");
  fs::create_directory_symlink(d / "outside", d / "dest3/link");
  fs::create_directories(d / "outside");
  write(d / "link.zip", storedZip("link/file.txt", "x"));
  ZipArchive c;
  CHECK(ZipArchive::open((d / "link.zip").string(), c).isOk());
  CHECK(!c.extract({}, (d / "dest3").string(), true).ok());
  CHECK(!fs::exists(d / "outside/file.txt"));
  fs::remove_all(d);
}

SCREW_TEST(zip_extraction_can_be_cancelled) {
  const auto d = tempDir("zipcancel");
  write(d / "src/a", std::string(2000000, 'x'));
  CHECK(createZip({(d / "src").string()}, (d / "c.zip").string()).ok());
  ZipArchive a;
  CHECK(ZipArchive::open((d / "c.zip").string(), a).isOk());
  std::atomic<bool> cancel{true};
  const auto r = a.extract({}, (d / "o").string(), false, &cancel);
  CHECK(r.cancelled);
  CHECK(!fs::exists(d / "o/src/a"));
  fs::remove_all(d);
}

SCREW_TEST(makeFile_createsEmptyFileAndNeverOverwrites) {
  const auto d = tempDir("mkfile");
  auto r = makeFile(d.string(), "new.txt");
  CHECK(r.ok() && fs::exists(d / "new.txt") && fs::file_size(d / "new.txt") == 0);
  write(d / "keep.txt", "data");
  CHECK(!makeFile(d.string(), "keep.txt").ok());
  CHECK(read(d / "keep.txt") == "data");
  CHECK(!makeFile(d.string(), "a/b").ok());
  CHECK(!makeFile(d.string(), "..").ok());
  CHECK(!makeFile("relative", "x").ok());
  fs::remove_all(d);
}
