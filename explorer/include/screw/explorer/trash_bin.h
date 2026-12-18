#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "screw/explorer/file_operations.h"

namespace screw::explorer {

/// One item in the freedesktop.org trash (what trashItems() writes): files/<storedName> + info/<storedName>.trashinfo.
struct TrashEntry {
  std::string storedName;      ///< Name inside files/ (may differ from the original name when it was made unique).
  std::string storedPath;      ///< Absolute path inside files/.
  std::string infoPath;        ///< Absolute path of the .trashinfo file.
  std::string originalPath;    ///< Where it was deleted from (decoded, absolute).
  std::string originalName;    ///< Last component of originalPath.
  std::int64_t deletedAt = 0;  ///< Seconds since the epoch (the info file stores local time), 0 if unknown.
  std::uint64_t sizeBytes = 0; ///< Size of a file; 0 for directories (see isDirectory).
  bool isDirectory = false;
};

/// Default trash location: $XDG_DATA_HOME/Trash or ~/.local/share/Trash.
std::string defaultTrashDirectory();

/// Lists the trash, newest first. Items whose .trashinfo is missing or unreadable are still listed (original location unknown,
/// restoring them is refused). `trashRoot` empty = default location. A missing trash is simply empty.
std::vector<TrashEntry> listTrash(const std::string& trashRoot = {});

/// Moves entries back to where they came from. Never overwrites: if the original name is taken, Fail reports it, KeepBoth restores
/// under "name (copy)", Skip leaves the item in the trash. A missing original parent folder is re-created.
OperationResult restoreFromTrash(const std::vector<TrashEntry>& entries, ConflictPolicy conflict = ConflictPolicy::Fail,
                                 const std::string& trashRoot = {});

/// Permanently removes the entries (file and .trashinfo). Cannot be undone.
OperationResult deleteFromTrash(const std::vector<TrashEntry>& entries, const std::string& trashRoot = {});

/// Permanently removes everything in the trash.
OperationResult emptyTrash(const std::string& trashRoot = {});

/// Percent-decoding as used by .trashinfo (and file: URLs).
std::string percentDecode(const std::string& s);

}  // namespace screw::explorer
