#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "screw/core/status.h"

namespace screw::explorer {

struct UsageOptions {
  std::string root;                  ///< Absolute path of a file or directory.
  bool crossMountPoints = false;     ///< Stay on the root's device unless true (like du -x).
  std::size_t topChildren = 20;      ///< How many largest direct children to report.
};

struct UsageEntry {
  std::string path;
  std::uint64_t allocatedBytes = 0;  ///< Blocks actually used on disk (st_blocks * 512).
  std::uint64_t apparentBytes = 0;   ///< Sum of st_size (what the files claim to hold).
};

struct UsageReport {
  UsageEntry total;
  std::vector<UsageEntry> children;  ///< Largest direct children first, at most topChildren.
  std::uint64_t fileCount = 0;
  std::uint64_t directoryCount = 0;
  std::uint64_t symlinkCount = 0;
  std::uint64_t hardLinkDuplicates = 0;  ///< Extra names of already-counted inodes (not added again).
  std::uint64_t unreadableDirectories = 0;
  std::uint64_t skippedMounts = 0;
  bool cancelled = false;
};

/// Measures disk usage below `options.root` like `du`: allocated size counts each inode once
/// (hard links are not double counted), symbolic links are counted as links and never followed,
/// and other mounted filesystems are skipped unless requested. Allocated and apparent sizes are
/// reported separately because sparse and compressed files make them differ (Btrfs especially).
/// Refuses /proc and /sys: their sizes are not real. Returns failure on invalid input.
core::Status measureUsage(const UsageOptions& options, const std::atomic<bool>& cancel, UsageReport& out);

}  // namespace screw::explorer
