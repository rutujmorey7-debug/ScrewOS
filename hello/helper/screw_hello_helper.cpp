// screw-hello-helper: the only privileged part of SCREW OS HELLO (first-boot Setup Assistant).
//
//   screw-hello-helper [--root DIR] status      prints "first-boot" or "done"
//   screw-hello-helper [--root DIR] apply       reads "key=value" lines from stdin, validates ALL of them, then applies
//
// Started through pkexec by the unprivileged assistant. Security rules:
//  - nothing is executed through a shell; every external tool is run with a fixed absolute path and an argv array;
//  - every value is validated (hello_validate.h) before anything is changed; unknown keys are refused;
//  - the password is passed to chpasswd on stdin only and never printed, logged or kept in argv/environment;
//  - once setup is marked done the helper refuses to create accounts again;
//  - --root exists for tests (apply into a scratch root) and skips actions that only make sense on the running system.
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "hello_validate.h"

namespace fs = std::filesystem;
using namespace screw::hello;

namespace {

std::string g_root = "/";
bool testRoot() { return g_root != "/"; }
fs::path R(const std::string& p) { return testRoot() ? fs::path(g_root) / p.substr(1) : fs::path(p); }

[[noreturn]] void die(const std::string& msg, int code = 1) {
  std::cerr << "screw-hello-helper: " << msg << "\n";
  std::exit(code);
}

/// Runs argv[0] (absolute path) with the given stdin text; returns the exit status (-1 = could not start). Output is discarded
/// unless `capture` is given. The environment is cleared except for a fixed PATH and LC_ALL=C.
int run(const std::vector<std::string>& argv, const std::string& input = {}, std::string* capture = nullptr) {
  int in[2], out[2];
  if (pipe(in) != 0 || pipe(out) != 0) return -1;
  const pid_t pid = fork();
  if (pid < 0) return -1;
  if (pid == 0) {
    dup2(in[0], 0);
    dup2(out[1], 1);
    dup2(out[1], 2);
    close(in[0]); close(in[1]); close(out[0]); close(out[1]);
    std::vector<char*> args;
    for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    char path[] = "PATH=/usr/sbin:/usr/bin:/sbin:/bin";
    char lc[] = "LC_ALL=C";
    char* env[] = {path, lc, nullptr};
    execve(argv[0].c_str(), args.data(), env);
    _exit(127);
  }
  close(in[0]);
  close(out[1]);
  if (!input.empty()) {
    const char* p = input.data();
    size_t left = input.size();
    while (left > 0) {
      const ssize_t n = write(in[1], p, left);
      if (n <= 0) break;
      p += n;
      left -= static_cast<size_t>(n);
    }
  }
  close(in[1]);
  char buf[512];
  ssize_t n;
  std::string text;
  while ((n = read(out[0], buf, sizeof buf)) > 0) text.append(buf, static_cast<size_t>(n));
  close(out[0]);
  if (capture != nullptr) *capture = text;
  int st = 0;
  waitpid(pid, &st, 0);
  return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

bool writeFileAtomic(const fs::path& p, const std::string& text, mode_t mode, uid_t uid = 0, gid_t gid = 0, bool chownIt = false) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  const fs::path tmp = p.string() + ".tmp-hello";
  {
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, mode);
    if (fd < 0) return false;
    const char* d = text.data();
    size_t left = text.size();
    while (left > 0) {
      const ssize_t n = write(fd, d, left);
      if (n <= 0) { close(fd); return false; }
      d += n;
      left -= static_cast<size_t>(n);
    }
    fchmod(fd, mode);
    if (chownIt && fchown(fd, uid, gid) != 0) { close(fd); return false; }
    fsync(fd);
    close(fd);
  }
  fs::rename(tmp, p, ec);
  return !ec;
}

void chownTo(const fs::path& p, uid_t u, gid_t g) {
  if (chown(p.c_str(), u, g) != 0) die("cannot set ownership of " + p.string());
}

std::string slurp(const fs::path& p) {
  std::ifstream f(p);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

bool lineStartsWith(const std::string& text, const std::string& prefix) {
  std::istringstream is(text);
  std::string l;
  while (std::getline(is, l))
    if (l.rfind(prefix, 0) == 0) return true;
  return false;
}

struct PwEntry { bool found = false; uid_t uid = 0; gid_t gid = 0; std::string home; };
PwEntry lookup(const std::string& user) {
  PwEntry e;
  std::istringstream is(slurp(R("/etc/passwd")));
  std::string l;
  while (std::getline(is, l)) {
    std::vector<std::string> f;
    std::stringstream ss(l);
    std::string x;
    while (std::getline(ss, x, ':')) f.push_back(x);
    if (f.size() >= 6 && f[0] == user) {
      e.found = true;
      e.uid = static_cast<uid_t>(std::stoul(f[2]));
      e.gid = static_cast<gid_t>(std::stoul(f[3]));
      e.home = f[5];
    }
  }
  return e;
}

bool hasHumanUser(const std::string& ignore = {}) {
  std::istringstream is(slurp(R("/etc/passwd")));
  std::string l;
  while (std::getline(is, l)) {
    std::vector<std::string> f;
    std::stringstream ss(l);
    std::string x;
    while (std::getline(ss, x, ':')) f.push_back(x);
    if (f.size() >= 7) {
      const long uid = std::strtol(f[2].c_str(), nullptr, 10);
      const bool shell = f[6].find("nologin") == std::string::npos && f[6].find("false") == std::string::npos && !f[6].empty();
      if (uid >= 1000 && uid < 60000 && shell && f[0] != "screw-hello" && f[0] != ignore) return true;
    }
  }
  return false;
}

bool groupExists(const std::string& g) { return lineStartsWith(slurp(R("/etc/group")), g + ":"); }

bool isDone() { return fs::exists(R("/var/lib/screw/hello.done")); }

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> args(argv + 1, argv + argc);
  if (args.size() >= 2 && args[0] == "--root") {
    g_root = args[1];
    if (g_root.empty() || g_root[0] != '/' || !fs::is_directory(g_root)) die("--root needs an existing absolute directory", 2);
    args.erase(args.begin(), args.begin() + 2);
  }
  if (args.size() != 1) die("usage: screw-hello-helper [--root DIR] status|apply", 2);
  if (args[0] == "status") {
    std::string pending = slurp(R("/var/lib/screw/hello-user"));  // account made by an interrupted run does not count
    pending = pending.substr(0, pending.find('\n'));
    std::cout << ((isDone() || hasHumanUser(pending)) ? "done" : "first-boot") << "\n";
    return 0;
  }
  if (args[0] != "apply") die("unknown operation", 2);
  if (geteuid() != 0) die("must run as root (through pkexec)", 3);
  umask(022);

  // ---- 1. read and validate everything before changing anything ------------------------------------------------
  std::map<std::string, std::string> kv;
  std::string line;
  size_t total = 0;
  int count = 0;
  while (std::getline(std::cin, line)) {
    total += line.size() + 1;
    if (total > 16384 || ++count > 64) die("input too large");
    const auto eq = line.find('=');
    if (eq == std::string::npos || eq == 0) die("malformed input line");
    const std::string key = line.substr(0, eq);
    if (kv.count(key) != 0) die("duplicate key " + key);
    kv[key] = line.substr(eq + 1);
  }
  static const std::set<std::string> fixedKeys = {"username", "fullname", "hostname", "password", "autologin", "locale", "timezone", "ntp", "keyboard", "keyboard_variant", "picture"};
  for (const auto& [k, v] : kv) {
    if (fixedKeys.count(k) != 0) continue;
    if (k.rfind("pref.", 0) == 0 && validPref(k.substr(5), v)) continue;
    die("refused key or value: " + (k.rfind("pref.", 0) == 0 ? k : std::string(k)));
  }
  auto need = [&](const char* k) -> const std::string& {
    auto it = kv.find(k);
    if (it == kv.end()) die(std::string("missing ") + k);
    return it->second;
  };
  if (isDone()) die("setup was already completed", 4);
  const std::string user = need("username");
  if (!validUsername(user)) die("invalid user name");
  if (!validFullName(need("fullname"))) die("invalid full name");
  if (!validHostname(need("hostname"))) die("invalid computer name");
  if (!validPassword(need("password"))) die("password must be 8-128 characters without control characters");
  const bool autologin = kv.count("autologin") != 0 && kv["autologin"] == "1";
  if (kv.count("autologin") != 0 && kv["autologin"] != "0" && kv["autologin"] != "1") die("invalid autologin value");
  if (kv.count("locale") != 0 && !validLocale(kv["locale"])) die("invalid locale");
  if (kv.count("timezone") != 0) {
    const std::string& z = kv["timezone"];
    if (!validTimezoneName(z) || !fs::is_regular_file(fs::path("/usr/share/zoneinfo") / z)) die("unknown time zone");
  }
  if (kv.count("ntp") != 0 && kv["ntp"] != "0" && kv["ntp"] != "1") die("invalid ntp value");
  if (kv.count("keyboard") != 0 && !validKeyboardLayout(kv["keyboard"])) die("invalid keyboard layout");
  if (kv.count("keyboard_variant") != 0 && !kv["keyboard_variant"].empty() && !validKeyboardLayout(kv["keyboard_variant"])) die("invalid keyboard variant");
  // Resume after an interrupted run is only allowed for the account this helper itself created.
  const fs::path stateFile = R("/var/lib/screw/hello-user");
  const PwEntry existing = lookup(user);
  const bool resume = existing.found && slurp(stateFile) == user + "\n";
  if (existing.found && !resume) die("a user with that name already exists");
  if (!existing.found && hasHumanUser()) die("a user account already exists; refusing to create another during setup", 4);

  // ---- 2. create the account -----------------------------------------------------------------------------------
  std::error_code ec;
  fs::create_directories(R("/var/lib/screw"), ec);
  if (!resume) {
    std::string groups;
    for (const char* g : {"sudo", "audio", "video", "plugdev", "netdev", "screw-ai"})
      if (groupExists(g)) groups += (groups.empty() ? "" : ",") + std::string(g);
    std::vector<std::string> cmd = {"/usr/sbin/useradd"};
    if (testRoot()) { cmd.push_back("-R"); cmd.push_back(g_root); }
    for (const char* a : {"-m", "-s", "/bin/bash", "-c"}) cmd.push_back(a);
    cmd.push_back(kv["fullname"]);
    if (!groups.empty()) { cmd.push_back("-G"); cmd.push_back(groups); }
    cmd.push_back("--");
    cmd.push_back(user);
    if (run(cmd) != 0) die("could not create the account");
    if (!writeFileAtomic(stateFile, user + "\n", 0600)) die("cannot write state");
    std::cerr << "step: account created\n";
  } else {
    std::cerr << "step: account exists from an interrupted run; continuing\n";
  }
  const PwEntry pw = lookup(user);
  if (!pw.found) die("account missing after creation");
  {
    // Hash with SHA-512 crypt (password goes to openssl on stdin only), then store the hash with `chpasswd -e`.
    // chpasswd without -e needs a working PAM stack inside --root, which a scratch root does not have, so using one
    // path everywhere keeps the tested code identical to the code that runs on the installed system.
    std::string hash;
    if (run({"/usr/bin/openssl", "passwd", "-6", "-stdin"}, kv["password"] + "\n", &hash) != 0) die("could not hash the password");
    while (!hash.empty() && (hash.back() == '\n' || hash.back() == '\r')) hash.pop_back();
    if (hash.rfind("$6$", 0) != 0 || hash.find_first_of(":\n ") != std::string::npos) die("unexpected password hash");
    std::vector<std::string> cmd = {"/usr/sbin/chpasswd", "-e"};
    if (testRoot()) { cmd.push_back("-R"); cmd.push_back(g_root); }
    if (run(cmd, user + ":" + hash + "\n") != 0) die("could not set the password");
    kv["password"].assign(kv["password"].size(), '\0');  // do not keep it around
    std::cerr << "step: password set\n";
  }

  // ---- 3. system settings (plain, standard Debian/Ubuntu configuration files) ------------------------------------
  const std::string host = kv["hostname"];
  if (!writeFileAtomic(R("/etc/hostname"), host + "\n", 0644)) die("cannot write hostname");
  {
    std::string hosts = slurp(R("/etc/hosts"));
    std::istringstream is(hosts);
    std::string out, l;
    bool replaced = false;
    while (std::getline(is, l)) {
      if (l.rfind("127.0.1.1", 0) == 0) { l = "127.0.1.1 " + host; replaced = true; }
      out += l + "\n";
    }
    if (!replaced) out += "127.0.1.1 " + host + "\n";
    writeFileAtomic(R("/etc/hosts"), out, 0644);
  }
  if (kv.count("locale") != 0) writeFileAtomic(R("/etc/default/locale"), "LANG=" + kv["locale"] + "\n", 0644);
  if (kv.count("timezone") != 0) {
    const std::string& z = kv["timezone"];
    fs::remove(R("/etc/localtime"), ec);
    fs::create_symlink("/usr/share/zoneinfo/" + z, R("/etc/localtime"), ec);
    writeFileAtomic(R("/etc/timezone"), z + "\n", 0644);
  }
  if (kv.count("keyboard") != 0) {
    const std::string variant = kv.count("keyboard_variant") != 0 ? kv["keyboard_variant"] : "";
    writeFileAtomic(R("/etc/default/keyboard"),
                    "XKBMODEL=\"pc105\"\nXKBLAYOUT=\"" + kv["keyboard"] + "\"\nXKBVARIANT=\"" + variant + "\"\nXKBOPTIONS=\"\"\nBACKSPACE=\"guess\"\n", 0644);
  }
  if (!testRoot() && kv.count("ntp") != 0) run({"/usr/bin/timedatectl", "set-ntp", kv["ntp"] == "1" ? "true" : "false"});
  std::cerr << "step: system settings written\n";

  // ---- 4. the new user's own configuration (owned by that user) --------------------------------------------------
  const fs::path home = R(pw.home);
  std::map<std::string, std::map<std::string, std::string>> sections;  // section -> key -> value
  for (const auto& [k, v] : kv) {
    if (k.rfind("pref.", 0) != 0) continue;
    const std::string key = k.substr(5);
    if (key.rfind("default.", 0) == 0) continue;
    const auto dot = key.find('.');
    sections[key.substr(0, dot)][key.substr(dot + 1)] = v;
  }
  if (!sections.empty()) {
    std::string ini;
    for (const auto& [sec, vals] : sections) {
      ini += "[" + sec + "]\n";
      for (const auto& [k, v] : vals) ini += k + " = " + v + "\n";
    }
    fs::create_directories(home / ".config" / "screw", ec);
    const fs::path dir = home / ".config";
    chownTo(dir.c_str(), pw.uid, pw.gid);
    chownTo((dir / "screw").c_str(), pw.uid, pw.gid);
    if (!writeFileAtomic(dir / "screw" / "screw.conf", ini, 0600, pw.uid, pw.gid, true)) die("cannot write the user's settings");
  }
  auto browser = kv.find("pref.default.browser");
  auto office = kv.find("pref.default.office");
  if (browser != kv.end() || office != kv.end()) {
    std::string m = "[Default Applications]\n";
    if (browser != kv.end())
      for (const char* t : {"text/html", "x-scheme-handler/http", "x-scheme-handler/https"}) m += std::string(t) + "=" + browser->second + ";\n";
    if (office != kv.end())
      for (const char* t : {"application/vnd.openxmlformats-officedocument.wordprocessingml.document", "application/vnd.oasis.opendocument.text",
                            "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", "application/vnd.oasis.opendocument.spreadsheet",
                            "application/vnd.openxmlformats-officedocument.presentationml.presentation", "application/vnd.oasis.opendocument.presentation"})
        m += std::string(t) + "=" + office->second + ";\n";
    fs::create_directories(home / ".config", ec);
    chownTo((home / ".config").c_str(), pw.uid, pw.gid);
    writeFileAtomic(home / ".config" / "mimeapps.list", m, 0644, pw.uid, pw.gid, true);
  }
  if (kv.count("picture") != 0 && !kv["picture"].empty()) {
    const fs::path src = kv["picture"];
    std::error_code e2;
    bool ok = src.is_absolute() && fs::is_regular_file(src, e2) && !fs::is_symlink(src) && fs::file_size(src, e2) <= 2 * 1024 * 1024;
    std::string data = ok ? slurp(src) : std::string();
    const bool png = data.rfind("\x89PNG", 0) == 0, jpg = data.rfind("\xff\xd8\xff", 0) == 0;
    if (ok && (png || jpg)) writeFileAtomic(home / ".face", data, 0644, pw.uid, pw.gid, true);
    else std::cerr << "note: profile picture ignored (not a PNG/JPEG under 2 MB)\n";
  }
  std::cerr << "step: user settings written\n";

  // ---- 5. login behaviour and completion ---------------------------------------------------------------------------
  if (autologin) writeFileAtomic(R("/etc/screw/autologin"), user + "\n", 0644);
  else fs::remove(R("/etc/screw/autologin"), ec);
  // The setup account has done its job: it can no longer be used for a login shell.
  if (lookup("screw-hello").found) {
    std::vector<std::string> cmd = {"/usr/sbin/usermod"};
    if (testRoot()) { cmd.push_back("-R"); cmd.push_back(g_root); }
    cmd.push_back("-s"); cmd.push_back("/usr/sbin/nologin"); cmd.push_back("screw-hello");
    if (run(cmd) != 0) std::cerr << "note: could not disable the setup account's shell\n";
  }
  char stamp[32];
  const std::time_t now = std::time(nullptr);
  std::strftime(stamp, sizeof stamp, "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&now));
  if (!writeFileAtomic(R("/var/lib/screw/hello.done"), std::string("completed ") + stamp + "\nuser " + user + "\n", 0644)) die("cannot mark setup as completed");
  fs::remove(stateFile, ec);
  std::cerr << "step: setup marked completed\n";
  return 0;
}
