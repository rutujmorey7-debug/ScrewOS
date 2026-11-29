#include "screw/ai/model_manager.h"

#include <filesystem>

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <thread>

#include "screw/core/json.h"
#include "screw/core/process_runner.h"
#include "screw/core/sha256.h"

namespace screw::ai {

const char* toString(ModelState s) noexcept {
  switch (s) {
    case ModelState::NotInstalled: return "not installed";
    case ModelState::Installed: return "installed (no pinned digest to verify against)";
    case ModelState::Verified: return "verified";
    case ModelState::Corrupt: return "CORRUPT";
  }
  return "unknown";
}

bool isSafeFileName(const std::string& n) noexcept {
  if (n.empty() || n.size() > 200 || n[0] == '.') return false;
  if (n.find("..") != std::string::npos) return false;
  return std::all_of(n.begin(), n.end(), [](unsigned char c) { return std::isalnum(c) != 0 || c == '.' || c == '_' || c == '-'; });
}

bool isValidSha256(const std::string& h) noexcept {
  return h.size() == 64 && std::all_of(h.begin(), h.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

namespace {
std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::uint64_t fileSize(const std::string& path) {
  struct stat st {};
  return (::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode)) ? static_cast<std::uint64_t>(st.st_size) : 0;
}

bool isRegular(const std::string& path) {
  struct stat st {};
  return ::lstat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string stringField(const core::JsonValue& o, const char* key) {
  const auto* v = o.find(key);
  return (v != nullptr && v->isString()) ? v->text : std::string();
}

core::Status ensureDir(const std::string& dir) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) return core::Status::failure("cannot create " + dir + ": " + ec.message());
  return core::Status::success();
}
}  // namespace

bool looksLikeGguf(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  char magic[4] = {};
  return f.read(magic, 4) && std::memcmp(magic, "GGUF", 4) == 0;
}

core::Status parseCatalog(const std::string& json, std::vector<ModelSpec>* out) {
  const auto parsed = core::parseJson(json);
  if (!parsed.ok()) return core::Status::failure("catalogue is not valid JSON: " + parsed.error);
  const auto* models = parsed.value->find("models");
  if (models == nullptr || !models->isArray()) return core::Status::failure("catalogue needs a \"models\" array");
  std::vector<ModelSpec> specs;
  for (const auto& m : models->items) {
    if (!m.isObject()) return core::Status::failure("catalogue entry is not an object");
    ModelSpec s;
    s.id = stringField(m, "id");
    const std::string who = s.id.empty() ? "(entry without id)" : s.id;
    if (s.id.empty() || !isSafeFileName(s.id)) return core::Status::failure("catalogue entry has a missing or unsafe id: " + who);
    s.displayName = stringField(m, "name");
    if (s.displayName.empty()) s.displayName = s.id;
    s.fileName = stringField(m, "file");
    if (!isSafeFileName(s.fileName)) return core::Status::failure(who + ": \"file\" must be a plain file name");
    s.url = stringField(m, "url");
    if (!s.url.empty() && s.url.rfind("https://", 0) != 0) return core::Status::failure(who + ": only https:// URLs are accepted");
    s.sha256 = lower(stringField(m, "sha256"));
    if (!s.sha256.empty() && !isValidSha256(s.sha256)) return core::Status::failure(who + ": \"sha256\" must be 64 hex digits");
    if (const auto* sz = m.find("size"); sz != nullptr) s.sizeBytes = static_cast<std::uint64_t>(std::max<std::int64_t>(0, sz->asInt().value_or(0)));
    s.license = stringField(m, "license");
    s.note = stringField(m, "note");
    for (const auto& other : specs)
      if (other.id == s.id) return core::Status::failure("duplicate model id " + s.id);
    specs.push_back(std::move(s));
  }
  *out = std::move(specs);
  return core::Status::success();
}

ModelManager::ModelManager(std::string directory) : dir_(std::move(directory)) {}

std::string ModelManager::pathFor(const ModelSpec& spec) const { return dir_ + "/" + spec.fileName; }

ModelStatus ModelManager::status(const ModelSpec& spec) const {
  ModelStatus s;
  s.spec = spec;
  s.path = pathFor(spec);
  if (!isSafeFileName(spec.fileName)) {
    s.detail = "unsafe file name in catalogue";
    return s;
  }
  if (!isRegular(s.path)) {
    s.detail = "file not found in " + dir_;
    return s;
  }
  s.sizeBytes = fileSize(s.path);
  if (spec.sizeBytes != 0 && s.sizeBytes != spec.sizeBytes) {
    s.state = ModelState::Corrupt;
    s.detail = "size " + std::to_string(s.sizeBytes) + " does not match expected " + std::to_string(spec.sizeBytes);
    return s;
  }
  s.state = ModelState::Installed;
  s.detail = spec.sha256.empty() ? "present; no digest is pinned for this model, so it cannot be verified" : "present; run verify to check its SHA-256";
  return s;
}

ModelStatus ModelManager::verify(const ModelSpec& spec) const {
  ModelStatus s = status(spec);
  if (s.state == ModelState::NotInstalled || s.state == ModelState::Corrupt) return s;
  if (!looksLikeGguf(s.path)) {
    s.state = ModelState::Corrupt;
    s.detail = "not a GGUF file (bad magic)";
    return s;
  }
  const auto digest = core::sha256File(s.path);
  if (!digest) {
    s.state = ModelState::Corrupt;
    s.detail = "cannot read the file to hash it";
    return s;
  }
  s.actualSha256 = *digest;
  if (spec.sha256.empty()) {
    s.state = ModelState::Installed;
    s.detail = "SHA-256 is " + *digest + " (nothing pinned to compare with)";
  } else if (*digest == spec.sha256) {
    s.state = ModelState::Verified;
    s.detail = "SHA-256 matches the pinned digest";
  } else {
    s.state = ModelState::Corrupt;
    s.detail = "SHA-256 " + *digest + " does not match the pinned " + spec.sha256;
  }
  return s;
}

core::Status ModelManager::importFile(const ModelSpec& spec, const std::string& sourcePath, const std::string& expectedSha256) const {
  if (!isSafeFileName(spec.fileName)) return core::Status::failure("unsafe model file name");
  if (!isRegular(sourcePath)) return core::Status::failure("source is not a regular file: " + sourcePath);
  if (!looksLikeGguf(sourcePath)) return core::Status::failure("source is not a GGUF file");
  std::string want = lower(expectedSha256.empty() ? spec.sha256 : expectedSha256);
  if (!want.empty() && !isValidSha256(want)) return core::Status::failure("expected SHA-256 must be 64 hex digits");
  const auto digest = core::sha256File(sourcePath);
  if (!digest) return core::Status::failure("cannot read the source file");
  if (!want.empty() && *digest != want) return core::Status::failure("SHA-256 mismatch: file is " + *digest + ", expected " + want + "; not installed");
  if (core::Status s = ensureDir(dir_); !s.isOk()) return s;
  const std::string part = pathFor(spec) + ".part";
  {
    std::ifstream in(sourcePath, std::ios::binary);
    std::ofstream out(part, std::ios::binary | std::ios::trunc);
    if (!in || !out) return core::Status::failure("cannot open files for copying");
    std::vector<char> buf(1 << 20);
    while (in) {
      in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
      out.write(buf.data(), in.gcount());
    }
    out.flush();
    if (!out) {
      std::remove(part.c_str());
      return core::Status::failure("write failed (disk full?)");
    }
  }
  if (std::rename(part.c_str(), pathFor(spec).c_str()) != 0) {
    std::remove(part.c_str());
    return core::Status::failure("cannot move the model into place");
  }
  return core::Status::success();
}

namespace {
/// Total size from the server's Content-Length (following redirects); 0 if unknown.
std::uint64_t remoteSize(const std::string& url) {
  const core::CommandResult r = core::runCommand({"curl", "--silent", "--head", "--location", "--proto", "=https", "--proto-redir", "=https", "--max-time", "20", "--url", url},
                                                 std::chrono::seconds(30));
  if (!r.succeeded()) return 0;
  std::uint64_t size = 0;
  std::size_t pos = 0;
  while (pos < r.stdoutText.size()) {  // the last Content-Length wins (after redirects)
    std::size_t eol = r.stdoutText.find('\n', pos);
    if (eol == std::string::npos) eol = r.stdoutText.size();
    const std::string line = lower(r.stdoutText.substr(pos, eol - pos));
    if (line.rfind("content-length:", 0) == 0) size = std::strtoull(line.c_str() + 15, nullptr, 10);
    pos = eol + 1;
  }
  return size;
}
}  // namespace

core::Status ModelManager::download(const ModelSpec& spec, const std::string& expectedSha256, const ProgressCallback& progress,
                                    const std::atomic<bool>* cancel) const {
  if (spec.url.empty()) return core::Status::failure("no download source is configured for this model; import a file instead");
  if (spec.url.rfind("https://", 0) != 0) return core::Status::failure("only https:// downloads are allowed");
  if (!isSafeFileName(spec.fileName)) return core::Status::failure("unsafe model file name");
  const std::string want = lower(expectedSha256.empty() ? spec.sha256 : expectedSha256);
  if (!isValidSha256(want))
    return core::Status::failure("refusing to download without a SHA-256 to check it against (use the digest shown on the model's file page)");
  if (core::Status s = ensureDir(dir_); !s.isOk()) return s;
  const std::string part = pathFor(spec) + ".part";
  const std::uint64_t total = spec.sizeBytes != 0 ? spec.sizeBytes : remoteSize(spec.url);

  const pid_t pid = ::fork();
  if (pid < 0) return core::Status::failure("cannot start curl");
  if (pid == 0) {
    const int devnull = ::open("/dev/null", O_RDONLY);
    if (devnull >= 0) ::dup2(devnull, 0);
    ::execlp("curl", "curl", "--fail", "--location", "--proto", "=https", "--proto-redir", "=https", "--retry", "3", "--continue-at", "-", "--silent",
             "--show-error", "--output", part.c_str(), "--url", spec.url.c_str(), static_cast<char*>(nullptr));
    ::_exit(127);
  }
  int wstatus = 0;
  bool cancelled = false;
  for (;;) {
    const pid_t r = ::waitpid(pid, &wstatus, WNOHANG);
    if (r == pid) break;
    if (r < 0 && errno != EINTR) return core::Status::failure("lost track of the curl process");
    if (cancel != nullptr && cancel->load()) {
      ::kill(pid, SIGTERM);
      ::waitpid(pid, &wstatus, 0);
      cancelled = true;
      break;
    }
    if (progress) progress({fileSize(part), total});
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
  if (cancelled) return core::Status::failure("download cancelled (partial data kept for resuming)");
  if (!WIFEXITED(wstatus) || WEXITSTATUS(wstatus) != 0) {
    if (WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 127) return core::Status::failure("curl is not installed");
    return core::Status::failure("download failed (curl exit code " + std::to_string(WIFEXITED(wstatus) ? WEXITSTATUS(wstatus) : -1) + ")");
  }
  if (progress) progress({fileSize(part), total});
  if (!looksLikeGguf(part)) {
    std::remove(part.c_str());
    return core::Status::failure("downloaded file is not a GGUF file; discarded");
  }
  const auto digest = core::sha256File(part);
  if (!digest || *digest != want) {
    std::remove(part.c_str());
    return core::Status::failure("SHA-256 mismatch after download (got " + digest.value_or("unreadable") + "); file discarded");
  }
  if (std::rename(part.c_str(), pathFor(spec).c_str()) != 0) return core::Status::failure("cannot move the model into place");
  return core::Status::success();
}

core::Status ModelManager::remove(const ModelSpec& spec) const {
  if (!isSafeFileName(spec.fileName)) return core::Status::failure("unsafe model file name");
  const std::string path = pathFor(spec);
  if (!isRegular(path)) return core::Status::failure("model file not found");
  if (std::remove(path.c_str()) != 0) return core::Status::failure("cannot delete " + path);
  std::remove((path + ".part").c_str());
  return core::Status::success();
}

}  // namespace screw::ai
