#pragma once

#include <string>

namespace screw::appfs {

/// Why a file manager must not delete, rename or move `path`, or "" if it may. Protects the
/// structure ScrewAppFS depends on: the root and its top-level folders; everything in registry/,
/// system/, recovery/, runtime/ and logs/; installed app files (apps/<id>/...); and the per-app
/// folders data/<id>, config/<id>, cache/<id> themselves (their *contents* belong to the user and
/// stay editable). Symbolic links are resolved first, so a link into the tree is protected too.
/// This guards well-behaved tools (the Explorer); it is not a kernel-level lock.
std::string program_files_protection_reason(const std::string& root, const std::string& path);

}  // namespace screw::appfs
