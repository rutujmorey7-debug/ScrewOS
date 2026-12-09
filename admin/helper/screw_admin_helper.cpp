// screw-admin-helper: small privileged helper for SCREW OS 2 administrative actions (package sets, VS Code repository).
// Started through pkexec by unprivileged SCREW components. Rules:
//  - only operations and package-set ids listed in this file are accepted; arguments are matched exactly, never interpreted;
//  - nothing runs through a shell; external tools get fixed absolute paths, an argv array and a minimal environment;
//  - every request (accepted or refused) is appended to /var/log/screw/admin.log with the invoking user;
//  - output is plain progress lines on stdout; the exit code tells success (0) or failure.
//
//   screw-admin-helper [--simulate] [--test-root DIR --key-file F --pin FPR] OP [ID]
//   OPs: pkg-install ID | pkg-remove ID | apt-update | vscode-setup | list-sets
#include <fcntl.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct PkgSet { const char* id; std::vector<std::string> packages; const char* label; };
const std::vector<PkgSet>& sets() {
  static const std::vector<PkgSet> s = {
      {"gcc", {"gcc"}, "GCC (C compiler)"},
      {"gxx", {"g++"}, "G++ (C++ compiler)"},
      {"build-essential", {"build-essential"}, "Build essentials (gcc, g++, make, libc headers)"},
      {"clang", {"clang"}, "Clang / LLVM"},
      {"cmake", {"cmake"}, "CMake"},
      {"ninja", {"ninja-build"}, "Ninja"},
      {"git", {"git"}, "Git"},
      {"python", {"python3", "python3-pip", "python3-venv"}, "Python 3 with pip and venv"},
      {"nodejs", {"nodejs", "npm"}, "Node.js and npm"},
      {"java", {"default-jdk"}, "Java (OpenJDK)"},
      {"rust", {"rustc", "cargo"}, "Rust (rustc and cargo)"},
      {"go", {"golang-go"}, "Go"},
      {"gdb", {"gdb"}, "GDB debugger"},
      {"sdk-qt6", {"qt6-base-dev"}, "Qt 6 development SDK"},
      {"vscode", {"code"}, "Visual Studio Code (from Microsoft's signed repository)"},
  };
  return s;
}
const PkgSet* findSet(const std::string& id) {
  for (const auto& s : sets()) if (id == s.id) return &s;
  return nullptr;
}

// Microsoft (Release signing) key, fingerprint pinned. The helper refuses to trust any other key for the VS Code repository.
// NOTE: pinned from documentation; it could not be cross-checked against microsoft.com in the build sandbox (no access).
const char* kMsFingerprint = "BC528686B50D79E339D3721CEB3E94ADBE1229CF";
const char* kMsKeyUrl = "https://packages.microsoft.com/keys/microsoft.asc";

bool g_simulate = false;
std::string g_root;  // test root ("" = real system)
std::string P(const std::string& abs) { return g_root.empty() ? abs : g_root + abs; }

std::string who() {
  const char* pk = std::getenv("PKEXEC_UID");
  const uid_t uid = pk != nullptr ? static_cast<uid_t>(std::strtoul(pk, nullptr, 10)) : getuid();
  if (const passwd* pw = getpwuid(uid)) return std::string(pw->pw_name) + "(" + std::to_string(uid) + ")";
  return "uid" + std::to_string(uid);
}

void audit(const std::string& line) {
  std::error_code ec;
  fs::create_directories(P("/var/log/screw"), ec);
  const int fd = open(P("/var/log/screw/admin.log").c_str(), O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW, 0640);
  if (fd < 0) return;
  char stamp[32];
  const std::time_t now = std::time(nullptr);
  std::strftime(stamp, sizeof stamp, "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&now));
  const std::string l = std::string(stamp) + " " + who() + " " + line + "\n";
  if (write(fd, l.data(), l.size()) < 0) {}
  close(fd);
}

[[noreturn]] void finish(const std::string& op, int code, const std::string& msg) {
  audit(op + (code == 0 ? " OK " : " FAILED ") + msg);
  if (code != 0) std::cerr << "screw-admin-helper: " << msg << "\n";
  std::exit(code);
}

/// Runs a fixed tool; stdout+stderr are streamed to our stdout line by line. Returns exit status or -1.
int run(const std::vector<std::string>& argv, std::string* capture = nullptr) {
  int out[2];
  if (pipe(out) != 0) return -1;
  const pid_t pid = fork();
  if (pid < 0) return -1;
  if (pid == 0) {
    dup2(out[1], 1); dup2(out[1], 2);
    const int devnull = open("/dev/null", O_RDONLY);
    dup2(devnull, 0);
    close(out[0]); close(out[1]);
    std::vector<char*> a;
    for (const auto& s : argv) a.push_back(const_cast<char*>(s.c_str()));
    a.push_back(nullptr);
    char path[] = "PATH=/usr/sbin:/usr/bin:/sbin:/bin";
    char lc[] = "LC_ALL=C";
    char fe[] = "DEBIAN_FRONTEND=noninteractive";
    char* env[] = {path, lc, fe, nullptr};
    execve(argv[0].c_str(), a.data(), env);
    _exit(127);
  }
  close(out[1]);
  char buf[1024];
  ssize_t n;
  std::string all;
  while ((n = read(out[0], buf, sizeof buf)) > 0) {
    all.append(buf, static_cast<size_t>(n));
    if (capture == nullptr) { if (write(1, buf, static_cast<size_t>(n)) < 0) {} }
  }
  close(out[0]);
  if (capture != nullptr) *capture = all;
  int st = 0;
  waitpid(pid, &st, 0);
  return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

bool writeFile(const fs::path& p, const std::string& text, mode_t mode) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  const fs::path tmp = p.string() + ".tmp-admin";
  { std::ofstream f(tmp, std::ios::binary | std::ios::trunc); if (!f) return false; f << text; if (!f) return false; }
  chmod(tmp.c_str(), mode);
  fs::rename(tmp, p, ec);
  return !ec;
}

int aptInstallOrRemove(bool install, const PkgSet& s) {
  std::vector<std::string> cmd = {"/usr/bin/apt-get"};
  if (g_simulate) cmd.push_back("-s");
  cmd.insert(cmd.end(), {"-y", "-o", "Dpkg::Options::=--force-confold", install ? "install" : "remove", "--no-install-recommends"});
  if (!install) cmd.erase(cmd.end() - 1);  // "remove" has no --no-install-recommends
  for (const auto& p : s.packages) cmd.push_back(p);
  return run(cmd);
}

int vscodeSetup(const std::string& keyFile, const std::string& pin) {
  std::string keyPath = keyFile;
  const std::string tmpKey = P("/var/lib/screw/ms-key.asc");
  std::error_code ec;
  if (keyPath.empty()) {
    if (!g_root.empty()) { std::cerr << "no key file in test mode\n"; return 2; }
    fs::create_directories("/var/lib/screw", ec);
    std::cout << "Downloading Microsoft's package signing key…\n";
    if (run({"/usr/bin/curl", "--fail", "--silent", "--show-error", "--location", "--proto", "=https", "--tlsv1.2", "--max-time", "60", "--max-filesize", "65536", "-o", tmpKey, kMsKeyUrl}) != 0) {
      std::cerr << "could not download the signing key (is the internet reachable?)\n";
      return 3;
    }
    keyPath = tmpKey;
  }
  std::string colons;
  if (run({"/usr/bin/gpg", "--batch", "--no-tty", "--show-keys", "--with-colons", "--with-fingerprint", keyPath}, &colons) != 0) { std::cerr << "not a valid OpenPGP key\n"; return 4; }
  bool match = false;
  std::istringstream is(colons);
  std::string l;
  while (std::getline(is, l))
    if (l.rfind("fpr:", 0) == 0 && l.find(":" + pin + ":") != std::string::npos) match = true;
  if (!match) { std::cerr << "the downloaded key does not have the expected fingerprint " << pin << "; refusing to trust it\n"; return 5; }
  std::cout << "Key fingerprint verified: " << pin << "\n";
  const fs::path ring = P("/usr/share/keyrings/microsoft.gpg");
  fs::create_directories(ring.parent_path(), ec);
  if (run({"/usr/bin/gpg", "--batch", "--no-tty", "--yes", "--dearmor", "-o", ring.string(), keyPath}) != 0) { std::cerr << "could not store the key\n"; return 6; }
  chmod(ring.c_str(), 0644);
  const std::string src =
      "Types: deb\nURIs: https://packages.microsoft.com/repos/code\nSuites: stable\nComponents: main\nArchitectures: amd64 arm64 armhf\nSigned-By: /usr/share/keyrings/microsoft.gpg\n";
  if (!writeFile(P("/etc/apt/sources.list.d/vscode.sources"), src, 0644)) { std::cerr << "could not write the repository file\n"; return 7; }
  std::cout << "Repository added (signed by the pinned key).\n";
  if (g_root.empty() && !g_simulate) return run({"/usr/bin/apt-get", "update"});
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> a(argv + 1, argv + argc);
  std::string keyFile, pin = kMsFingerprint;
  while (!a.empty() && a[0].rfind("--", 0) == 0) {
    if (a[0] == "--simulate") { g_simulate = true; a.erase(a.begin()); }
    else if (a[0] == "--test-root" && a.size() > 1) { g_root = a[1]; a.erase(a.begin(), a.begin() + 2); }
    else if (a[0] == "--key-file" && a.size() > 1) { keyFile = a[1]; a.erase(a.begin(), a.begin() + 2); }
    else if (a[0] == "--pin" && a.size() > 1) { pin = a[1]; a.erase(a.begin(), a.begin() + 2); }
    else { std::cerr << "unknown option\n"; return 2; }
  }
  if ((!g_root.empty() || !keyFile.empty() || pin != kMsFingerprint) && g_root.empty()) { std::cerr << "test options need --test-root\n"; return 2; }
  if (a.empty()) { std::cerr << "usage: screw-admin-helper [--simulate] OP [ID]\n"; return 2; }
  const std::string op = a[0];
  if (op == "list-sets") {
    for (const auto& s : sets()) std::cout << s.id << "\t" << s.label << "\n";
    return 0;
  }
  if (!g_simulate && g_root.empty() && geteuid() != 0) { std::cerr << "must run as root (through pkexec)\n"; return 3; }
  if (g_root.empty()) {
    const int lk = open("/run/lock/screw-admin.lock", O_CREAT | O_RDWR, 0600);
    if (lk >= 0 && flock(lk, LOCK_EX | LOCK_NB) != 0) finish(op, 9, "another administrative action is already running");
  }
  if (op == "apt-update") {
    if (a.size() != 1) finish(op, 2, "unexpected arguments");
    audit("apt-update requested");
    finish(op, g_simulate ? 0 : (run({"/usr/bin/apt-get", "update"}) == 0 ? 0 : 1), "");
  }
  if (op == "vscode-setup") {
    if (a.size() != 1) finish(op, 2, "unexpected arguments");
    audit("vscode-setup requested");
    const int rc = vscodeSetup(keyFile, pin);
    finish(op, rc, rc == 0 ? "repository configured" : "code " + std::to_string(rc));
  }
  if (op == "pkg-install" || op == "pkg-remove") {
    if (a.size() != 2) finish(op, 2, "expected exactly one package-set id");
    const PkgSet* s = findSet(a[1]);
    if (s == nullptr) finish(op, 2, "unknown package set (refused)");
    if (std::string(s->id) == "vscode" && op == "pkg-install" && !fs::exists(P("/etc/apt/sources.list.d/vscode.sources")) && !g_simulate)
      finish(op, 8, "set up the Visual Studio Code repository first (vscode-setup)");
    audit(op + " " + s->id + " requested");
    const int rc = aptInstallOrRemove(op == "pkg-install", *s);
    finish(op + " " + s->id, rc == 0 ? 0 : 1, rc == 0 ? "" : "apt-get exit " + std::to_string(rc));
  }
  finish(op, 2, "unknown operation (refused)");
}
