#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace screw::explorer {

/// What to do when the destination already exists.
enum class ConflictPolicy {
  Fail,       ///< Refuse before changing anything (top-level conflicts are checked up front).
  Skip,       ///< Leave the existing item alone and count it as skipped.
  Overwrite,  ///< Replace existing files atomically; directories are merged. A file never replaces a
              ///< directory or vice versa.
  KeepBoth    ///< Write to "name (copy).ext", "name (copy 2).ext", ...
};

struct Progress {
  std::uint64_t bytesDone = 0;
  std::uint64_t bytesTotal = 0;
  std::uint64_t itemsDone = 0;
  std::uint64_t itemsTotal = 0;
  std::string current;  ///< Path being processed.
};

struct OperationOptions {
  ConflictPolicy conflict = ConflictPolicy::Fail;
  /// Optional; polled between chunks and entries. Cancelling leaves completed items in place
  /// (there is no rollback) but never leaves a half-written file behind.
  const std::atomic<bool>* cancel = nullptr;
  /// Optional; called from the calling thread at least once per MiB copied and once per item.
  std::function<void(const Progress&)> progress;
  /// Trash location override (used by tests). Empty = $XDG_DATA_HOME/Trash or ~/.local/share/Trash.
  std::string trashRoot;
};

struct OperationResult {
  bool cancelled = false;
  std::uint64_t itemsDone = 0;     ///< Items fully processed (files, links, directories).
  std::uint64_t itemsSkipped = 0;  ///< Left alone because of ConflictPolicy::Skip.
  std::vector<std::string> errors; ///< Human-readable; empty on full success.
  std::vector<std::string> created;///< Top-level destination paths that were produced.
  bool ok() const noexcept { return errors.empty() && !cancelled; }
};

/// Copies files, directories (recursively) and symbolic links (as links, never followed) into
/// `destinationDirectory`. File contents are written to a temporary name and renamed into place,
/// so a failure or cancellation never leaves a partial file under the final name. File modes and
/// modification times are kept; setuid/setgid bits are dropped; ownership, ACLs, xattrs and hard
/// link relationships are NOT preserved. Devices, FIFOs and sockets are reported as errors.
/// Refuses: "/" or kernel filesystems as source or destination, copying a directory into itself.
OperationResult copyItems(const std::vector<std::string>& sources, const std::string& destinationDirectory,
                          const OperationOptions& options = {});

/// Moves items. Within one filesystem this is an atomic rename; across filesystems it copies,
/// and removes the source only if the whole copy succeeded (nothing skipped, no errors).
/// Refuses the same things as copyItems, and system-level directories and the home directory
/// as sources.
OperationResult moveItems(const std::vector<std::string>& sources, const std::string& destinationDirectory,
                          const OperationOptions& options = {});

/// Renames within the same directory. `newName` must be a plain name (no '/', not "." or "..").
/// Never overwrites: fails if the name is taken.
OperationResult renameItem(const std::string& path, const std::string& newName);

/// Creates one directory named `name` inside `parent`. Fails if it exists.
OperationResult makeDirectory(const std::string& parent, const std::string& name);

/// Creates one empty regular file named `name` inside `parent` (mode 0666 & ~umask, O_EXCL). Fails if the name exists.
OperationResult makeFile(const std::string& parent, const std::string& name);

/// Moves items to the freedesktop.org trash (files/ + info/*.trashinfo), so they can be restored.
/// Only items on the trash's own filesystem can be trashed; others are reported as errors and
/// are NOT deleted. Same protection rules as moveItems.
OperationResult trashItems(const std::vector<std::string>& paths, const OperationOptions& options = {});

/// Deletes permanently and recursively, without following symbolic links and without crossing
/// into other filesystems. Refuses "/", kernel filesystems, the home directory and its parents,
/// and top-level directories such as /usr, /home or /etc. This cannot be undone.
OperationResult deletePermanently(const std::vector<std::string>& paths, const OperationOptions& options = {});

/// Reason a path may not be modified/removed (empty if allowed). Exposed for the UI so it can
/// disable commands instead of failing.
std::string protectionReason(const std::string& path);

/// Lets another subsystem add its own protected paths (e.g. ScrewAppFS). The callback receives a
/// normalized absolute path and returns a reason, or "" to allow. Set once at start-up, before any
/// operation runs; it is not synchronised. Pass an empty function to remove it.
void setExtraProtection(std::function<std::string(const std::string&)> callback);

}  // namespace screw::explorer
