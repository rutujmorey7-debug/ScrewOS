#include <atomic>

#include "internal.h"

namespace screw::appfs::detail {

using core::JsonValue;
using core::Status;

std::string newOperationId() {
  static std::atomic<unsigned> counter{0};
  return compactTimestamp(nowSeconds()) + "-" + std::to_string(::getpid()) + "-" + std::to_string(counter.fetch_add(1));
}

Status writeIn(const std::string& dir, const std::string& name, const std::string& content, unsigned mode) {
  SafeRoot root;
  if (auto s = SafeRoot::open(dir, root); !s.isOk()) return s;
  SafeRoot::WriteOptions o;
  o.mode = mode;
  return root.writeFile(name, content, o);
}

Status readIn(const std::string& dir, const std::string& name, std::size_t maxBytes, std::string& out) {
  SafeRoot root;
  if (auto s = SafeRoot::open(dir, root); !s.isOk()) return s;
  return root.readFile(name, maxBytes, out);
}

namespace {

bool getString(const JsonValue& o, const char* key, std::string& out, bool required = true) {
  const JsonValue* v = o.find(key);
  if (v == nullptr) return !required;
  if (!v->isString()) return false;
  out = v->text;
  return true;
}
bool getInt(const JsonValue& o, const char* key, std::int64_t& out) {
  const JsonValue* v = o.find(key);
  if (v == nullptr) return false;
  const auto n = v->asInt();
  if (!n) return false;
  out = *n;
  return true;
}
JsonValue stringArray(const std::vector<std::string>& v) {
  JsonValue a = JsonValue::makeArray();
  for (const auto& s : v) a.push(JsonValue::makeString(s));
  return a;
}
bool readStringArray(const JsonValue& o, const char* key, std::vector<std::string>& out) {
  const JsonValue* a = o.find(key);
  if (a == nullptr || !a->isArray()) return false;
  out.clear();
  for (const auto& i : a->items) {
    if (!i.isString()) return false;
    out.push_back(i.text);
  }
  return true;
}

}  // namespace

std::string recordToJson(const ScrewAppFS::Record& r) {
  JsonValue o = JsonValue::makeObject();
  o.set("id", JsonValue::makeString(r.id));
  o.set("version", JsonValue::makeString(r.version));
  o.set("installed_at", JsonValue::makeInt(r.installedAt));
  o.set("updated_at", JsonValue::makeInt(r.updatedAt));
  o.set("system", JsonValue::makeBool(r.system));
  o.set("granted", stringArray(r.granted));
  o.set("manifest_sha256", JsonValue::makeString(r.manifestSha256));
  o.set("package_sha256", JsonValue::makeString(r.packageSha256));
  return core::toJson(o, true);
}

bool recordFromJson(const std::string& text, ScrewAppFS::Record& out, std::string& error) {
  const auto parsed = core::parseJson(text);
  if (!parsed.ok() || !parsed.value->isObject()) {
    error = parsed.ok() ? "not an object" : parsed.error;
    return false;
  }
  const JsonValue& o = *parsed.value;
  ScrewAppFS::Record r;
  const JsonValue* sys = o.find("system");
  if (!getString(o, "id", r.id) || !getString(o, "version", r.version) || !getInt(o, "installed_at", r.installedAt) ||
      !getInt(o, "updated_at", r.updatedAt) || sys == nullptr || !sys->isBool() || !readStringArray(o, "granted", r.granted) ||
      !getString(o, "manifest_sha256", r.manifestSha256) || !getString(o, "package_sha256", r.packageSha256)) {
    error = "missing or malformed field";
    return false;
  }
  r.system = sys->boolean;
  out = std::move(r);
  return true;
}

std::string indexToJson(const std::vector<ScrewAppFS::IndexEntry>& entries) {
  JsonValue o = JsonValue::makeObject();
  JsonValue& files = o.set("files", JsonValue::makeArray());
  for (const auto& e : entries) {
    JsonValue f = JsonValue::makeObject();
    f.set("path", JsonValue::makeString(e.path));
    f.set("size", JsonValue::makeInt(static_cast<std::int64_t>(e.size)));
    f.set("sha256", JsonValue::makeString(e.sha256));
    f.set("exec", JsonValue::makeBool(e.executable));
    files.push(std::move(f));
  }
  return core::toJson(o, false);
}

bool indexFromJson(const std::string& text, std::vector<ScrewAppFS::IndexEntry>& out, std::string& error) {
  const auto parsed = core::parseJson(text);
  if (!parsed.ok() || !parsed.value->isObject()) {
    error = parsed.ok() ? "not an object" : parsed.error;
    return false;
  }
  const JsonValue* files = parsed.value->find("files");
  if (files == nullptr || !files->isArray()) {
    error = "no file list";
    return false;
  }
  std::vector<ScrewAppFS::IndexEntry> result;
  for (const auto& f : files->items) {
    ScrewAppFS::IndexEntry e;
    std::int64_t size = 0;
    const JsonValue* exec = f.find("exec");
    if (!getString(f, "path", e.path) || !getString(f, "sha256", e.sha256) || !getInt(f, "size", size) || size < 0 ||
        exec == nullptr || !exec->isBool() || !packaging::isSafeRelativePath(e.path)) {
      error = "malformed index entry";
      return false;
    }
    e.size = static_cast<std::uint64_t>(size);
    e.executable = exec->boolean;
    result.push_back(std::move(e));
  }
  out = std::move(result);
  return true;
}

std::string txnToJson(const ScrewAppFS::Txn& t, const std::string& state) {
  JsonValue o = JsonValue::makeObject();
  o.set("op", JsonValue::makeString(t.op));
  o.set("state", JsonValue::makeString(state));
  o.set("op_id", JsonValue::makeString(t.opId));
  o.set("id", JsonValue::makeString(t.id));
  o.set("old_version", JsonValue::makeString(t.oldVersion));
  o.set("new_version", JsonValue::makeString(t.newVersion));
  o.set("package_path", JsonValue::makeString(t.packagePath));
  o.set("package_is_new", JsonValue::makeBool(t.packageIsNew));
  o.set("created_storage", stringArray(t.createdStorage));
  o.set("staging_root", JsonValue::makeString(t.stagingRoot));
  o.set("old_registry", t.oldRegistry ? JsonValue::makeString(*t.oldRegistry) : JsonValue::makeNull());
  o.set("old_index", t.oldIndex ? JsonValue::makeString(*t.oldIndex) : JsonValue::makeNull());
  o.set("new_registry", JsonValue::makeString(t.newRegistry));
  o.set("new_index", JsonValue::makeString(t.newIndex));
  JsonValue& swaps = o.set("swaps", JsonValue::makeArray());
  for (const auto& s : t.swaps) {
    JsonValue j = JsonValue::makeObject();
    j.set("final", JsonValue::makeString(s.finalPath));
    j.set("staging", JsonValue::makeString(s.stagingPath));
    j.set("backup", JsonValue::makeString(s.backupPath));
    j.set("had_old", JsonValue::makeBool(s.hadOld));
    swaps.push(std::move(j));
  }
  return core::toJson(o, false);
}

bool txnFromJson(const std::string& text, ScrewAppFS::Txn& t, std::string& state, std::string& error) {
  const auto parsed = core::parseJson(text);
  if (!parsed.ok() || !parsed.value->isObject()) {
    error = parsed.ok() ? "not an object" : parsed.error;
    return false;
  }
  const JsonValue& o = *parsed.value;
  ScrewAppFS::Txn r;
  const JsonValue* isNew = o.find("package_is_new");
  const JsonValue* swaps = o.find("swaps");
  if (!getString(o, "op", r.op) || !getString(o, "state", state) || !getString(o, "op_id", r.opId) || !getString(o, "id", r.id) ||
      !getString(o, "old_version", r.oldVersion) || !getString(o, "new_version", r.newVersion) ||
      !getString(o, "package_path", r.packagePath) || isNew == nullptr || !isNew->isBool() ||
      !readStringArray(o, "created_storage", r.createdStorage) || !getString(o, "staging_root", r.stagingRoot) ||
      !getString(o, "new_registry", r.newRegistry, false) || !getString(o, "new_index", r.newIndex, false) || swaps == nullptr ||
      !swaps->isArray()) {
    error = "missing or malformed field";
    return false;
  }
  r.packageIsNew = isNew->boolean;
  for (const char* key : {"old_registry", "old_index"}) {
    const JsonValue* v = o.find(key);
    if (v == nullptr) {
      error = std::string("missing ") + key;
      return false;
    }
    if (v->isString()) (std::string(key) == "old_registry" ? r.oldRegistry : r.oldIndex) = v->text;
  }
  for (const auto& j : swaps->items) {
    ScrewAppFS::Txn::Swap s;
    const JsonValue* had = j.find("had_old");
    if (!getString(j, "final", s.finalPath) || !getString(j, "staging", s.stagingPath) || !getString(j, "backup", s.backupPath) ||
        had == nullptr || !had->isBool()) {
      error = "malformed swap";
      return false;
    }
    s.hadOld = had->boolean;
    r.swaps.push_back(std::move(s));
  }
  t = std::move(r);
  return true;
}

std::string desktopExecQuote(const std::string& path) {
  std::string out = "\"";
  for (const char c : path) {
    if (c == '\\') {
      out += "\\\\\\\\";  // Exec value escaping on top of string escaping: a backslash becomes four
      continue;
    }
    if (c == '"' || c == '`' || c == '$') out.push_back('\\');
    out.push_back(c);
    if (c == '%') out.push_back('%');
  }
  out.push_back('"');
  return out;
}

std::vector<ScrewAppFS::IndexEntry> buildIndex(const std::vector<packaging::ArchiveFile>& files) {
  std::vector<ScrewAppFS::IndexEntry> index;
  for (const auto& f : files) {
    if (f.path == "manifest.json") {
      // the manifest is indexed like any other file
    }
    index.push_back({f.path, f.content.size(), core::sha256Hex(f.content), f.executable});
  }
  return index;
}

}  // namespace screw::appfs::detail
