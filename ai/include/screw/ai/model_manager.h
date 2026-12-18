#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "screw/core/status.h"

namespace screw::ai {

/// A model the manager knows how to obtain. Loaded from a JSON catalogue; nothing is hard-coded,
/// so no URL or digest is ever invented by the program.
struct ModelSpec {
  std::string id;           ///< [a-z0-9._-]
  std::string displayName;
  std::string fileName;     ///< File name inside the model directory (no path separators).
  std::string url;          ///< https:// source. Empty = no download source configured.
  std::string sha256;       ///< Expected SHA-256 (64 hex digits). Empty = unpinned.
  std::uint64_t sizeBytes = 0;  ///< Expected size, 0 if unknown.
  std::string license;
  std::string note;
};

enum class ModelState {
  NotInstalled,
  Installed,  ///< Present, but there is no pinned digest to check it against.
  Verified,   ///< Present and its SHA-256 matches the pinned digest.
  Corrupt     ///< Present but the digest or size does not match.
};
const char* toString(ModelState s) noexcept;

struct ModelStatus {
  ModelSpec spec;
  ModelState state = ModelState::NotInstalled;
  std::string path;
  std::uint64_t sizeBytes = 0;
  std::string actualSha256;  ///< Filled by verify().
  std::string detail;        ///< Human-readable explanation.
};

struct DownloadProgress {
  std::uint64_t bytesDone = 0;
  std::uint64_t bytesTotal = 0;  ///< 0 if the server did not say.
};
using ProgressCallback = std::function<void(const DownloadProgress&)>;

/// Parses a catalogue: {"models":[{"id","name","file","url","sha256","size","license","note"}]}.
/// Invalid entries are rejected with a message naming the entry.
core::Status parseCatalog(const std::string& json, std::vector<ModelSpec>* out);
/// A model file name may not contain separators, "..", or start with '.'.
bool isSafeFileName(const std::string& name) noexcept;
bool isValidSha256(const std::string& hex) noexcept;

/// Keeps model files in one directory. Downloads go to "<file>.part" and are only renamed into place
/// after the size and SHA-256 checks pass, so a half-finished or tampered download is never loaded.
class ModelManager {
 public:
  explicit ModelManager(std::string directory);

  const std::string& directory() const noexcept { return dir_; }
  std::string pathFor(const ModelSpec& spec) const;

  /// Cheap check: existence and size only.
  ModelStatus status(const ModelSpec& spec) const;
  /// Reads the whole file and compares its SHA-256 with the pinned digest.
  ModelStatus verify(const ModelSpec& spec) const;

  /// Copies a local .gguf into the model directory. If `expectedSha256` (or the spec's digest) is
  /// given, the copy is only installed when it matches. The GGUF magic is always checked.
  core::Status importFile(const ModelSpec& spec, const std::string& sourcePath, const std::string& expectedSha256) const;

  /// Downloads spec.url with curl (https only, resumable). A digest is required: the spec's, or
  /// `expectedSha256`; without one the download is refused rather than trusted blindly.
  core::Status download(const ModelSpec& spec, const std::string& expectedSha256, const ProgressCallback& progress,
                        const std::atomic<bool>* cancel) const;

  core::Status remove(const ModelSpec& spec) const;

 private:
  std::string dir_;
};

/// True if the file begins with the GGUF magic bytes.
bool looksLikeGguf(const std::string& path);

}  // namespace screw::ai
