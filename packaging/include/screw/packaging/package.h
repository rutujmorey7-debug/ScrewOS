#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "screw/core/status.h"
#include "screw/packaging/manifest.h"

namespace screw::packaging {

/// Limits applied when encoding and, more importantly, when decoding untrusted archives.
struct ArchiveLimits {
  std::size_t maxFiles = 5000;
  std::uint64_t maxTotalBytes = 64ULL * 1024 * 1024;
  std::uint64_t maxFileBytes = 32ULL * 1024 * 1024;
};

struct ArchiveFile {
  std::string path;  ///< Relative, validated with isSafeRelativePath().
  std::string content;
  bool executable = false;
};
using PackageFile = ArchiveFile;

/// Generic SCREW archive container (little-endian):
///   magic(8) | u32 format=1 | u32 fileCount |
///   per file: u16 pathLen | u8 flags(bit0 = executable) | u64 size | path | content |
///   64 ASCII hex characters: SHA-256 of every preceding byte.
/// Plain data only: no symlinks, devices, ownership or timestamps, so extraction cannot create
/// anything but regular files below the destination. The hash detects corruption and accidental
/// edits; it is NOT a signature and proves nothing about who made the archive.
/// Decoding bounds-checks every length against the remaining bytes before allocating.
core::Status encodeArchive(const std::vector<ArchiveFile>& files, const char (&magic)[9], std::string& out,
                           const ArchiveLimits& limits = {});
core::Status decodeArchive(const std::string& bytes, const char (&magic)[9], std::vector<ArchiveFile>& out,
                           const ArchiveLimits& limits = {});

/// An app package (".screwapp": archive magic "SCREWPKG") held in memory and fully validated:
/// valid manifest.json, entry file present and executable, icon present, and only the allowed
/// top-level layout: manifest.json plus bin/, resources/, modules/ and assets/.
struct Package {
  Manifest manifest;
  std::vector<ArchiveFile> files;  ///< Includes manifest.json.
};

using PackageLimits = ArchiveLimits;

core::Status encodePackage(const Package& package, std::string& out, const PackageLimits& limits = {});
core::Status decodePackage(const std::string& bytes, Package& out, const PackageLimits& limits = {});
core::Status readPackageFile(const std::string& archivePath, Package& out, const PackageLimits& limits = {});
/// Builds a package from a folder with manifest.json (symbolic links are refused).
core::Status packDirectory(const std::string& directory, const std::string& archivePath,
                           const PackageLimits& limits = {});

/// Validates a file list as a package (used by encode/decode). Fills `manifest`.
core::Status validatePackageFiles(const std::vector<ArchiveFile>& files, Manifest& manifest, const PackageLimits& limits);

}  // namespace screw::packaging
