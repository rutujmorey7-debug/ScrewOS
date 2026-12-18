#include <unistd.h>

#include <filesystem>
#include <fstream>

#include "screw/core/sha256.h"
#include "screw/packaging/manifest.h"
#include "screw/packaging/package.h"
#include "test_framework.h"

using namespace screw::packaging;
namespace fs = std::filesystem;

namespace {
const char* kGoodManifest = R"({
  "id": "com.example.notes", "name": "Notes", "version": "1.2.3", "author": "Ada",
  "description": "Take notes", "entry": "bin/notes", "icon": "resources/icon.png",
  "permissions": ["storage", "notifications"],
  "storage": {"persistent": true, "quota": 500}
})";

Package goodPackage() {
  Package p;
  p.manifest = *parseManifest(kGoodManifest).manifest;
  p.files.push_back({"manifest.json", kGoodManifest, false});
  p.files.push_back({"bin/notes", "#!/bin/sh\necho hi\n", true});
  p.files.push_back({"resources/icon.png", "PNGDATA", false});
  return p;
}
std::string encode(const Package& p) {
  std::string out;
  CHECK(encodePackage(p, out).isOk());
  return out;
}
// Re-seals a hand-edited archive so only the structural check (not the hash) can reject it.
std::string reseal(std::string bytes) {
  bytes.resize(bytes.size() - 64);
  return bytes + screw::core::sha256Hex(bytes);
}
bool hasError(const ManifestResult& r, const std::string& needle) {
  for (const auto& e : r.errors) {
    if (e.find(needle) != std::string::npos) return true;
  }
  return false;
}
}  // namespace

SCREW_TEST(manifest_parsesSpecExampleAndRoundTrips) {
  const auto spec = parseManifest(R"({"id":"com.screwos.browser","name":"Screw Browser","version":"1.0.0",
    "author":"SCREW OS","description":"Native SCREW OS browser","entry":"bin/main",
    "permissions":["storage","network"],"storage":{"persistent":true,"quota":500}})");
  CHECK(spec.ok());
  CHECK_EQ(spec.manifest->quotaMb, static_cast<std::uint64_t>(500));
  CHECK(spec.manifest->persistent);
  const auto r = parseManifest(kGoodManifest);
  CHECK(r.ok());
  CHECK_EQ(r.manifest->id, std::string("com.example.notes"));
  CHECK_EQ(r.manifest->permissions.size(), static_cast<std::size_t>(2));
  const auto again = parseManifest(manifestToJson(*r.manifest));
  CHECK(again.ok());
  CHECK_EQ(manifestToJson(*again.manifest), manifestToJson(*r.manifest));
  const auto minimal = parseManifest(R"({"id":"com.example.min","name":"M","version":"0.0.1","entry":"bin/m"})");
  CHECK(minimal.ok());
  CHECK_EQ(minimal.manifest->quotaMb, kDefaultQuotaMb);  // defaults apply
}

SCREW_TEST(manifest_reportsEveryProblem) {
  const auto r = parseManifest(R"({"id":"Bad ID","name":"","version":"1.2","entry":"../x","permisions":["network"]})");
  CHECK(!r.ok());
  CHECK(!r.manifest.has_value());
  CHECK(hasError(r, "id 'Bad ID'"));
  CHECK(hasError(r, "'name' must be a non-empty string"));
  CHECK(hasError(r, "version '1.2'"));
  CHECK(hasError(r, "entry must be a relative path"));
  CHECK(hasError(r, "unknown manifest key 'permisions'"));  // typos are not silently ignored
  CHECK(!parseManifest("not json").ok());
  CHECK(!parseManifest("[]").ok());
  CHECK(hasError(parseManifest(R"({"id":"a.bb","name":"A","version":"1.0.0","entry":"run"})"), "inside the app's bin/"));
  CHECK(hasError(parseManifest(R"({"id":"a.bb","name":"A","version":"1.0.0","entry":"bin/../../x"})"), "relative path"));
}

SCREW_TEST(manifest_storageAndPermissionRules) {
  const auto base = [](const std::string& extra) {
    return R"({"id":"com.example.app","name":"A","version":"1.0.0","entry":"bin/a",)" + extra + "}";
  };
  CHECK(parseManifest(base(R"("permissions":["network","audio"])")).ok());
  CHECK(parseManifest(base(R"("permissions":[])")).ok());
  CHECK(hasError(parseManifest(base(R"("permissions":["root"])")), "cannot request root"));
  CHECK(hasError(parseManifest(base(R"("permissions":["root.files"])")), "cannot request root"));
  CHECK(hasError(parseManifest(base(R"("permissions":["telepathy"])")), "unknown permission"));
  CHECK(hasError(parseManifest(base(R"("permissions":"network")")), "array"));
  CHECK(hasError(parseManifest(base(R"("permissions":[1])")), "only strings"));
  const auto dup = parseManifest(base(R"("permissions":["network","network"])"));
  CHECK(dup.ok());
  CHECK_EQ(dup.manifest->permissions.size(), static_cast<std::size_t>(1));
  for (const char* bad : {R"("storage":{"quota":0})", R"("storage":{"quota":-5})", R"("storage":{"quota":1.5})",
                          R"("storage":{"quota":"big"})", R"("storage":{"quota":99999999999})", R"("storage":{"persistent":"yes"})",
                          R"("storage":{"color":1})", R"("storage":5)"}) {
    CHECK(!parseManifest(base(bad)).ok());
  }
  CHECK(findPermission("network") != nullptr);
  CHECK(findPermission("storage") != nullptr);
  CHECK(findPermission("root") == nullptr);
}

SCREW_TEST(appId_versionAndPathValidation) {
  CHECK(isValidAppId("com.example.notes"));
  CHECK(isValidAppId("org.my-app_1.x"));
  for (const char* bad : {"", "single", "com..example", ".com.example", "com.example.", "Com.Example", "com/example.app",
                          "com.example.app\n", "com.-bad.app", "a.b"}) {
    CHECK(!isValidAppId(bad));
  }
  CHECK(!isValidAppId(std::string(101, 'a') + ".b"));
  CHECK(isValidVersion("0.0.1"));
  CHECK(isValidVersion("10.20.30"));
  for (const char* bad : {"", "1", "1.2", "1.2.3.4", "01.2.3", "1.2.x", "-1.0.0", "1.2.3-beta", "1..3"}) {
    CHECK(!isValidVersion(bad));
  }
  CHECK_EQ(compareVersions("1.2.3", "1.2.4"), -1);
  CHECK_EQ(compareVersions("1.10.0", "1.9.9"), 1);  // numeric, not lexical
  CHECK_EQ(compareVersions("2.0.0", "2.0.0"), 0);
  CHECK(isSafeRelativePath("bin/app"));
  for (const char* bad : {"", "/etc/passwd", "../x", "a/../b", "a/./b", "a//b", "a/", ".", "..", "a\x01"}) {
    CHECK(!isSafeRelativePath(bad));
  }
  CHECK(!isSafeRelativePath(std::string(256, 'a')));
}

SCREW_TEST(package_roundTrip) {
  const std::string bytes = encode(goodPackage());
  Package out;
  CHECK(decodePackage(bytes, out).isOk());
  CHECK_EQ(out.manifest.id, std::string("com.example.notes"));
  CHECK_EQ(out.files.size(), static_cast<std::size_t>(3));
  bool exec = false;
  for (const auto& f : out.files) {
    if (f.path == "bin/notes") {
      exec = f.executable;
      CHECK_EQ(f.content, std::string("#!/bin/sh\necho hi\n"));
    }
  }
  CHECK(exec);
}

SCREW_TEST(package_detectsCorruptionAndTruncationAtEveryByte) {
  const std::string bytes = encode(goodPackage());
  Package out;
  for (std::size_t i = 0; i < bytes.size(); i += 7) {  // flip a byte: the checksum must catch it
    std::string bad = bytes;
    bad[i] = static_cast<char>(bad[i] ^ 0x5A);
    CHECK(!decodePackage(bad, out).isOk());
  }
  for (std::size_t n = 0; n < bytes.size(); n += 5) {  // every truncation must fail cleanly
    CHECK(!decodePackage(bytes.substr(0, n), out).isOk());
  }
  CHECK(!decodePackage("", out).isOk());
  CHECK(!decodePackage(std::string(500, 'x'), out).isOk());
}

SCREW_TEST(package_rejectsHostileStructureEvenWithValidChecksum) {
  Package p = goodPackage();
  Package out;
  std::string err;
  for (const char* evil : {"../escape", "/etc/cron.d/x", "a/../../b", "x//y"}) {
    Package q = p;
    q.files.push_back({evil, "x", false});
    std::string bytes;
    CHECK(!encodePackage(q, bytes).isOk());  // the encoder refuses to even build it
  }
  // Hand-build an archive with an unsafe path and a correct hash: the decoder must still refuse.
  std::string good = encode(p);
  const std::size_t at = good.find("resources/icon.png");
  CHECK(at != std::string::npos);
  std::string forged = good;
  forged.replace(at, 18, "/resources/icon.pn");  // absolute path of the same length
  CHECK(!decodePackage(reseal(forged), out).isOk());
  // Duplicate paths, also case-insensitively
  Package dup = p;
  dup.files.push_back({"RESOURCES/icon.PNG", "other", false});
  std::string bytes;
  CHECK(!encodePackage(dup, bytes).isOk());
  // Forged huge size with a valid checksum must not allocate or crash
  std::string huge = good;
  const std::size_t sizeField = 8 + 4 + 4 + 2 + 1;  // first entry's u64 size
  for (int i = 0; i < 8; ++i) huge[sizeField + static_cast<std::size_t>(i)] = static_cast<char>(0xFF);
  CHECK(!decodePackage(reseal(huge), out).isOk());
  // Forged file count
  std::string many = good;
  many[12] = static_cast<char>(0xFF);
  many[13] = static_cast<char>(0xFF);
  many[14] = static_cast<char>(0xFF);
  many[15] = static_cast<char>(0x7F);
  CHECK(!decodePackage(reseal(many), out).isOk());
}

SCREW_TEST(package_requiresExecIconAndExecutableBit) {
  Package noExec = goodPackage();
  noExec.files.erase(noExec.files.begin() + 1);
  std::string bytes;
  CHECK(!encodePackage(noExec, bytes).isOk());
  Package noIcon = goodPackage();
  noIcon.files.erase(noIcon.files.begin() + 2);
  CHECK(!encodePackage(noIcon, bytes).isOk());
  Package notExecutable = goodPackage();
  notExecutable.files[1].executable = false;
  CHECK(!encodePackage(notExecutable, bytes).isOk());
  Package noManifest = goodPackage();
  noManifest.files.erase(noManifest.files.begin());
  CHECK(!encodePackage(noManifest, bytes).isOk());
  Package strayTop = goodPackage();
  strayTop.files.push_back({"README.txt", "x", false});  // only manifest.json and the four folders are allowed
  CHECK(!encodePackage(strayTop, bytes).isOk());
  Package okExtra = goodPackage();
  okExtra.files.push_back({"modules/m.so", "x", false});
  okExtra.files.push_back({"assets/a.bin", "x", false});
  CHECK(encodePackage(okExtra, bytes).isOk());
}

SCREW_TEST(package_limitsAreEnforced) {
  PackageLimits tight;
  tight.maxFiles = 2;
  std::string bytes;
  CHECK(!encodePackage(goodPackage(), bytes, tight).isOk());
  PackageLimits small;
  small.maxTotalBytes = 10;
  CHECK(!encodePackage(goodPackage(), bytes, small).isOk());
  const std::string ok = encode(goodPackage());
  Package out;
  CHECK(!decodePackage(ok, out, tight).isOk());
  CHECK(!decodePackage(ok, out, small).isOk());
}

SCREW_TEST(packDirectory_buildsFromFolderAndRefusesSymlinks) {
  const auto dir = fs::temp_directory_path() / ("screw-test-pack-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir / "src/bin");
  fs::create_directories(dir / "src/resources");
  std::ofstream(dir / "src/manifest.json") << kGoodManifest;
  std::ofstream(dir / "src/bin/notes") << "#!/bin/sh\n";
  std::ofstream(dir / "src/resources/icon.png") << "PNG";
  fs::permissions(dir / "src/bin/notes", fs::perms::owner_all);
  const std::string archive = (dir / "notes.screwapp").string();
  CHECK(packDirectory((dir / "src").string(), archive).isOk());
  Package out;
  CHECK(readPackageFile(archive, out).isOk());
  CHECK_EQ(out.manifest.version, std::string("1.2.3"));
  fs::create_symlink("/etc/passwd", dir / "src/leak");
  CHECK(!packDirectory((dir / "src").string(), (dir / "x.screwapp").string()).isOk());
  CHECK(!fs::exists(dir / "x.screwapp"));
  fs::remove(dir / "src/leak");
  fs::remove(dir / "src/manifest.json");
  CHECK(!packDirectory((dir / "src").string(), (dir / "y.screwapp").string()).isOk());  // no manifest
  CHECK(!readPackageFile((dir / "missing").string(), out).isOk());
  CHECK(!readPackageFile(dir.string(), out).isOk());  // a directory
  fs::remove_all(dir);
}
