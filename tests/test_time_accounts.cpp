#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <chrono>
#include <functional>
#include <thread>

#include "settings/accounts_info.h"
#include "settings/time_control.h"
#include "test_framework.h"

using namespace screw::settings;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_time_accounts";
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
struct Fixture {
  QTemporaryDir dir;
  TimeControl::Tools tools;
  QString log;
  Fixture() {
    ensureApp();
    log = dir.path() + "/log";
    write(dir.path() + "/timedatectl", "#!/bin/sh\ncase \"$1\" in show) printf 'Timezone=Europe/Berlin\\nCanNTP=yes\\nNTP=no\\nNTPSynchronized=no\\n';; list-timezones) printf 'Europe/Berlin\\nAsia/Kolkata\\nUTC\\n';; *) echo \"td $@\" >> '" + log + "';; esac\n", true);
    write(dir.path() + "/localectl", "#!/bin/sh\ncase \"$1\" in status) printf '   System Locale: LANG=en_US.UTF-8\\n       VC Keymap: us\\n      X11 Layout: de\\n';; *) echo \"lc $@\" >> '" + log + "';; esac\n", true);
    write(dir.path() + "/locale", "#!/bin/sh\nprintf 'C\\nC.utf8\\nPOSIX\\nde_DE.utf8\\nen_US.utf8\\nen_US.ISO-8859-1\\n'\n", true);
    write(dir.path() + "/pkexec", "#!/bin/sh\necho \"pk $@\" >> '" + log + "'\n[ -n \"$PK_FAIL\" ] && exit 126\nexec \"$@\"\n", true);
    tools = {dir.path() + "/timedatectl", dir.path() + "/localectl", dir.path() + "/locale", dir.path() + "/pkexec"};
  }
};
}  // namespace

SCREW_TEST(time_and_locale_parsing_and_validation) {
  const auto show = TimeControl::parseShow("Timezone=Asia/Kolkata\nNTP=yes\nbroken line\n");
  CHECK(show.value("Timezone") == QString("Asia/Kolkata"));
  CHECK(show.value("NTP") == QString("yes"));
  const auto st = TimeControl::parseLocaleStatus("   System Locale: LANG=de_DE.UTF-8\n       VC Keymap: de-latin1\n      X11 Layout: de\n");
  CHECK(st.value("locale") == QString("de_DE.UTF-8"));
  CHECK(st.value("keymap") == QString("de-latin1"));
  CHECK(st.value("layout") == QString("de"));
  CHECK(TimeControl::parseLocaleStatus("System Locale: n/a\n").value("locale").isEmpty());
  CHECK(TimeControl::parseLocaleList("C\nC.utf8\nPOSIX\nde_DE.utf8\nen_US.UTF-8\nfr_FR.ISO-8859-1\nde_DE.utf8\n") == QStringList({"de_DE.UTF-8", "en_US.UTF-8"}));
  CHECK(TimeControl::validZone("Europe/Berlin") && TimeControl::validZone("America/Argentina/Buenos_Aires") && TimeControl::validZone("UTC"));
  CHECK(!TimeControl::validZone("../etc/passwd") && !TimeControl::validZone("a b") && !TimeControl::validZone("x;rm") && !TimeControl::validZone(""));
  CHECK(TimeControl::validLocale("en_US.UTF-8") && TimeControl::validLocale("sr_RS.UTF-8@latin"));
  CHECK(!TimeControl::validLocale("en_US") && !TimeControl::validLocale("en_US.UTF-8;id") && !TimeControl::validLocale("LANG=x"));
  CHECK(TimeControl::authorisationMessage(126, "").contains("authorisation"));
}

SCREW_TEST(time_control_reads_state_and_applies_changes_through_pkexec) {
  Fixture f;
  TimeControl tc(f.tools, nullptr);
  bool refreshed = false;
  QObject::connect(&tc, &TimeControl::refreshed, [&] { refreshed = true; });
  tc.refresh();
  CHECK(waitFor([&] { return refreshed; }));
  CHECK(tc.timeKnown() && tc.localeKnown());
  CHECK(tc.timezone() == QString("Europe/Berlin"));
  CHECK(tc.canNtp() && !tc.ntp());
  CHECK(tc.timezones() == QStringList({"Europe/Berlin", "Asia/Kolkata", "UTC"}));
  CHECK(tc.systemLocale() == QString("en_US.UTF-8"));
  CHECK(tc.x11Layout() == QString("de"));
  CHECK(tc.installedLocales() == QStringList({"de_DE.UTF-8", "en_US.UTF-8"}));

  QStringList applied, failed;
  QObject::connect(&tc, &TimeControl::applied, [&](const QString& w) { applied << w; });
  QObject::connect(&tc, &TimeControl::failed, [&](const QString& m) { failed << m; });
  tc.setTimezone("Asia/Kolkata");
  tc.setNtp(true);
  tc.setSystemLocale("de_DE.UTF-8");
  CHECK(waitFor([&] { return applied.size() == 3; }));
  const QString log = read(f.log);
  CHECK(log.contains("pk " + f.tools.timedatectl + " set-timezone Asia/Kolkata"));
  CHECK(log.contains("td set-timezone Asia/Kolkata"));
  CHECK(log.contains("td set-ntp true"));
  CHECK(log.contains("lc set-locale LANG=de_DE.UTF-8"));
  // Invalid or unknown values never reach a tool.
  tc.setTimezone("Mars/Base");
  tc.setTimezone("../../etc/shadow");
  tc.setSystemLocale("xx_XX.UTF-8");
  CHECK_EQ(failed.size(), 3);
  CHECK(!read(f.log).contains("Mars"));
}

SCREW_TEST(time_control_reports_missing_services_and_denied_authorisation) {
  ensureApp();
  TimeControl::Tools none{"/nonexistent/timedatectl", "/nonexistent/localectl", "/nonexistent/locale", "/nonexistent/pkexec"};
  TimeControl tc(none, nullptr);
  bool refreshed = false;
  QObject::connect(&tc, &TimeControl::refreshed, [&] { refreshed = true; });
  tc.refresh();
  CHECK(waitFor([&] { return refreshed; }));
  CHECK(!tc.timeKnown() && !tc.localeKnown());
  CHECK(tc.timeReason().contains("not installed") && tc.localeReason().contains("not installed"));
  CHECK(tc.timezones().isEmpty());
  QStringList failed;
  QObject::connect(&tc, &TimeControl::failed, [&](const QString& m) { failed << m; });
  tc.setNtp(true);
  tc.setTimezone("UTC");
  CHECK_EQ(failed.size(), 2);

  // A dead service: the tool exists but fails.
  Fixture f;
  write(f.dir.path() + "/timedatectl", "#!/bin/sh\necho 'Failed to connect to bus' >&2\nexit 1\n", true);
  TimeControl dead(f.tools, nullptr);
  refreshed = false;
  QObject::connect(&dead, &TimeControl::refreshed, [&] { refreshed = true; });
  dead.refresh();
  CHECK(waitFor([&] { return refreshed; }));
  CHECK(!dead.timeKnown() && dead.timeReason().contains("could not be reached") && dead.timeReason().contains("Failed to connect"));
  CHECK(dead.localeKnown());  // independent of timedated

  // Authorisation declined (pkexec exit 126).
  Fixture g;
  TimeControl tc2(g.tools, nullptr);
  refreshed = false;
  QObject::connect(&tc2, &TimeControl::refreshed, [&] { refreshed = true; });
  tc2.refresh();
  CHECK(waitFor([&] { return refreshed; }));
  qputenv("PK_FAIL", "1");
  QStringList f2;
  QObject::connect(&tc2, &TimeControl::failed, [&](const QString& m) { f2 << m; });
  tc2.setTimezone("UTC");
  CHECK(waitFor([&] { return !f2.isEmpty(); }));
  qunsetenv("PK_FAIL");
  CHECK(f2.first().contains("Administrator authorisation was not granted"));
}

SCREW_TEST(accounts_list_only_real_login_users) {
  QTemporaryDir t;
  write(t.path() + "/passwd",
        "root:x:0:0:root:/root:/bin/bash\n"
        "daemon:x:1:1::/usr/sbin:/usr/sbin/nologin\n"
        "alice:x:1000:1000:Alice Example,,,:/home/alice:/bin/bash\n"
        "bob:x:1001:1001::/home/bob:/bin/zsh\n"
        "svc:x:1002:1002::/var/svc:/usr/sbin/nologin\n"
        "ghost:x:1003:1003::/home/ghost:/bin/false\n"
        "nobody:x:65534:65534:nobody:/nonexistent:/usr/sbin/nologin\n"
        "broken line\n");
  write(t.path() + "/group", "root:x:0:\nsudo:x:27:alice\nalice:x:1000:\nbob:x:1001:\nusers:x:100:alice,bob\n");
  const auto list = listAccounts(t.path() + "/passwd", t.path() + "/group");
  CHECK_EQ(list.size(), 2);
  CHECK(list[0].login == QString("alice"));
  CHECK(list[0].displayName == QString("Alice Example"));
  CHECK(list[0].administrator && list[0].home == "/home/alice");
  CHECK(list[1].displayName == QString("bob"));
  CHECK(!list[1].administrator);
  CHECK(groupsOf("alice", t.path() + "/passwd", t.path() + "/group") == QStringList({"alice", "sudo", "users"}));
  CHECK(groupsOf("nobody-here", t.path() + "/passwd", t.path() + "/group").isEmpty());
  CHECK(listAccounts(t.path() + "/missing", t.path() + "/group").isEmpty());
}
