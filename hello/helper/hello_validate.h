#pragma once
// Validation shared by the privileged helper and the Setup Assistant UI. Pure functions, no I/O (except zone file check
// which takes the zoneinfo directory as a parameter). Everything the helper accepts from the unprivileged app goes through here.
#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <string>
#include <string_view>

namespace screw::hello {

inline bool isLower(char c) { return c >= 'a' && c <= 'z'; }
inline bool isDigit(char c) { return c >= '0' && c <= '9'; }
inline bool isAlnum(char c) { return isLower(c) || isDigit(c) || (c >= 'A' && c <= 'Z'); }

inline bool validUsername(std::string_view u) {
  if (u.empty() || u.size() > 31) return false;
  if (!(isLower(u[0]) || u[0] == '_')) return false;
  for (const char c : u)
    if (!(isLower(c) || isDigit(c) || c == '_' || c == '-')) return false;
  static const char* reserved[] = {"root", "screw", "screw-hello", "daemon", "bin", "sys", "sync", "games", "man", "lp", "mail", "news", "uucp", "proxy",
                                   "www-data", "backup", "list", "irc", "nobody", "systemd-network", "systemd-resolve", "sshd", "messagebus", "polkitd"};
  for (const char* r : reserved)
    if (u == r) return false;
  return true;
}

/// Why a user name is unacceptable, for the UI ("" when fine).
inline std::string usernameProblem(std::string_view u) {
  if (u.empty()) return "Enter a user name.";
  if (u.size() > 31) return "Use at most 31 characters.";
  if (!(isLower(u[0]) || u[0] == '_')) return "Start with a lowercase letter.";
  for (const char c : u)
    if (!(isLower(c) || isDigit(c) || c == '_' || c == '-')) return "Use only lowercase letters, digits, - and _.";
  if (!validUsername(u)) return "That name is reserved.";
  return {};
}

inline bool hasControl(std::string_view s) {
  return std::any_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
}

/// Full name goes into the GECOS field: no ':' (field separator), ',' (sub-field) or control characters.
inline bool validFullName(std::string_view n) {
  return !n.empty() && n.size() <= 64 && !hasControl(n) && n.find(':') == std::string_view::npos && n.find(',') == std::string_view::npos &&
         n.find('=') == std::string_view::npos && n.front() != ' ' && n.back() != ' ';
}

inline bool validHostname(std::string_view h) {
  if (h.empty() || h.size() > 63 || h.front() == '-' || h.back() == '-') return false;
  return std::all_of(h.begin(), h.end(), [](char c) { return isAlnum(c) || c == '-'; });
}

inline bool validPassword(std::string_view p) { return p.size() >= 8 && p.size() <= 128 && !hasControl(p); }

/// 0 (very weak) .. 4 (strong). Length and character variety; common weak patterns are penalised. Advisory only.
inline int passwordStrength(std::string_view p) {
  if (p.size() < 8) return p.empty() ? 0 : 1;
  int classes = 0;
  bool lo = false, up = false, di = false, sy = false;
  for (const char c : p) {
    if (isLower(c)) lo = true;
    else if (c >= 'A' && c <= 'Z') up = true;
    else if (isDigit(c)) di = true;
    else sy = true;
  }
  classes = lo + up + di + sy;
  int score = (p.size() >= 12 ? 2 : 1) + (classes >= 3 ? 1 : 0) + (classes == 4 || p.size() >= 16 ? 1 : 0);
  std::string lower(p);
  std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  for (const char* weak : {"password", "12345678", "qwerty", "letmein", "screwos", "admin"})
    if (lower.find(weak) != std::string::npos) score = std::min(score, 1);
  return std::clamp(score, 1, 4);
}

inline bool validLocale(std::string_view l) {
  // ll[l]_CC.UTF-8 with an optional @modifier
  size_t i = 0;
  auto lowers = [&](size_t lo, size_t hi) { size_t n = 0; while (i < l.size() && isLower(l[i]) && n < hi) { ++i; ++n; } return n >= lo; };
  if (!lowers(2, 3)) return false;
  if (i < l.size() && l[i] == '_') {
    ++i;
    size_t n = 0;
    while (i < l.size() && l[i] >= 'A' && l[i] <= 'Z' && n < 2) { ++i; ++n; }
    if (n != 2) return false;
  }
  if (l.substr(i, 6) != ".UTF-8") return false;
  i += 6;
  if (i == l.size()) return true;
  if (l[i] != '@') return false;
  ++i;
  size_t n = 0;
  while (i < l.size() && isLower(l[i])) { ++i; ++n; }
  return n > 0 && n <= 16 && i == l.size();
}

inline bool validTimezoneName(std::string_view z) {
  if (z.empty() || z.size() > 64 || z.front() == '/' || z.find("..") != std::string_view::npos) return false;
  return std::all_of(z.begin(), z.end(), [](char c) { return isAlnum(c) || c == '/' || c == '_' || c == '-' || c == '+'; });
}

inline bool validKeyboardLayout(std::string_view k) {  // xkb layout/variant names, e.g. "us", "de", "latam", "intl"
  return !k.empty() && k.size() <= 24 && std::all_of(k.begin(), k.end(), [](char c) { return isLower(c) || isDigit(c) || c == '_' || c == '-'; });
}

inline bool validHexColor(std::string_view c) {
  if (c.size() != 7 || c[0] != '#') return false;
  return std::all_of(c.begin() + 1, c.end(), [](char x) { return isDigit(x) || (x >= 'a' && x <= 'f') || (x >= 'A' && x <= 'F'); });
}

inline bool validDesktopId(std::string_view d) {
  if (d.size() < 9 || d.size() > 120 || d.substr(d.size() - 8) != ".desktop") return false;
  return std::all_of(d.begin(), d.end(), [](char c) { return isAlnum(c) || c == '.' || c == '_' || c == '-'; });
}

inline bool validWallpaper(std::string_view w) {
  if (w == "gradient:ember" || w == "gradient:aurora" || w == "gradient:graphite") return true;
  return w.substr(0, 7) == "solid:#" && validHexColor(w.substr(6));
}

/// The user-config preferences the Setup Assistant may set, with their validators ("" = accepted). Anything else is refused.
inline bool validPref(std::string_view key, std::string_view v) {
  auto in = [&](std::initializer_list<const char*> opts) { return std::any_of(opts.begin(), opts.end(), [&](const char* o) { return v == o; }); };
  if (key == "theme.mode") return in({"light", "dark"});
  if (key == "theme.accent") return validHexColor(v);
  if (key == "theme.wallpaper") return validWallpaper(v);
  if (key == "theme.font_size") return v.size() <= 2 && !v.empty() && std::all_of(v.begin(), v.end(), isDigit) && std::stoi(std::string(v)) >= 8 && std::stoi(std::string(v)) <= 20;
  if (key == "theme.reduced_graphics" || key == "motion.enabled" || key == "motion.reduced" || key == "theme.ui_sounds") return in({"true", "false"});
  if (key == "clock.format") return in({"12", "24"});
  if (key == "default.browser" || key == "default.office") return validDesktopId(v);
  return false;
}

}  // namespace screw::hello
