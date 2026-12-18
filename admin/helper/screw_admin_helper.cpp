// screw-admin-helper: small privileged helper for SCREW OS 2 administrative actions (package sets, VS Code repository).
// Started through pkexec by unprivileged SCREW components. Rules:
//  - only operations and package-set ids listed in this file are accepted; arguments are matched exactly, never interpreted;
//  - nothing runs through a shell; external tools get fixed absolute paths, an argv array and a minimal environment;
//  - every request (accepted or refused) is appended to /var/log/screw/admin.log with the invoking user;
//  - output is plain progress lines on stdout; the exit code tells success (0) or failure.
//
//   screw-admin-helper [--simulate] [--test-root DIR --key-file F --pin FPR] OP [ID]
//   OPs: pkg-install ID | pkg-remove ID | apt-update | vscode-setup | wine32-setup | mount DEVICE [ro|rw] | umount MOUNTPOINT | deb-install PATH | snap-install PATH | list-sets
#include <fcntl.h>
#include <pwd.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <algorithm>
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
      {"ntfs3g", {"ntfs-3g"}, "NTFS driver (ntfs-3g)"},
      {"wine", {"wine", "wine64"}, "Wine (Windows compatibility layer, 64-bit)"},
      {"winetricks", {"winetricks", "cabextract"}, "Winetricks and cabextract (Windows dependency installer)"},
      {"gamemode", {"gamemode"}, "GameMode (temporary performance tuning for games)"},
      {"mangohud", {"mangohud"}, "MangoHud (in-game performance overlay)"},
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


// Copies a user-supplied package into a root-owned staging folder before anything reads it as root. This defeats swap-after-check
// (symlink/TOCTOU) tricks: only the staged copy is ever handed to apt/snap. The caller must own the file or it must be world-readable,
// so the helper cannot be used to read files the user could not read.
bool stagePackage(const std::string& src, const std::string& magic, const std::string& ext, std::string* staged, std::string* err) {
  if (src.empty() || src[0] != '/' || src.size() > 4000 || src.find('\0') != std::string::npos) { *err = "path must be absolute"; return false; }
  for (size_t i = 0; i + 1 < src.size(); ++i)
    if (src.compare(i, 4, "/../") == 0) { *err = "path must not contain '..'"; return false; }
  if (src.size() >= 3 && src.compare(src.size() - 3, 3, "/..") == 0) { *err = "path must not contain '..'"; return false; }
  if (src.size() <= ext.size() || strcasecmp(src.c_str() + src.size() - ext.size(), ext.c_str()) != 0) { *err = "expected a " + ext + " file"; return false; }
  const int in = open(src.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  if (in < 0) { *err = "cannot open the file"; return false; }
  struct stat st {};
  if (fstat(in, &st) != 0 || !S_ISREG(st.st_mode)) { close(in); *err = "not a regular file"; return false; }
  const char* pk = std::getenv("PKEXEC_UID");
  const uid_t caller = pk != nullptr ? static_cast<uid_t>(std::strtoul(pk, nullptr, 10)) : getuid();
  if (st.st_uid != caller && (st.st_mode & S_IROTH) == 0) { close(in); *err = "the file is not readable by the requesting user"; return false; }
  if (st.st_size <= 0 || st.st_size > (4LL << 30)) { close(in); *err = "unreasonable file size"; return false; }
  std::error_code ec;
  fs::create_directories(P("/var/lib/screw/staging"), ec);
  chmod(P("/var/lib/screw/staging").c_str(), 0755);
  std::string tmpl = P("/var/lib/screw/staging/pkg-XXXXXX") + ext;
  std::vector<char> buf(tmpl.begin(), tmpl.end());
  buf.push_back('\0');
  const int out = mkstemps(buf.data(), static_cast<int>(ext.size()));
  if (out < 0) { close(in); *err = "cannot create a staging file"; return false; }
  *staged = buf.data();
  char chunk[65536];
  ssize_t n;
  bool first = true, ok = true;
  while ((n = read(in, chunk, sizeof chunk)) > 0) {
    if (first) {
      first = false;
      if (static_cast<size_t>(n) < magic.size() || memcmp(chunk, magic.data(), magic.size()) != 0) { *err = "the file is not the package type its name claims"; ok = false; break; }
    }
    if (write(out, chunk, static_cast<size_t>(n)) != n) { *err = "staging write failed"; ok = false; break; }
  }
  if (n < 0) { *err = "read error"; ok = false; }
  if (first && ok) { *err = "empty file"; ok = false; }
  close(in);
  fchmod(out, 0644);
  close(out);
  if (!ok) { unlink(staged->c_str()); return false; }
  return true;
}


// ---- drives: mount / umount ----------------------------------------------------------------------------------------------------------
// There is deliberately NO format/mkfs/partition operation anywhere in this helper.
struct MountInfo { unsigned maj = 0, min = 0; std::string target, fstype, source; };

std::string unescapeMount(const std::string& s) {  // mountinfo escapes space/tab/newline/backslash as \040 etc.
  std::string o;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '\\' && i + 3 < s.size() + 0 && isdigit(static_cast<unsigned char>(s[i + 1])) && isdigit(static_cast<unsigned char>(s[i + 2])) && isdigit(static_cast<unsigned char>(s[i + 3]))) {
      o += static_cast<char>(std::strtol(s.substr(i + 1, 3).c_str(), nullptr, 8));
      i += 3;
    } else o += s[i];
  }
  return o;
}

std::vector<MountInfo> readMounts() {
  std::vector<MountInfo> v;
  std::ifstream f("/proc/self/mountinfo");
  std::string line;
  while (std::getline(f, line)) {
    const size_t dash = line.find(" - ");
    if (dash == std::string::npos) continue;
    std::istringstream a(line.substr(0, dash)), b(line.substr(dash + 3));
    std::string id, parent, mm, root, target;
    a >> id >> parent >> mm >> root >> target;
    MountInfo m;
    if (std::sscanf(mm.c_str(), "%u:%u", &m.maj, &m.min) != 2) continue;
    m.target = unescapeMount(target);
    b >> m.fstype >> m.source;
    v.push_back(m);
  }
  return v;
}

std::string callerName() {
  const char* pk = std::getenv("PKEXEC_UID");
  const uid_t uid = pk != nullptr ? static_cast<uid_t>(std::strtoul(pk, nullptr, 10)) : getuid();
  if (const passwd* pw = getpwuid(uid)) return pw->pw_name;
  return "uid" + std::to_string(uid);
}
uid_t callerUid() {
  const char* pk = std::getenv("PKEXEC_UID");
  return pk != nullptr ? static_cast<uid_t>(std::strtoul(pk, nullptr, 10)) : getuid();
}
gid_t callerGid() {
  if (const passwd* pw = getpwuid(callerUid())) return pw->pw_gid;
  return callerUid();
}

bool supportedDevicePath(const std::string& d) {
  static const char* pats[] = {"sd", "vd", "xvd", "hd", "nvme", "mmcblk", "loop", "sr"};
  if (d.rfind("/dev/", 0) != 0 || d.size() > 40) return false;
  const std::string n = d.substr(5);
  bool prefixOk = false;
  for (const char* p : pats) if (n.rfind(p, 0) == 0) prefixOk = true;
  if (!prefixOk) return false;
  for (const char c : n) if (!(isalnum(static_cast<unsigned char>(c)))) return false;  // no '/', '.', '-', '..'
  return true;
}

std::string sanitizeLabel(const std::string& l) {
  std::string o;
  for (const char c : l) o += (isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-') ? c : '_';
  while (!o.empty() && (o[0] == '.' || o[0] == '-')) o.erase(0, 1);
  return o.substr(0, 32);
}

int doMount(const std::string& dev, const std::string& mode) {
  const std::string op = "mount";
  if (!supportedDevicePath(dev)) finish(op, 2, "refused: not an internal/removable block device path: " + dev);
  struct stat st {};
  if (lstat(dev.c_str(), &st) != 0 || !S_ISBLK(st.st_mode)) finish(op, 2, "refused: " + dev + " is not a block device");
  const unsigned maj = major(st.st_rdev), min = minor(st.st_rdev);
  for (const MountInfo& m : readMounts()) {
    if (m.maj == maj && m.min == min) finish(op, 2, "refused: " + dev + " is already mounted at " + m.target);
  }
  // System / live-boot / swap devices are never touched.
  {
    std::ifstream sw("/proc/swaps");
    std::string line;
    std::getline(sw, line);
    while (std::getline(sw, line)) {
      std::istringstream l(line);
      std::string path;
      l >> path;
      struct stat ss {};
      if (stat(path.c_str(), &ss) == 0 && S_ISBLK(ss.st_mode) && ss.st_rdev == st.st_rdev) finish(op, 2, "refused: " + dev + " is in use as swap");
    }
  }
  std::string type;
  if (run({"/usr/sbin/blkid", "-p", "-o", "value", "-s", "TYPE", dev}, &type) != 0 || type.empty()) finish(op, 2, "No recognised filesystem on " + dev + ". Nothing was changed (SCREW OS never formats drives automatically).");
  while (!type.empty() && (type.back() == '\n' || type.back() == ' ')) type.pop_back();
  static const std::map<std::string, std::string> allowed = {{"ext2", "ext2"}, {"ext3", "ext3"}, {"ext4", "ext4"}, {"btrfs", "btrfs"}, {"xfs", "xfs"}, {"vfat", "vfat"}, {"exfat", "exfat"}, {"ntfs", "ntfs"}};
  const auto it = allowed.find(type);
  if (it == allowed.end()) finish(op, 2, "The filesystem '" + type + "' is not supported for mounting here.");
  // Mounted-elsewhere check by "is this device the source of a critical mount": covered by the maj:min test above (the system partitions are mounted).
  std::string label, uuid;
  run({"/usr/sbin/blkid", "-p", "-o", "value", "-s", "LABEL", dev}, &label);
  run({"/usr/sbin/blkid", "-p", "-o", "value", "-s", "UUID", dev}, &uuid);
  for (std::string* x : {&label, &uuid}) while (!x->empty() && (x->back() == '\n')) x->pop_back();
  std::string name = sanitizeLabel(label);
  if (name.empty()) name = sanitizeLabel(uuid);
  if (name.empty()) name = sanitizeLabel(dev.substr(5));
  if (name.empty()) name = "drive";
  bool ro = mode == "ro";
  if (mode.empty()) ro = type == "ntfs";  // NTFS volumes usually belong to Windows: read-only unless the user explicitly asks to write
  std::string ctl;
  if (run({"/usr/sbin/blockdev", "--getro", dev}, &ctl) == 0 && ctl.rfind("1", 0) == 0) ro = true;
  const std::string base = P("/media/" + callerName());
  std::error_code ec;
  fs::create_directories(base, ec);
  chmod(base.c_str(), 0755);
  std::string mnt = base + "/" + name;
  for (int i = 2; fs::exists(mnt, ec) && i < 100; ++i) {
    bool used = false;
    for (const MountInfo& m : readMounts()) if (m.target == mnt) used = true;
    if (!used && fs::is_empty(mnt, ec)) break;  // reuse an empty leftover folder
    mnt = base + "/" + name + "-" + std::to_string(i);
  }
  if (!fs::exists(mnt, ec) && mkdir(mnt.c_str(), 0755) != 0) finish(op, 1, "cannot create the mount folder " + mnt);
  std::string fstype = it->second, opts = "nosuid,nodev";
  const std::string owner = "uid=" + std::to_string(callerUid()) + ",gid=" + std::to_string(callerGid());
  if (type == "vfat") opts += "," + owner + ",umask=0022,utf8=1";
  else if (type == "exfat") opts += "," + owner + ",umask=0022";
  else if (type == "ntfs") {
    bool ntfs3 = false;
    std::ifstream pf("/proc/filesystems");
    std::string l;
    while (std::getline(pf, l)) if (l.find("ntfs3") != std::string::npos) ntfs3 = true;
    if (ntfs3) { fstype = "ntfs3"; opts += "," + owner + ",umask=0022"; }
    else if (access("/sbin/mount.ntfs-3g", X_OK) == 0 || access("/usr/sbin/mount.ntfs-3g", X_OK) == 0 || access("/usr/bin/ntfs-3g", X_OK) == 0) { fstype = "ntfs-3g"; opts += "," + owner + ",umask=0022"; }
    else { rmdir(mnt.c_str()); finish(op, 1, "No NTFS driver is available. Install ntfs-3g from Settings > Drives."); }
  }
  opts += ro ? ",ro" : ",rw";
  audit(op + " " + dev + " (" + type + ") -> " + mnt + (ro ? " ro" : " rw") + " requested");
  if (g_simulate) { rmdir(mnt.c_str()); std::cout << "simulated: mount -t " << fstype << " -o " << opts << " " << dev << " " << mnt << "\n"; finish(op, 0, "simulated " + dev); }
  const int rc = run({"/usr/bin/mount", "-t", fstype, "-o", opts, "--", dev, mnt});
  if (rc != 0) {
    rmdir(mnt.c_str());
    finish(op, 1, "mount failed (exit " + std::to_string(rc) + "). The volume may be damaged, in use, hibernated (Windows Fast Startup) or the driver may be missing.");
  }
  std::cout << "MOUNTED " << mnt << "\n";
  finish(op, 0, dev + " at " + mnt);
}

int doUmount(const std::string& target) {
  const std::string op = "umount";
  const std::string base = P("/media/" + callerName()) + "/";
  if (target.rfind(base, 0) != 0 || target.size() <= base.size() || target.find("..") != std::string::npos || target.find('/', base.size()) != std::string::npos)
    finish(op, 2, "refused: only drives mounted under " + base + " can be unmounted here");
  struct stat ls {};
  if (lstat(target.c_str(), &ls) != 0 || !S_ISDIR(ls.st_mode)) finish(op, 2, "refused: not a mount folder");
  bool mounted = false;
  for (const MountInfo& m : readMounts()) if (m.target == target) mounted = true;
  if (!mounted) finish(op, 2, "refused: " + target + " is not a mounted drive");
  audit(op + " " + target + " requested");
  if (g_simulate) { std::cout << "simulated: umount " << target << "\n"; finish(op, 0, "simulated " + target); }
  sync();
  const int rc = run({"/usr/bin/umount", "--", target});
  if (rc != 0) finish(op, 1, "umount failed (exit " + std::to_string(rc) + "): the drive is probably still in use; close programs using it and try again");
  rmdir(target.c_str());  // only removes the (now empty) folder we created
  finish(op, 0, target);
}


// ---- firewall (nftables) -----------------------------------------------------------------------------------------------------
// One table "inet screw_fw" with a default-deny inbound chain. State lives in two world-readable files so the unprivileged UI can show
// it without root: /var/lib/screw/firewall.enabled (marker) and /etc/screw/firewall.ports ("tcp 22" lines). screw-firewall.service
// re-applies /etc/screw/firewall.nft at boot when the marker exists.
bool validPort(const std::string& proto, const std::string& port) {
  if (proto != "tcp" && proto != "udp") return false;
  if (port.empty() || port.size() > 5) return false;
  for (char c : port) if (c < '0' || c > '9') return false;
  const int n = std::stoi(port);
  return n >= 1 && n <= 65535;
}

std::vector<std::string> readPorts() {
  std::vector<std::string> out;
  std::ifstream f(P("/etc/screw/firewall.ports"));
  std::string l;
  while (std::getline(f, l)) {
    const auto sp = l.find(' ');
    if (sp != std::string::npos && validPort(l.substr(0, sp), l.substr(sp + 1))) out.push_back(l);
  }
  return out;
}

std::string rulesetText(const std::vector<std::string>& ports) {
  std::string t = "add table inet screw_fw\ndelete table inet screw_fw\ntable inet screw_fw {\n  chain input {\n    type filter hook input priority 0; policy drop;\n"
                  "    ct state established,related accept\n    ct state invalid drop\n    iifname \"lo\" accept\n"
                  "    meta l4proto icmp accept\n    meta l4proto ipv6-icmp accept\n    udp sport 67 udp dport 68 accept\n    udp sport 547 udp dport 546 accept\n";
  for (const auto& p : ports) { const auto sp = p.find(' '); t += "    " + p.substr(0, sp) + " dport " + p.substr(sp + 1) + " accept\n"; }
  t += "  }\n}\n";
  return t;
}

int firewallApply(bool on) {
  const fs::path marker = P("/var/lib/screw/firewall.enabled");
  std::error_code ec;
  if (on) {
    if (!writeFile(P("/etc/screw/firewall.nft"), rulesetText(readPorts()), 0644)) return 1;
    if (!g_simulate && run({"/usr/sbin/nft", "-f", P("/etc/screw/firewall.nft")}) != 0) return 1;
    if (!writeFile(marker, "1\n", 0644)) return 1;
    return 0;
  }
  if (!g_simulate) {
    // "add" first so "delete" cannot fail when the table is absent.
    const fs::path tmp = P("/etc/screw/firewall-off.nft");
    if (!writeFile(tmp, "add table inet screw_fw\ndelete table inet screw_fw\n", 0644)) return 1;
    const int rc = run({"/usr/sbin/nft", "-f", tmp.string()});
    fs::remove(tmp, ec);
    if (rc != 0) return 1;
  }
  fs::remove(marker, ec);
  return 0;
}

int firewallPort(bool add, const std::string& proto, const std::string& port) {
  if (!validPort(proto, port)) finish("firewall-port", 2, "invalid protocol or port (refused)");
  const std::string entry = proto + " " + std::to_string(std::stoi(port));
  auto ports = readPorts();
  const auto it = std::find(ports.begin(), ports.end(), entry);
  if (add) {
    if (it != ports.end()) return 0;
    if (ports.size() >= 64) finish("firewall-port", 2, "too many rules (limit 64)");
    ports.push_back(entry);
  } else {
    if (it == ports.end()) return 0;
    ports.erase(it);
  }
  std::string text;
  for (const auto& p : ports) text += p + "\n";
  if (!writeFile(P("/etc/screw/firewall.ports"), text, 0644)) return 1;
  if (fs::exists(P("/var/lib/screw/firewall.enabled"))) return firewallApply(true);  // re-apply with the new list
  return 0;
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
  if (op == "mount") {
    if (a.size() < 2 || a.size() > 3 || (a.size() == 3 && a[2] != "ro" && a[2] != "rw")) finish(op, 2, "usage: mount DEVICE [ro|rw]");
    doMount(a[1], a.size() == 3 ? a[2] : std::string());
  }
  if (op == "umount") {
    if (a.size() != 2) finish(op, 2, "usage: umount MOUNTPOINT");
    doUmount(a[1]);
  }
  if (op == "firewall-set") {
    if (a.size() != 2 || (a[1] != "on" && a[1] != "off")) finish(op, 2, "usage: firewall-set on|off");
    audit("firewall-set " + a[1] + " requested");
    const int rc = firewallApply(a[1] == "on");
    finish(op + " " + a[1], rc, rc == 0 ? "" : "nft failed");
  }
  if (op == "firewall-port") {
    if (a.size() != 4 || (a[1] != "add" && a[1] != "del")) finish(op, 2, "usage: firewall-port add|del tcp|udp PORT");
    const int rc = firewallPort(a[1] == "add", a[2], a[3]);
    finish(op + " " + a[1] + " " + a[2] + " " + a[3], rc, rc == 0 ? "" : "failed");
  }
  if (op == "apt-upgrade") {
    if (a.size() != 1) finish(op, 2, "unexpected arguments");
    audit("apt-upgrade requested");
    std::vector<std::string> cmd = {"/usr/bin/apt-get"};
    if (g_simulate) cmd.push_back("-s");
    cmd.insert(cmd.end(), {"-y", "-o", "Dpkg::Options::=--force-confold", "upgrade"});
    const int rc = run(cmd);
    finish(op, rc == 0 ? 0 : 1, rc == 0 ? "" : "apt-get exit " + std::to_string(rc));
  }
  if (op == "wine32-setup") {
    // Enables the i386 architecture and installs 32-bit Wine from Ubuntu's own repositories (needed for 32-bit Windows programs).
    if (a.size() != 1) finish(op, 2, "unexpected arguments");
    audit("wine32-setup requested");
    int rc = 0;
    if (g_simulate) { std::cout << "simulated: dpkg --add-architecture i386; apt-get update; apt-get install wine32:i386\n"; finish(op, 0, "simulated"); }
    if (run({"/usr/bin/dpkg", "--add-architecture", "i386"}) != 0) rc = 1;
    if (rc == 0 && run({"/usr/bin/apt-get", "update"}) != 0) rc = 1;
    if (rc == 0 && run({"/usr/bin/apt-get", "-y", "install", "--no-install-recommends", "wine32:i386"}) != 0) rc = 1;
    finish(op, rc, rc == 0 ? "wine32 installed" : "failed");
  }
  if (op == "deb-install" || op == "snap-install") {
    if (a.size() != 2) finish(op, 2, "expected exactly one file path");
    const bool deb = op == "deb-install";
    std::string staged, err;
    if (!stagePackage(a[1], deb ? std::string("!<arch>\ndebian-binary") : std::string("hsqs"), deb ? ".deb" : ".snap", &staged, &err)) finish(op, 2, "refused: " + err);
    audit(op + " " + a[1] + " requested");
    std::vector<std::string> cmd;
    if (deb) {
      cmd = {"/usr/bin/apt-get"};
      if (g_simulate) cmd.push_back("-s");
      cmd.insert(cmd.end(), {"-y", "-o", "Dpkg::Options::=--force-confold", "install", "--no-install-recommends", staged});
    } else {
      if (g_simulate) { unlink(staged.c_str()); finish(op, 0, "simulated (staged and validated " + a[1] + ")"); }
      cmd = {"/usr/bin/snap", "install", "--dangerous", staged};
    }
    const int rc = run(cmd);
    unlink(staged.c_str());
    finish(op, rc == 0 ? 0 : 1, rc == 0 ? a[1] : "exit " + std::to_string(rc) + " for " + a[1]);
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
