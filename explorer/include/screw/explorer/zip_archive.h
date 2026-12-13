#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "screw/core/status.h"

namespace screw::explorer {

struct ZipEntry {
  std::string name;               ///< Path inside the archive, '/'-separated, directories end with '/'.
  bool isDirectory = false;
  std::uint64_t compressedSize = 0;
  std::uint64_t size = 0;
  std::int64_t modified = 0;      ///< Seconds since the epoch (DOS time interpreted as local time), 0 if invalid.
  std::uint16_t method = 0;       ///< 0 stored, 8 deflate.
  std::uint32_t crc32 = 0;
  bool encrypted = false;
  unsigned unixMode = 0;          ///< Permission bits if the archive stored them, else 0.
  std::uint64_t localHeaderOffset = 0;
};

/// A direct child of a folder inside an archive (folders are synthesised from the entry paths).
struct ZipChild {
  std::string name;
  std::string path;               ///< Full path inside the archive, directories end with '/'.
  bool isDirectory = false;
  std::uint64_t size = 0;
  std::int64_t modified = 0;
};

struct ZipProgress {
  std::uint64_t bytesDone = 0, bytesTotal = 0;
  std::uint64_t itemsDone = 0, itemsTotal = 0;
  std::string current;
};

/// Read-only ZIP access (stored and deflate entries; ZIP64, encryption and multi-disk archives are reported as unsupported).
/// Entry names are never trusted: extraction refuses absolute paths, ".." components and anything that would leave the destination.
class ZipArchive {
 public:
  /// Parses the central directory. Fails with a readable message if the file is not a supported ZIP archive.
  static core::Status open(const std::string& path, ZipArchive& out);

  const std::string& path() const noexcept { return path_; }
  const std::vector<ZipEntry>& entries() const noexcept { return entries_; }
  std::uint64_t totalSize() const noexcept;

  /// Direct children of `folder` ("" or "dir/sub/"), directories first by caller's choice of sorting.
  std::vector<ZipChild> list(const std::string& folder) const;
  const ZipEntry* find(const std::string& name) const;

  /// Extracts the named entries (a directory name extracts everything below it; empty list = everything) into `destinationDirectory`,
  /// keeping the relative paths. Existing files are never overwritten unless `overwrite` is true; they are counted in `skipped` and
  /// reported in `errors`. Every file is written to a temporary name, CRC-checked and renamed.
  struct ExtractResult {
    std::uint64_t filesDone = 0, skipped = 0;
    std::vector<std::string> errors;
    std::vector<std::string> created;  ///< Top-level paths produced.
    bool cancelled = false;
    bool ok() const noexcept { return errors.empty() && !cancelled; }
  };
  ExtractResult extract(const std::vector<std::string>& names, const std::string& destinationDirectory, bool overwrite,
                        const std::atomic<bool>* cancel = nullptr, const std::function<void(const ZipProgress&)>& progress = {}) const;

  /// Reads one entry fully into memory, at most `maxBytes` (for previews). Returns false with a message in `error` on failure.
  bool readEntry(const std::string& name, std::size_t maxBytes, std::string& out, std::string& error) const;

 private:
  std::string path_;
  std::vector<ZipEntry> entries_;
};

/// Creates a ZIP archive (deflate) from files and folders (recursively, symbolic links are skipped, not followed). Written to a temporary
/// file and renamed, never overwriting `archivePath`.
struct ZipCreateResult {
  std::uint64_t files = 0;
  std::vector<std::string> errors;
  bool cancelled = false;
  bool ok() const noexcept { return errors.empty() && !cancelled; }
};
ZipCreateResult createZip(const std::vector<std::string>& sources, const std::string& archivePath, const std::atomic<bool>* cancel = nullptr,
                          const std::function<void(const ZipProgress&)>& progress = {});

}  // namespace screw::explorer
