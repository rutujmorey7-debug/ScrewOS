// Volume control: output parsing and the real command path, using fake wpctl/amixer scripts (no sound hardware needed).
// Nothing here says anything about real audio devices.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>
#include <chrono>
#include <functional>
#include <thread>

#include "test_framework.h"
#include "volume_control.h"

using screw::shell::VolumeControl;

namespace {

QCoreApplication& app() {
  static int argc = 1;
  static char name[] = "test_volume_control";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  return *a;
}

bool waitFor(const std::function<bool()>& pred, int ms = 5000) {
  app();
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (pred()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return pred();
}

QString writeScript(const QString& dir, const QString& name, const QString& body) {
  const QString path = dir + "/" + name;
  QFile f(path);
  f.open(QIODevice::WriteOnly);
  f.write(("#!/bin/sh\n" + body).toUtf8());
  f.close();
  f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  return path;
}

QString readFile(const QString& path) {
  QFile f(path);
  return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

}  // namespace

SCREW_TEST(parse_wpctl) {
  auto a = VolumeControl::parseWpctl("Volume: 0.45\n");
  CHECK(a.has_value());
  CHECK_EQ(a->percent, 45);
  CHECK(!a->muted);
  auto b = VolumeControl::parseWpctl("Volume: 0.00 [MUTED]\n");
  CHECK(b.has_value());
  CHECK(b->muted);
  auto c = VolumeControl::parseWpctl("Volume: 1.00\n");
  CHECK_EQ(c->percent, 100);
  CHECK(!VolumeControl::parseWpctl("").has_value());
  CHECK(!VolumeControl::parseWpctl("Could not connect to PipeWire").has_value());
}

SCREW_TEST(parse_amixer) {
  const QString out =
      "Simple mixer control 'Master',0\n  Capabilities: pvolume pswitch\n  Front Left: Playback 40000 [61%] [on]\n  Front Right: Playback 40000 [61%] [on]\n";
  auto a = VolumeControl::parseAmixer(out);
  CHECK(a.has_value());
  CHECK_EQ(a->percent, 61);
  CHECK(!a->muted);
  auto b = VolumeControl::parseAmixer("  Mono: Playback 10 [20%] [off]\n");
  CHECK(b->muted);
  CHECK_EQ(b->percent, 20);
  CHECK(!VolumeControl::parseAmixer("amixer: Unable to find simple control 'Master',0").has_value());
}

SCREW_TEST(no_tools_means_unavailable_not_invented) {
  app();
  const QByteArray oldPath = qgetenv("PATH");
  qputenv("PATH", "/nonexistent");
  VolumeControl v;
  qputenv("PATH", oldPath);
  CHECK(!v.available());
  CHECK(!v.known());
  v.refresh();
  v.setPercent(50);  // must be harmless
  v.toggleMute();
  CHECK(!v.known());
}

SCREW_TEST(wpctl_backend_reads_sets_and_reads_back) {
  app();
  QTemporaryDir dir;
  CHECK(dir.isValid());
  const QString d = dir.path();
  { QFile f(d + "/state"); f.open(QIODevice::WriteOnly); f.write("0.30\n"); }
  const QString wp = writeScript(d, "wpctl",
                                 "echo \"$@\" >> " + d + "/log\n"
                                 "if [ \"$1\" = get-volume ]; then echo \"Volume: $(cat " + d + "/state)\"; fi\n"
                                 "if [ \"$1\" = set-volume ]; then echo \"$3\" > " + d + "/state; fi\n"
                                 "if [ \"$1\" = set-mute ]; then echo \"0.30 [MUTED]\" > " + d + "/state; fi\n");
  VolumeControl v(wp, "/nonexistent/amixer");
  CHECK(v.available());
  CHECK(v.backend() == "wpctl");
  CHECK(!v.known());
  v.refresh();
  CHECK(waitFor([&] { return v.known(); }));
  CHECK_EQ(v.state().percent, 30);
  v.setPercent(70);
  CHECK(waitFor([&] { return v.state().percent == 70; }));
  CHECK(readFile(d + "/log").contains("set-volume @DEFAULT_AUDIO_SINK@ 0.70"));
  v.setPercent(250);  // clamped
  CHECK(waitFor([&] { return v.state().percent == 100; }));
  v.toggleMute();
  CHECK(waitFor([&] { return v.state().muted; }));
}

SCREW_TEST(rapid_changes_end_at_the_last_value) {
  app();
  QTemporaryDir dir;
  const QString d = dir.path();
  { QFile f(d + "/state"); f.open(QIODevice::WriteOnly); f.write("0.10\n"); }
  const QString wp = writeScript(d, "wpctl",
                                 "if [ \"$1\" = get-volume ]; then echo \"Volume: $(cat " + d + "/state)\"; fi\n"
                                 "if [ \"$1\" = set-volume ]; then sleep 0.05; echo \"$3\" > " + d + "/state; fi\n");
  VolumeControl v(wp, {});
  for (int p : {20, 30, 40, 55, 80}) v.setPercent(p);
  CHECK(waitFor([&] { return v.known() && v.state().percent == 80; }));
}

SCREW_TEST(amixer_backend_when_no_wpctl) {
  app();
  QTemporaryDir dir;
  const QString d = dir.path();
  const QString am = writeScript(d, "amixer",
                                 "echo \"$@\" >> " + d + "/log\n"
                                 "echo '  Front Left: Playback 1 [35%] [on]'\n");
  const QByteArray oldPath = qgetenv("PATH");
  qputenv("PATH", "/nonexistent");
  VolumeControl v({}, am);
  qputenv("PATH", oldPath);
  CHECK(v.backend() == "amixer");
  v.refresh();
  CHECK(waitFor([&] { return v.known(); }));
  CHECK_EQ(v.state().percent, 35);
  v.setPercent(60);
  CHECK(waitFor([&] { return readFile(d + "/log").contains("sset Master 60%"); }));
}

SCREW_TEST(failing_tool_leaves_volume_unknown) {
  app();
  QTemporaryDir dir;
  const QString wp = writeScript(dir.path(), "wpctl", "echo 'boom' >&2; exit 1\n");
  VolumeControl v(wp, {});
  v.refresh();
  waitFor([&] { return false; }, 300);
  CHECK(!v.known());
}
