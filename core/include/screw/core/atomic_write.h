#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "screw/core/status.h"

namespace screw::core {

/// Options for atomicWriteFile(). Unset fields keep the existing file's value, or use
/// 0644 and the caller's uid/gid for a new file.
struct AtomicWriteOptions {
  std::optional<unsigned> mode;  ///< Permission bits, 0..07777.
  std::optional<std::uint32_t> uid;
  std::optional<std::uint32_t> gid;
};

/// Replaces (or creates) the regular file `path` so that readers see either the complete old
/// content or the complete new content, never a partial write.
///
/// Method: write a temporary file in the same directory, apply mode/owner, fsync it, rename it
/// over the target, then fsync the directory. On any failure the target is untouched and the
/// temporary file is removed.
///
/// Refused (with an explanatory message): a target that is a symbolic link, directory, device
/// or other non-regular file; a target with more than one hard link (the rename would silently
/// detach it from the other names); a target on procfs/sysfs.
///
/// Not preserved: extended attributes, ACLs and SELinux labels of the old file.
/// Changing the owner needs privilege (root or CAP_CHOWN); without it the call fails rather
/// than leaving a file with the wrong owner.
Status atomicWriteFile(const std::string& path, std::string_view content,
                       const AtomicWriteOptions& options = {});

}  // namespace screw::core
