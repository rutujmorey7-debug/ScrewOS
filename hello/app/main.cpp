// screw-hello: SCREW OS first-boot Setup Assistant (unprivileged). The account and system settings are created by
// /usr/libexec/screw-hello-helper through pkexec; this program never runs as root.
#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QScreen>
#include <QTimer>
#include <cstdio>

#include "wizard.h"

using namespace screw::hello;

namespace {
int g_fail = 0;
void check(bool ok, const char* what) {
  std::printf("%s - %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++g_fail;
}

int smoke(QApplication& app, const QString& outDir) {
  QDir().mkpath(outDir);
  Wizard w;
  w.setNoTransitions(true);
  const QString helper = qEnvironmentVariable("SCREW_HELLO_HELPER");
  if (helper.isEmpty()) { std::puts("FAIL - SCREW_HELLO_HELPER must point to a test helper wrapper"); return 1; }
  w.setHelperCommand(helper, {"apply"});
  w.resize(1280, 800);
  w.show();
  app.processEvents();
  auto shot = [&](const char* name) { app.processEvents(); w.grab().save(outDir + "/" + name + ".png"); };

  check(w.pageCount() == 9, "nine pages");
  check(w.nextProblem().isEmpty(), "welcome page can continue");
  shot("01-welcome");
  w.showAccessibility();
  check(w.current() == 5, "accessibility shortcut opens the accessibility page");
  w.draft().fontSize = 13;
  w.draft().reducedMotion = true;
  w.refreshLook();
  check(!w.look().animations && w.look().basePt == 17, "text size and reduced motion apply live");
  shot("02-accessibility-large");
  w.next();
  check(w.current() == 0, "Continue after the shortcut returns to the welcome page");
  w.draft().fontSize = 9;
  w.draft().reducedMotion = false;
  w.refreshLook();
  w.next();
  check(w.current() == 1, "region page");
  shot("03-region");
  w.next();
  check(w.current() == 2 && w.page(2)->skippable(), "network page is skippable (offline allowed)");
  shot("04-network");
  w.skip();
  check(w.current() == 3, "skipping the network goes to the account page");
  check(!w.nextProblem().isEmpty(), "account page blocks an empty form");
  w.testFillAccount("Test Person", "testuser", "Corr3ct-Horse-Battery", "different-Pass-1");
  check(w.nextProblem().contains("do not match"), "mismatching passwords are caught");
  w.testFillAccount("Test Person", "root", "Corr3ct-Horse-Battery", "Corr3ct-Horse-Battery");
  check(!w.nextProblem().isEmpty(), "reserved user name is refused");
  w.testFillAccount("Test Person", "testuser", "short", "short");
  check(!w.nextProblem().isEmpty(), "short password is refused");
  w.testFillAccount("Test Person", "testuser", "Corr3ct-Horse-Battery", "Corr3ct-Horse-Battery");
  check(w.nextProblem().isEmpty(), "valid account is accepted");
  shot("05-account");
  w.next();
  shot("06-privacy");
  w.next();
  w.next();
  w.draft().mode = "dark";
  w.draft().accent = "#7a5cff";
  w.refreshLook();
  shot("08-appearance-dark");
  w.next();
  shot("09-apps");
  w.next();
  check(w.current() == 8, "final page");
  shot("10-final");

  QEventLoop loop;
  bool ok = false;
  QObject::connect(&w, &Wizard::setupFinished, &loop, [&](bool good) { ok = good; loop.quit(); });
  QTimer::singleShot(60000, &loop, &QEventLoop::quit);
  w.next();
  loop.exec();
  check(ok, qPrintable("helper applied the setup " + w.applyError()));
  check(w.finished() && w.draft().password.isEmpty(), "password dropped from memory after success");
  shot("11-done");
  std::puts(g_fail == 0 ? "HELLO SMOKE OK" : "HELLO SMOKE FAILED");
  return g_fail == 0 ? 0 : 1;
}
}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  app.setApplicationName("screw-hello");
  const QStringList args = app.arguments();
  if (args.size() == 3 && args[1] == "--smoke") return smoke(app, args[2]);

  // Never show the assistant on a system that is already set up (or has users) unless forced for development.
  if (!args.contains("--force")) {
    QProcess p;
    p.start(qEnvironmentVariable("SCREW_HELLO_STATUS_HELPER", "/usr/libexec/screw-hello-helper"), {"status"});
    if (p.waitForFinished(5000) && p.exitCode() == 0 && QString::fromUtf8(p.readAllStandardOutput()).trimmed() == "done") return 0;
  }
  Wizard w;
  const QString helper = qEnvironmentVariable("SCREW_HELLO_HELPER");  // development override; the wizard has no extra privileges
  if (!helper.isEmpty()) w.setHelperCommand(helper, {"apply"});
  QObject::connect(&w, &Wizard::setupFinished, &app, [&](bool ok) {
    if (ok && w.finished()) QTimer::singleShot(0, &app, &QApplication::quit);
  });
  w.setWindowTitle("SCREW OS Setup");
  w.showFullScreen();
  return app.exec();
}
