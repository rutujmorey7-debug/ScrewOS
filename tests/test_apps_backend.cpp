// Apps: desktop entries, default applications (mimeapps.list), autostart and safe uninstall planning.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <chrono>
#include <functional>
#include <thread>

#include "settings/app_entries.h"
#include "settings/app_uninstall.h"
#include "settings/autostart.h"
#include "test_framework.h"

using namespace screw::settings;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_apps_backend";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  (void)a;
}
bool waitFor(const std::function<bool()>& pred, int ms = 6000) {
  ensureApp();
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (pred()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
  }
  return pred();
}
void write(const QString& path, const QString& text, bool exec = false) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  f.open(QIODevice::WriteOnly | QIODevice::Truncate);
  f.write(text.toUtf8());
  f.close();
  if (exec) QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner);
}
QString read(const QString& path) {
  QFile f(path);
  return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
QString desktop(const QString& name, const QString& exec, const QString& extra = {}) {
  return "[Desktop Entry]\nType=Application\nName=" + name + "\nExec=" + exec + "\n" + extra;
}
}  // namespace

SCREW_TEST(desktop_files_are_parsed_and_scanned) {
  QTemporaryDir t;
  write(t.path() + "/sys/firefox.desktop", desktop("Firefox", "firefox %u", "Icon=firefox\nMimeType=text/html;x-scheme-handler/http;\nCategories=Network;WebBrowser;\n"));
  write(t.path() + "/sys/hidden.desktop", desktop("Hidden app", "x", "NoDisplay=true\n"));
  write(t.path() + "/sys/notapp.desktop", "[Desktop Entry]\nType=Link\nName=Link\nURL=http://x\n");
  write(t.path() + "/sys/noexec.desktop", "[Desktop Entry]\nType=Application\nName=No exec\n");
  write(t.path() + "/sys/other-section.desktop", "[Desktop Action x]\nName=A\nExec=b\n[Desktop Entry]\nType=Application\nName=Real\nExec=real\n");
  write(t.path() + "/user/firefox.desktop", desktop("My Firefox", "my-firefox"));
  write(t.path() + "/user/mine.desktop", desktop("Mine", "mine"));
  AppEntry e;
  CHECK(parseDesktopFile(t.path() + "/sys/firefox.desktop", &e));
  CHECK(e.id == "firefox.desktop" && e.name == "Firefox" && e.icon == "firefox" && e.mimeTypes.contains("x-scheme-handler/http") && e.categories.contains("WebBrowser"));
  CHECK(!e.startMenu);
  write(t.path() + "/sys/sm.desktop", desktop("Sm", "sm %U", "X-Screw-StartMenu=true\n"));
  CHECK(parseDesktopFile(t.path() + "/sys/sm.desktop", &e) && e.startMenu);
  CHECK(!parseDesktopFile(t.path() + "/sys/notapp.desktop", &e));
  CHECK(!parseDesktopFile(t.path() + "/sys/noexec.desktop", &e));
  CHECK(!parseDesktopFile(t.path() + "/sys/missing.desktop", &e));
  CHECK(parseDesktopFile(t.path() + "/sys/other-section.desktop", &e) && e.name == "Real" && e.exec == "real");
  const auto apps = scanApplications({t.path() + "/user", t.path() + "/sys"}, t.path() + "/user");
  QStringList ids;
  for (const auto& a : apps) ids << a.id;
  CHECK(ids.contains("firefox.desktop") && ids.contains("mine.desktop") && ids.contains("hidden.desktop") && ids.contains("other-section.desktop"));
  CHECK(!ids.contains("notapp.desktop") && !ids.contains("noexec.desktop"));
  for (const auto& a : apps) {
    if (a.id == "firefox.desktop") CHECK(a.name == "My Firefox" && a.userOwned);  // the user's folder wins
    if (a.id == "hidden.desktop") CHECK(a.noDisplay && !a.userOwned);
  }
}

SCREW_TEST(exec_lines_become_argv_without_a_shell) {
  CHECK(execArgv("firefox %u") == QStringList({"firefox"}));
  CHECK(execArgv("/usr/bin/app --flag \"two words\" %F") == QStringList({"/usr/bin/app", "--flag", "two words"}));
  CHECK(execArgv("app --name=100%% %i %c") == QStringList({"app", "--name=100%"}));
  CHECK(execArgv("env A=1 app %k") == QStringList({"env", "A=1", "app"}));
  CHECK(execArgv("").isEmpty() && execArgv("   %u  ").isEmpty());
  // Shell metacharacters stay plain text (no shell is involved when launching).
  CHECK(execArgv("app; rm -rf /") == QStringList({"app;", "rm", "-rf", "/"}));
}

SCREW_TEST(mime_defaults_are_written_safely_and_preserve_the_file) {
  QTemporaryDir t;
  MimeDefaults m(t.path());
  CHECK(m.defaultFor("text/plain").isEmpty());
  QString err;
  CHECK(m.setDefault("text/plain", "gedit.desktop", &err));
  CHECK(m.defaultFor("text/plain") == "gedit.desktop");
  CHECK(read(m.file()) == "[Default Applications]\ntext/plain=gedit.desktop;\n");
  // Existing content is preserved: comments, other sections, other keys.
  write(m.file(), "# my settings\n[Added Associations]\nimage/png=a.desktop;\n\n[Default Applications]\nimage/png=old.desktop;b.desktop;\nvideo/mp4=vlc.desktop;\n\n[Removed Associations]\ntext/html=x.desktop;\n");
  CHECK(m.setDefault("image/png", "b.desktop"));
  CHECK(m.defaultFor("image/png") == "b.desktop");
  const QString after = read(m.file());
  CHECK(after.contains("# my settings") && after.contains("[Added Associations]\nimage/png=a.desktop;") && after.contains("video/mp4=vlc.desktop;") && after.contains("[Removed Associations]\ntext/html=x.desktop;"));
  CHECK(after.contains("image/png=b.desktop;old.desktop;"));  // chosen first, previous choices kept as fallbacks, no duplicates
  // A new key goes at the end of its own section, not into the next one.
  CHECK(m.setDefault("application/pdf", "evince.desktop"));
  const QString s2 = read(m.file());
  CHECK(s2.indexOf("application/pdf=evince.desktop;") > s2.indexOf("[Default Applications]") && s2.indexOf("application/pdf=evince.desktop;") < s2.indexOf("[Removed Associations]"));
  CHECK(m.defaultFor("application/pdf") == "evince.desktop" && m.defaultFor("video/mp4") == "vlc.desktop");
  // File without a Default Applications section gets one.
  write(m.file(), "[Added Associations]\na/b=c.desktop;\n");
  CHECK(m.setDefault("text/html", "ff.desktop"));
  CHECK(read(m.file()).contains("[Added Associations]\na/b=c.desktop;") && m.defaultFor("text/html") == "ff.desktop");
  // Invalid input is refused and the file is untouched.
  const QString before = read(m.file());
  CHECK(!m.setDefault("text/plain\n[Evil]", "x.desktop", &err) && !err.isEmpty());
  CHECK(!m.setDefault("text/plain", "../../bin/sh", &err));
  CHECK(!m.setDefault("text/plain", "x.desktop;y.desktop", &err));
  CHECK(!m.setDefault("nomime", "x.desktop"));
  CHECK(read(m.file()) == before);
  // Candidates for a type, sorted by name, hidden ones excluded.
  QList<AppEntry> apps(3);
  apps[0].id = "b.desktop"; apps[0].name = "Beta"; apps[0].mimeTypes = {"text/plain"};
  apps[1].id = "a.desktop"; apps[1].name = "alpha"; apps[1].mimeTypes = {"text/plain", "image/png"};
  apps[2].id = "h.desktop"; apps[2].name = "Hidden"; apps[2].mimeTypes = {"text/plain"}; apps[2].hidden = true;
  const auto c = MimeDefaults::candidates("text/plain", apps);
  CHECK_EQ(c.size(), 2);
  CHECK(c[0].id == "a.desktop" && c[1].id == "b.desktop");
  CHECK(MimeDefaults::candidates("video/mp4", apps).isEmpty());
}

SCREW_TEST(autostart_lists_overrides_adds_and_removes) {
  QTemporaryDir t;
  const QString user = t.path() + "/user", sys = t.path() + "/sys";
  write(sys + "/nm-applet.desktop", desktop("Network applet", "nm-applet"));
  write(sys + "/gnome-only.desktop", desktop("GNOME only", "g", "OnlyShowIn=GNOME;\n"));
  write(sys + "/off-by-default.desktop", desktop("Off", "off", "X-GNOME-Autostart-enabled=false\n"));
  Autostart as(user, {sys}, {"SCREW"});
  auto find = [&](const QString& id) {
    for (const auto& e : as.list())
      if (e.id == id) return e;
    return AutostartEntry{};
  };
  CHECK(find("nm-applet.desktop").enabled && find("nm-applet.desktop").system);
  CHECK(!find("off-by-default.desktop").enabled);
  // Turning a system entry off writes a user-level override; the system file is untouched.
  const QString sysBefore = read(sys + "/nm-applet.desktop");
  CHECK(as.setEnabled("nm-applet.desktop", false).isEmpty());
  CHECK(!find("nm-applet.desktop").enabled);
  CHECK(read(user + "/nm-applet.desktop").contains("Hidden=true"));
  CHECK(read(sys + "/nm-applet.desktop") == sysBefore);
  CHECK(as.setEnabled("nm-applet.desktop", true).isEmpty());
  CHECK(find("nm-applet.desktop").enabled && !QFile::exists(user + "/nm-applet.desktop"));
  // Add an application, switch it off and on, remove it.
  AppEntry app;
  app.id = "tool.desktop"; app.name = "Tool"; app.exec = "tool --x %U"; app.icon = "tool";
  CHECK(as.add(app).isEmpty());
  CHECK(find("tool.desktop").enabled && !find("tool.desktop").system && find("tool.desktop").exec == "tool --x %U");
  CHECK(as.setEnabled("tool.desktop", false).isEmpty() && !find("tool.desktop").enabled);
  CHECK(as.setEnabled("tool.desktop", true).isEmpty() && find("tool.desktop").enabled);
  CHECK(as.remove("tool.desktop").isEmpty() && find("tool.desktop").id.isEmpty());
  // System entries cannot be removed; bad ids and unknown entries are refused.
  CHECK(!as.remove("nm-applet.desktop").isEmpty() && QFile::exists(sys + "/nm-applet.desktop"));
  CHECK(!as.setEnabled("../../etc/passwd.desktop", false).isEmpty());
  CHECK(!as.setEnabled("nope.desktop", false).isEmpty());
  CHECK(!as.remove("a/b.desktop").isEmpty());
  AppEntry bad = app;
  bad.id = "../evil.desktop";
  CHECK(!as.add(bad).isEmpty());
  bad.id = "ok.desktop"; bad.exec.clear();
  CHECK(!as.add(bad).isEmpty());
  CHECK(!Autostart::validId("x") && !Autostart::validId(".hidden.desktop") && Autostart::validId("a-b_c.desktop"));
}

SCREW_TEST(autostart_commands_follow_the_rules) {
  QTemporaryDir t;
  const QString user = t.path() + "/user", sys = t.path() + "/sys";
  write(sys + "/a.desktop", desktop("A", "/bin/true --a %U"));
  write(sys + "/gnome.desktop", desktop("Gnome", "/bin/true", "OnlyShowIn=GNOME;\n"));
  write(sys + "/notscrew.desktop", desktop("NotScrew", "/bin/true", "NotShowIn=SCREW;\n"));
  write(sys + "/tryexec.desktop", desktop("TryExec", "/bin/true", "TryExec=/definitely/not/installed\n"));
  write(sys + "/screw.desktop", desktop("Screw only", "/bin/true", "OnlyShowIn=SCREW;\n"));
  write(sys + "/disabled.desktop", desktop("Disabled", "/bin/true"));
  write(user + "/disabled.desktop", "[Desktop Entry]\nType=Application\nName=Disabled\nHidden=true\nX-SCREW-Override=true\n");
  write(user + "/mine.desktop", desktop("Mine", "/bin/echo \"hello world\""));
  Autostart as(user, {sys}, {"SCREW"});
  QStringList names;
  QMap<QString, QStringList> argv;
  for (const auto& c : as.commandsToRun()) {
    names << c.name;
    argv[c.name] = c.argv;
  }
  names.sort();
  CHECK(names == QStringList({"A", "Mine", "Screw only"}));
  CHECK(argv["A"] == QStringList({"/bin/true", "--a"}));
  CHECK(argv["Mine"] == QStringList({"/bin/echo", "hello world"}));
}

SCREW_TEST(run_autostart_launches_each_command_once) {
  QTemporaryDir t;
  const QString user = t.path() + "/user";
  write(user + "/one.desktop", desktop("One", "/bin/true 1"));
  write(user + "/two.desktop", desktop("Two", "/bin/true 2"));
  Autostart as(user, {t.path() + "/no-system-autostart"}, {"SCREW"});  // hermetic: never read the host's /etc/xdg
  QList<QStringList> launched;
  const int n = runAutostart(as, [&](const QStringList& argv) {
    launched << argv;
    return argv.contains("2") ? false : true;  // one failing launch is not counted
  });
  CHECK_EQ(launched.size(), 2);
  CHECK_EQ(n, 1);
}

SCREW_TEST(uninstall_parsing_and_protection) {
  CHECK(AppUninstaller::parseOwner("imagemagick-6.q16: /usr/share/applications/display-im6.q16.desktop\n") == "imagemagick-6.q16");
  CHECK(AppUninstaller::parseOwner("firefox:amd64: /usr/share/applications/firefox.desktop") == "firefox");
  CHECK(AppUninstaller::parseOwner("libreoffice-calc, libreoffice-common: /usr/share/applications/x.desktop") == "libreoffice-calc");
  CHECK(AppUninstaller::parseOwner("dpkg-query: no path found matching pattern /x").isEmpty());
  CHECK(AppUninstaller::parseOwner("").isEmpty());
  CHECK(AppUninstaller::validPackage("wlr-randr") && AppUninstaller::validPackage("g++-13") && !AppUninstaller::validPackage("-s") && !AppUninstaller::validPackage("a b") && !AppUninstaller::validPackage("A") && !AppUninstaller::validPackage(""));
  for (const char* p : {"systemd", "libc6", "labwc", "screw-os", "ubuntu-minimal", "linux-image-generic", "pipewire-bin", "network-manager", "bash", "libqt6core6", "pkexec"})
    CHECK(AppUninstaller::isProtected(p));
  CHECK(!AppUninstaller::isProtected("vlc") && !AppUninstaller::isProtected("libreoffice-calc") && !AppUninstaller::isProtected("gimp"));
  // Plans
  auto p = AppUninstaller::parsePlan("vlc", "Reading...\nRemv vlc [3.0]\nRemv vlc-plugin-base [3.0]\n");
  CHECK(p.allowed() && p.removes == QStringList({"vlc", "vlc-plugin-base"}));
  p = AppUninstaller::parsePlan("vlc", "Remv vlc [3.0]\nRemv ubuntu-desktop [1]\n");
  CHECK(!p.allowed() && p.refusal.contains("ubuntu-desktop"));
  p = AppUninstaller::parsePlan("systemd", "Remv systemd [1]\n");
  CHECK(!p.allowed() && p.refusal.contains("part of the system"));
  QString many = "Remv big [1]\n";
  for (int i = 0; i < 9; ++i) many += QString("Remv dep%1 [1]\n").arg(i);
  p = AppUninstaller::parsePlan("big", many);
  CHECK(!p.allowed() && p.refusal.contains("9 other packages"));
  p = AppUninstaller::parsePlan("vlc", "0 upgraded, 0 newly installed, 0 to remove\n");
  CHECK(!p.allowed() && !p.refusal.isEmpty());
  CHECK(!AppUninstaller::parsePlan("-s", "Remv -s [1]").allowed());
}

SCREW_TEST(uninstaller_runs_tools_and_reports_failures) {
  ensureApp();
  QTemporaryDir t;
  const QString log = t.path() + "/log.txt";
  const QString dpkg = t.path() + "/dpkg", apt = t.path() + "/apt-get", pkx = t.path() + "/pkexec";
  write(dpkg, "#!/bin/sh\nif [ \"$2\" = \"--\" ] && [ \"$3\" = /ok.desktop ]; then echo 'vlc: /ok.desktop'; else echo 'dpkg-query: no path found' >&2; exit 1; fi\n", true);
  write(apt, "#!/bin/sh\necho \"apt $@\" >> '" + log + "'\nif [ \"$2\" = remove ] && [ \"$4\" = vlc ]; then echo 'Remv vlc [3.0]'; echo 'Remv vlc-data [3.0]'; else echo 'E: Unable to locate package' >&2; exit 100; fi\n", true);
  write(pkx, "#!/bin/sh\necho \"pkexec $@\" >> '" + log + "'\nif [ \"$FAIL\" = 1 ]; then exit 126; fi\nexit 0\n", true);
  AppUninstaller u({dpkg, apt, pkx});
  CHECK(u.canFindOwner() && u.canPlan() && u.canRemove() && u.missingToolReason().isEmpty());
  QString owner = "?";
  QObject::connect(&u, &AppUninstaller::ownerFound, [&](const QString&, const QString& p) { owner = p; });
  u.findOwner("/ok.desktop");
  CHECK(waitFor([&] { return owner == "vlc"; }));
  owner = "?";
  u.findOwner("/unowned.desktop");
  CHECK(waitFor([&] { return owner.isEmpty(); }));
  UninstallPlan plan;
  bool planned = false;
  QObject::connect(&u, &AppUninstaller::planReady, [&](const UninstallPlan& p) { plan = p; planned = true; });
  u.plan("vlc");
  CHECK(waitFor([&] { return planned; }));
  CHECK(plan.allowed() && plan.removes == QStringList({"vlc", "vlc-data"}));
  CHECK(read(log).contains("apt -s remove -- vlc"));  // simulation first, never the real removal
  CHECK(!read(log).contains("pkexec"));
  planned = false;
  u.plan("nonexistent");
  CHECK(waitFor([&] { return planned; }));
  CHECK(!plan.allowed() && plan.refusal.contains("could not plan"));
  planned = false;
  u.plan("--help");
  CHECK(waitFor([&] { return planned; }));
  CHECK(!plan.allowed());
  // Removal goes through pkexec, only for allowed plans.
  bool done = false, ok = false;
  QString msg;
  QObject::connect(&u, &AppUninstaller::removeFinished, [&](bool o, const QString& m) { ok = o; msg = m; done = true; });
  UninstallPlan good;
  good.package = "vlc";
  good.removes = {"vlc", "vlc-data"};
  QFile::remove(log);
  u.remove(good);
  CHECK(waitFor([&] { return done; }));
  CHECK(ok && read(log).trimmed() == "pkexec " + apt + " remove -y -- vlc");
  done = false;
  qputenv("FAIL", "1");
  u.remove(good);
  CHECK(waitFor([&] { return done; }));
  qunsetenv("FAIL");
  CHECK(!ok && msg.contains("authorisation"));
  done = false;
  QFile::remove(log);
  UninstallPlan refused = AppUninstaller::parsePlan("systemd", "Remv systemd [1]");
  u.remove(refused);
  CHECK(waitFor([&] { return done; }));
  CHECK(!ok && !QFile::exists(log));  // nothing was run
  // Missing tools are reported honestly.
  AppUninstaller none({t.path() + "/nodpkg", t.path() + "/noapt", t.path() + "/nopkexec"});
  CHECK(none.canFindOwner() && none.canPlan());  // explicit paths are trusted; failures surface when run
  const QByteArray oldPath = qgetenv("PATH");
  QTemporaryDir emptyBin;
  qputenv("PATH", emptyBin.path().toUtf8());
  AppUninstaller missing;
  qputenv("PATH", oldPath);
  CHECK(!missing.canRemove() && !missing.canPlan() && missing.missingToolReason().contains("apt-get"));
}

// The Kry Browse launcher shipped in the ISO must be offered in the Start menu and start the browser.
SCREW_TEST(shipped_kry_browse_launcher_is_start_menu_app) {
  const QString dir = QString(SCREW_SOURCE_DIR) + "/config/rootfs/usr/local/share/applications";
  AppEntry e;
  CHECK(parseDesktopFile(dir + "/org.kde.falkon.desktop", &e));
  CHECK(e.name == "Kry Browse" && e.startMenu && !e.noDisplay && !e.terminal);
  CHECK(execArgv(e.exec).value(0) == "kry-browse");
  CHECK(e.mimeTypes.contains("x-scheme-handler/https"));
}
