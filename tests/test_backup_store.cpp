#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>

#include "screw/core/backup_store.h"
#include "screw/core/file_utils.h"
#include "screw/core/sha256.h"
#include "test_framework.h"

using namespace screw::core;
namespace fs = std::filesystem;

namespace {

fs::path makeTempDir() {
  const auto dir = fs::temp_directory_path() / ("screw-test-backup-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

void write(const fs::path& p, const std::string& text) {
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out << text;
}

std::string read(const fs::path& p) { return readTextFile(p.string()).value_or("<unreadable>"); }

}  // namespace

SCREW_TEST(backupStore_isValidId_acceptsOnlyGeneratedForm) {
  CHECK(BackupStore::isValidId("20261125T072200Z-0123abcd"));
  CHECK(!BackupStore::isValidId(""));
  CHECK(!BackupStore::isValidId("../../etc/passwd"));
  CHECK(!BackupStore::isValidId("20261125T072200Z-0123ABCD"));    // upper-case hex
  CHECK(!BackupStore::isValidId("20261125T072200Z-0123abc"));     // too short
  CHECK(!BackupStore::isValidId("20261125T072200Z-0123abcd/.."));  // trailing junk
  CHECK(!BackupStore::isValidId("20261125 072200Z-0123abcd"));
  CHECK(!BackupStore::isValidId("2026112ST072200Z-0123abcd"));
}

SCREW_TEST(backupStore_backupRecordsRealMetadataAndContent) {
  const fs::path dir = makeTempDir();
  const fs::path file = dir / "fstab";
  write(file, "UUID=1234 / ext4 defaults 0 1\n");
  CHECK(::chmod(file.c_str(), 0640) == 0);
  CHECK(::chown(file.c_str(), 1111, 2222) == 0);

  BackupStore store((dir / "store").string());
  BackupRecord rec;
  const Status s = store.backupFile(file.string(), "before edit", rec);
  CHECK(s.isOk());
  CHECK(BackupStore::isValidId(rec.id));
  CHECK_EQ(rec.originalPath, file.string());
  CHECK_EQ(rec.mode, 0640U);
  CHECK_EQ(rec.uid, 1111U);
  CHECK_EQ(rec.gid, 2222U);
  CHECK_EQ(rec.sizeBytes, static_cast<std::uint64_t>(30));
  CHECK_EQ(rec.sha256, sha256Hex("UUID=1234 / ext4 defaults 0 1\n"));
  CHECK_EQ(rec.reason, std::string("before edit"));

  // The store itself is private.
  struct stat st {};
  CHECK(::stat((dir / "store").c_str(), &st) == 0);
  CHECK_EQ(static_cast<unsigned>(st.st_mode) & 0777U, 0700U);
  CHECK(::stat((dir / "store" / (rec.id + ".data")).c_str(), &st) == 0);
  CHECK_EQ(static_cast<unsigned>(st.st_mode) & 0777U, 0600U);
  CHECK_EQ(read(dir / "store" / (rec.id + ".data")), std::string("UUID=1234 / ext4 defaults 0 1\n"));

  BackupRecord found;
  CHECK(store.find(rec.id, found).isOk());
  CHECK_EQ(found.sha256, rec.sha256);
  CHECK_EQ(found.originalPath, rec.originalPath);
  fs::remove_all(dir);
}

SCREW_TEST(backupStore_restoreBringsBackOldContentModeAndOwner) {
  const fs::path dir = makeTempDir();
  const fs::path file = dir / "sshd_config";
  write(file, "PermitRootLogin no\n");
  CHECK(::chmod(file.c_str(), 0600) == 0);
  CHECK(::chown(file.c_str(), 33, 44) == 0);

  BackupStore store((dir / "store").string());
  BackupRecord rec;
  CHECK(store.backupFile(file.string(), "before edit", rec).isOk());

  write(file, "PermitRootLogin yes  # oops\n");  // the "bad edit"
  CHECK(::chmod(file.c_str(), 0666) == 0);
  CHECK(::chown(file.c_str(), 0, 0) == 0);

  RestoreResult result;
  CHECK(store.restore(rec.id, {}, result).isOk());
  CHECK_EQ(read(file), std::string("PermitRootLogin no\n"));
  struct stat st {};
  CHECK(::stat(file.c_str(), &st) == 0);
  CHECK_EQ(static_cast<unsigned>(st.st_mode) & 07777U, 0600U);
  CHECK_EQ(st.st_uid, 33U);
  CHECK_EQ(st.st_gid, 44U);
  CHECK_EQ(result.restoredTo, file.string());

  // The bad version was saved first, so the restore itself can be undone.
  CHECK(result.preRestoreBackupId.has_value());
  if (result.preRestoreBackupId) {
    BackupRecord pre;
    CHECK(store.find(*result.preRestoreBackupId, pre).isOk());
    CHECK_EQ(pre.sha256, sha256Hex("PermitRootLogin yes  # oops\n"));
    CHECK_EQ(pre.mode, 0666U);
    RestoreResult undo;
    CHECK(store.restore(pre.id, {}, undo).isOk());
    CHECK_EQ(read(file), std::string("PermitRootLogin yes  # oops\n"));
  }
  fs::remove_all(dir);
}

SCREW_TEST(backupStore_restoreOptionsOverrideTargetAndSkipPreBackup) {
  const fs::path dir = makeTempDir();
  write(dir / "a", "AAA");
  BackupStore store((dir / "store").string());
  BackupRecord rec;
  CHECK(store.backupFile((dir / "a").string(), "t", rec).isOk());

  RestoreOptions options;
  options.targetOverride = (dir / "elsewhere").string();
  RestoreResult result;
  CHECK(store.restore(rec.id, options, result).isOk());  // target does not exist yet
  CHECK_EQ(read(dir / "elsewhere"), std::string("AAA"));
  CHECK(!result.preRestoreBackupId.has_value());

  write(dir / "elsewhere", "changed");
  options.backupCurrent = false;
  CHECK(store.restore(rec.id, options, result).isOk());
  CHECK(!result.preRestoreBackupId.has_value());

  std::vector<BackupRecord> all;
  CHECK(store.list(all).isOk());
  CHECK_EQ(all.size(), static_cast<std::size_t>(1));  // no pre-restore backup was created

  options.targetOverride = "relative/path";
  CHECK(!store.restore(rec.id, options, result).isOk());
  fs::remove_all(dir);
}

SCREW_TEST(backupStore_detectsTamperedAndTruncatedBackups) {
  const fs::path dir = makeTempDir();
  write(dir / "f", "original content");
  BackupStore store((dir / "store").string());
  BackupRecord rec;
  CHECK(store.backupFile((dir / "f").string(), "t", rec).isOk());
  write(dir / "f", "live version");

  const fs::path data = dir / "store" / (rec.id + ".data");
  write(data, "ORIGINAL content");  // same size, different bytes
  RestoreResult result;
  Status s = store.restore(rec.id, {}, result);
  CHECK(!s.isOk());
  CHECK(s.message().find("checksum") != std::string::npos);
  CHECK_EQ(read(dir / "f"), std::string("live version"));  // untouched

  write(data, "short");
  s = store.restore(rec.id, {}, result);
  CHECK(!s.isOk());
  CHECK(s.message().find("size") != std::string::npos);

  fs::remove(data);
  CHECK(!store.restore(rec.id, {}, result).isOk());
  CHECK_EQ(read(dir / "f"), std::string("live version"));
  fs::remove_all(dir);
}

SCREW_TEST(backupStore_refusesNonRegularAndOversizedSources) {
  const fs::path dir = makeTempDir();
  write(dir / "real", "x");
  fs::create_symlink(dir / "real", dir / "link");
  fs::create_directory(dir / "adir");
  write(dir / "big", std::string(2000, 'b'));

  BackupStore store((dir / "store").string(), /*maxFileBytes=*/1000);
  BackupRecord rec;
  const Status viaLink = store.backupFile((dir / "link").string(), "t", rec);
  CHECK(!viaLink.isOk());
  CHECK(viaLink.message().find("symbolic link") != std::string::npos);
  CHECK(!store.backupFile((dir / "adir").string(), "t", rec).isOk());
  CHECK(!store.backupFile((dir / "big").string(), "t", rec).isOk());
  CHECK(!store.backupFile((dir / "missing").string(), "t", rec).isOk());
  CHECK(!store.backupFile("relative/path", "t", rec).isOk());
  CHECK(!store.backupFile("/dev/null", "t", rec).isOk());

  std::vector<BackupRecord> all;
  CHECK(store.list(all).isOk());
  CHECK(all.empty());
  CHECK(fs::is_empty(dir / "store"));  // no data, temp or meta files left behind by the refusals
  fs::remove_all(dir);
}

SCREW_TEST(backupStore_restoreRefusesNonRegularTargets) {
  const fs::path dir = makeTempDir();
  write(dir / "f", "data");
  BackupStore store((dir / "store").string());
  BackupRecord rec;
  CHECK(store.backupFile((dir / "f").string(), "t", rec).isOk());

  write(dir / "secret", "do not overwrite");
  fs::remove(dir / "f");
  fs::create_symlink(dir / "secret", dir / "f");  // attacker swapped the file for a symlink
  RestoreResult result;
  CHECK(!store.restore(rec.id, {}, result).isOk());
  CHECK_EQ(read(dir / "secret"), std::string("do not overwrite"));

  fs::remove(dir / "f");
  fs::create_directory(dir / "f");
  CHECK(!store.restore(rec.id, {}, result).isOk());
  fs::remove_all(dir);
}

SCREW_TEST(backupStore_listsNewestFirstFiltersByPathAndRemoves) {
  const fs::path dir = makeTempDir();
  write(dir / "a", "1");
  write(dir / "b", "2");
  BackupStore store((dir / "store").string());
  std::vector<std::string> ids;
  for (int i = 0; i < 3; ++i) {
    BackupRecord rec;
    CHECK(store.backupFile((dir / (i == 1 ? "b" : "a")).string(), "t" + std::to_string(i), rec).isOk());
    ids.push_back(rec.id);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));  // ids sort by one-second timestamps
  }
  CHECK_EQ(std::set<std::string>(ids.begin(), ids.end()).size(), static_cast<std::size_t>(3));

  std::vector<BackupRecord> all;
  CHECK(store.list(all).isOk());
  CHECK_EQ(all.size(), static_cast<std::size_t>(3));
  if (all.size() == 3) {
    CHECK_EQ(all[0].id, ids[2]);
    CHECK_EQ(all[2].id, ids[0]);
  }

  std::vector<BackupRecord> forA;
  CHECK(store.listFor((dir / "a").string(), forA).isOk());
  CHECK_EQ(forA.size(), static_cast<std::size_t>(2));

  CHECK(store.remove(ids[1]).isOk());
  CHECK(!store.remove(ids[1]).isOk());
  CHECK(!store.remove("../../etc/passwd").isOk());
  CHECK(!fs::exists(dir / "store" / (ids[1] + ".data")));
  CHECK(store.list(all).isOk());
  CHECK_EQ(all.size(), static_cast<std::size_t>(2));
  fs::remove_all(dir);
}

SCREW_TEST(backupStore_survivesAwkwardPathsAndDamagedMetadata) {
  const fs::path dir = makeTempDir();
  const fs::path odd = dir / "we\"ird\nname \xE2\x82\xAC";
  write(odd, "content");
  BackupStore store((dir / "store").string());
  BackupRecord rec;
  CHECK(store.backupFile(odd.string(), "t", rec).isOk());
  BackupRecord found;
  CHECK(store.find(rec.id, found).isOk());
  CHECK_EQ(found.originalPath, odd.string());  // newline and quote survive the metadata round trip

  write(dir / "store" / "20260101T000000Z-deadbeef.meta", "not json");
  write(dir / "store" / "garbage.meta", "{}");
  write(dir / "store" / "unrelated.txt", "ignored");
  std::vector<BackupRecord> all;
  std::size_t skipped = 0;
  CHECK(store.list(all, &skipped).isOk());
  CHECK_EQ(all.size(), static_cast<std::size_t>(1));
  CHECK_EQ(skipped, static_cast<std::size_t>(2));

  // A meta file that claims a different id than its file name is rejected.
  const std::string text = read(dir / "store" / (rec.id + ".meta"));
  write(dir / "store" / "20260202T000000Z-cafebabe.meta", text);
  CHECK(!store.find("20260202T000000Z-cafebabe", found).isOk());

  BackupStore empty((dir / "never-created").string());
  CHECK(empty.list(all).isOk());
  CHECK(all.empty());
  CHECK(!fs::exists(dir / "never-created"));  // listing does not create the store
  fs::remove_all(dir);
}
