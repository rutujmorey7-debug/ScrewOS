// Display (wlr-randr), audio (wpctl), interface sounds and the tool runner. Parsing is tested with real-format samples;
// command construction, validation and error handling with fake tool scripts that log their arguments.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <chrono>
#include <functional>
#include <thread>

#include "settings/audio_control.h"
#include "settings/display_control.h"
#include "sound_player.h"
#include "test_framework.h"
#include "tool_runner.h"

using namespace screw::settings;
using screw::shell::SoundPlayer;

namespace {
/// Counts emissions of a signal (QtTest's QSignalSpy is not available in this build).
struct Count {
  int n = 0;
  template <class Obj, class Sig>
  Count(Obj* o, Sig sig) { QObject::connect(o, sig, o, [this] { ++n; }); }
  int count() const { return n; }
};
struct Applied {
  QList<QPair<bool, QString>> v;
  template <class Obj, class Sig>
  Applied(Obj* o, Sig sig) { QObject::connect(o, sig, o, [this](bool ok, const QString& e) { v.push_back({ok, e}); }); }
  int count() const { return static_cast<int>(v.size()); }
  bool ok(int i) const { return v[i].first; }
  QString err(int i) const { return v[i].second; }
};
}  // namespace

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_display_sound";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  (void)a;
}
bool waitFor(const std::function<bool()>& pred, int ms = 5000) {
  ensureApp();
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (pred()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
  }
  return pred();
}
QString writeScript(const QString& dir, const QString& name, const QString& body) {
  const QString path = dir + "/" + name;
  QFile f(path);
  f.open(QIODevice::WriteOnly | QIODevice::Truncate);
  f.write(("#!/bin/sh\n" + body + "\n").toUtf8());
  f.close();
  QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner);
  return path;
}
QString readFile(const QString& path) {
  QFile f(path);
  return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

const char* kRandr = R"RR(HDMI-A-1 "Dell Inc. DELL U2720Q (HDMI-A-1)"
  Make: Dell Inc.
  Model: DELL U2720Q
  Serial: ABC123
  Enabled: yes
  Modes:
    3840x2160 px, 60.000000 Hz (preferred)
    2560x1440 px, 59.951000 Hz
    1920x1080 px, 60.000000 Hz (current)
    1920x1080 px, 50.000000 Hz
  Position: 0,0
  Transform: normal
  Scale: 1.000000
  Adaptive Sync: disabled
eDP-1 "Laptop panel"
  Make: (null)
  Model: (null)
  Enabled: yes
  Modes:
    1366x768 px, 60.000000 Hz (preferred, current)
  Position: 1920,0
  Transform: 90
  Scale: 1.500000
)RR";

const char* kStatus = "PipeWire 'pipewire-0' [1.0.5, root@vm, cookie:1]\n"
                      " \xE2\x94\x94\xE2\x94\x80 Clients:\n"
                      "        33. WirePlumber                         [1.0.5, root@vm, pid:12]\n"
                      "\n"
                      "Audio\n"
                      " \xE2\x94\x9C\xE2\x94\x80 Devices:\n"
                      " \xE2\x94\x82      47. Built-in Audio                      [alsa]\n"
                      " \xE2\x94\x82\n"
                      " \xE2\x94\x9C\xE2\x94\x80 Sinks:\n"
                      " \xE2\x94\x82  *   48. Built-in Audio Analog Stereo        [vol: 0.40]\n"
                      " \xE2\x94\x82      52. HDMI Output                         [vol: 1.00 MUTED]\n"
                      " \xE2\x94\x82\n"
                      " \xE2\x94\x9C\xE2\x94\x80 Sink endpoints:\n"
                      " \xE2\x94\x82\n"
                      " \xE2\x94\x9C\xE2\x94\x80 Sources:\n"
                      " \xE2\x94\x82  *   49. Built-in Audio Analog Stereo        [vol: 0.75]\n"
                      " \xE2\x94\x82\n"
                      " \xE2\x94\x94\xE2\x94\x80 Streams:\n"
                      "\n"
                      "Video\n"
                      " \xE2\x94\x9C\xE2\x94\x80 Sinks:\n"
                      " \xE2\x94\x82      99. Not audio                           [vol: 1.00]\n";
}  // namespace

// ---- display -----------------------------------------------------------------------------------

SCREW_TEST(display_parse_reads_outputs_modes_and_state) {
  const auto outs = DisplayControl::parse(kRandr);
  CHECK_EQ(outs.size(), 2);
  CHECK(outs[0].name == "HDMI-A-1");
  CHECK(outs[0].description.contains("U2720Q"));
  CHECK(outs[0].make == "Dell Inc." && outs[0].model == "DELL U2720Q");
  CHECK_EQ(outs[0].modes.size(), 4);
  CHECK(outs[0].currentMode() != nullptr && outs[0].currentMode()->width == 1920 && outs[0].currentMode()->hz == 60.0);
  CHECK(outs[0].modes[0].preferred && !outs[0].modes[0].current);
  CHECK(outs[1].make.isEmpty() && outs[1].model.isEmpty());  // "(null)" is not shown as a value
  CHECK(outs[1].transform == "90" && outs[1].scale == 1.5 && outs[1].x == 1920);
  // A mode without refresh rate (headless compositors) keeps hz = 0.
  const auto h = DisplayControl::parse("HEADLESS-1 \"Headless output 1\"\n  Enabled: yes\n  Modes:\n    1280x720 px (current)\n  Position: 0,0\n  Transform: normal\n  Scale: 1.000000\n");
  CHECK_EQ(h.size(), 1);
  CHECK(h[0].currentMode() != nullptr && h[0].currentMode()->hz == 0);
  CHECK(DisplayControl::parse("").isEmpty());
  CHECK(DisplayControl::parse("   indented garbage first\n").isEmpty());
}

SCREW_TEST(display_control_validates_and_builds_commands) {
  ensureApp();
  QTemporaryDir t;
  QFile(t.path() + "/out.txt").open(QIODevice::WriteOnly);
  QFile fx(t.path() + "/randr.txt");
  fx.open(QIODevice::WriteOnly);
  fx.write(kRandr);
  fx.close();
  const QString log = t.path() + "/log.txt";
  const QString tool = writeScript(t.path(), "wlr-randr", "if [ $# -eq 0 ]; then cat '" + t.path() + "/randr.txt'; else echo \"$@\" >> '" + log + "'; fi");
  DisplayControl dc(tool);
  CHECK(dc.toolInstalled() && !dc.known());
  Count refreshed(&dc, &DisplayControl::refreshed);
  dc.refresh();
  CHECK(waitFor([&] { return dc.known(); }));
  CHECK_EQ(dc.outputs().size(), 2);
  // Refused requests never run the tool.
  CHECK(!dc.setMode("HDMI-A-1", 1234, 567, 60).isEmpty());
  CHECK(!dc.setMode("nope", 1920, 1080, 60).isEmpty());
  CHECK(!dc.setScale("HDMI-A-1", 0.1).isEmpty());
  CHECK(!dc.setScale("HDMI-A-1", 9).isEmpty());
  CHECK(!dc.setTransform("HDMI-A-1", "sideways").isEmpty());
  CHECK(!dc.setPosition("HDMI-A-1", 999999, 0).isEmpty());
  CHECK(!QFile::exists(log));
  // Accepted request: command line is exactly what wlr-randr expects, then state is re-read.
  Applied applied(&dc, &DisplayControl::applied);
  CHECK(dc.setMode("HDMI-A-1", 2560, 1440, 59.951).isEmpty());
  CHECK(waitFor([&] { return applied.count() == 1; }));
  CHECK(applied.ok(0));
  CHECK(readFile(log).trimmed() == "--output HDMI-A-1 --mode 2560x1440@59.951Hz");
  CHECK(waitFor([&] { return refreshed.count() >= 2; }));
  QFile::remove(log);
  CHECK(dc.setScale("eDP-1", 2.0).isEmpty());
  CHECK(waitFor([&] { return applied.count() == 2; }));
  CHECK(readFile(log).trimmed() == "--output eDP-1 --scale 2.00");
  QFile::remove(log);
  CHECK(waitFor([&] { return refreshed.count() >= 3; }));
  CHECK(dc.setTransform("eDP-1", "270").isEmpty());
  CHECK(waitFor([&] { return applied.count() == 3; }));
  CHECK(readFile(log).trimmed() == "--output eDP-1 --transform 270");
  QFile::remove(log);
  CHECK(waitFor([&] { return refreshed.count() >= 4; }));
  CHECK(dc.setPosition("eDP-1", -1920, 0).isEmpty());
  CHECK(waitFor([&] { return applied.count() == 4; }));
  CHECK(readFile(log).trimmed() == "--output eDP-1 --pos -1920,0");
  CHECK(waitFor([&] { return refreshed.count() >= 5; }));
  // Turning a display off is allowed while another stays on...
  CHECK(dc.setEnabled("eDP-1", false).isEmpty());
  CHECK(waitFor([&] { return applied.count() == 5; }));
  CHECK(waitFor([&] { return refreshed.count() >= 6; }));
}

SCREW_TEST(display_control_refuses_to_turn_off_the_last_display) {
  ensureApp();
  QTemporaryDir t;
  const QString log = t.path() + "/log.txt";
  const QString tool = writeScript(t.path(), "wlr-randr", "if [ $# -eq 0 ]; then printf 'DP-1 \"x\"\\n  Enabled: yes\\n  Modes:\\n    800x600 px, 60.000000 Hz (current)\\n  Position: 0,0\\n  Transform: normal\\n  Scale: 1.000000\\n'; else echo \"$@\" >> '" + log + "'; fi");
  DisplayControl dc(tool);
  dc.refresh();
  CHECK(waitFor([&] { return dc.known(); }));
  const QString err = dc.setEnabled("DP-1", false);
  CHECK(err.contains("At least one display"));
  CHECK(!QFile::exists(log));
}

SCREW_TEST(display_control_reports_missing_tool_failures_and_bad_output) {
  ensureApp();
  QTemporaryDir t;
  // No tool installed: honest reason, nothing known, requests refused. (An empty path means "look in PATH", so use a PATH without it.)
  {
    const QByteArray oldPath = qgetenv("PATH");
    qputenv("PATH", t.path().toUtf8());
    DisplayControl dc;
    qputenv("PATH", oldPath);
    CHECK(!dc.toolInstalled() && !dc.known());
    CHECK(dc.unavailableReason().contains("not installed"));
    dc.refresh();  // must not crash
    CHECK(!dc.setScale("x", 1.0).isEmpty());
  }
  // The compositor is unreachable: tool exits non-zero with a message.
  {
    DisplayControl dc(writeScript(t.path(), "fail", "echo 'failed to connect to display' >&2; exit 1"));
    dc.refresh();
    CHECK(waitFor([&] { return !dc.unavailableReason().contains("not been read"); }));
    CHECK(!dc.known() && dc.outputs().isEmpty());
    CHECK(dc.unavailableReason().contains("failed to connect"));
  }
  // Output in an unknown format.
  {
    DisplayControl dc(writeScript(t.path(), "junk", "echo '   not randr output'"));
    dc.refresh();
    CHECK(waitFor([&] { return !dc.unavailableReason().contains("not been read"); }));
    CHECK(!dc.known());
  }
  // The program cannot be started at all.
  {
    DisplayControl dc(t.path() + "/does-not-exist");
    dc.refresh();
    CHECK(waitFor([&] { return dc.unavailableReason().contains("could not be started"); }));
  }
  // A failing change is reported through applied(false, message).
  {
    const QString tool = writeScript(t.path(), "badapply", "if [ $# -eq 0 ]; then printf 'DP-1 \"x\"\\n  Enabled: yes\\n  Modes:\\n    800x600 px, 60.000000 Hz (current)\\n  Position: 0,0\\n  Transform: normal\\n  Scale: 1.000000\\n'; else echo 'invalid scale' >&2; exit 1; fi");
    DisplayControl dc(tool);
    dc.refresh();
    CHECK(waitFor([&] { return dc.known(); }));
    Applied applied(&dc, &DisplayControl::applied);
    CHECK(dc.setScale("DP-1", 1.5).isEmpty());
    CHECK(waitFor([&] { return applied.count() == 1; }));
    CHECK(!applied.ok(0) && applied.err(0).contains("invalid scale"));
  }
}

// ---- audio -------------------------------------------------------------------------------------

SCREW_TEST(audio_parse_status_lists_devices_of_the_audio_section_only) {
  const AudioStatus st = AudioControl::parseStatus(QString::fromUtf8(kStatus));
  CHECK_EQ(st.sinks.size(), 2);
  CHECK_EQ(st.sources.size(), 1);
  CHECK(st.sinks[0].id == 48 && st.sinks[0].isDefault && st.sinks[0].volumePercent == 40 && !st.sinks[0].muted);
  CHECK(st.sinks[0].name == "Built-in Audio Analog Stereo");
  CHECK(st.sinks[1].id == 52 && !st.sinks[1].isDefault && st.sinks[1].muted && st.sinks[1].volumePercent == 100);
  CHECK(st.sources[0].id == 49 && st.sources[0].volumePercent == 75);
  CHECK(AudioControl::parseStatus("").sinks.isEmpty());
  CHECK(AudioControl::parseStatus("garbage\nmore garbage").sources.isEmpty());
}

SCREW_TEST(audio_control_validates_and_builds_commands) {
  ensureApp();
  QTemporaryDir t;
  QFile fx(t.path() + "/status.txt");
  fx.open(QIODevice::WriteOnly);
  fx.write(kStatus);
  fx.close();
  const QString log = t.path() + "/log.txt";
  const QString tool = writeScript(t.path(), "wpctl", "if [ \"$1\" = status ]; then cat '" + t.path() + "/status.txt'; else echo \"$@\" >> '" + log + "'; fi");
  AudioControl ac(tool);
  CHECK(!ac.known());
  CHECK(ac.setVolume(AudioControl::Kind::Output, 50).contains("No default"));  // nothing known yet
  ac.refresh();
  CHECK(waitFor([&] { return ac.known(); }));
  CHECK(ac.defaultDevice(AudioControl::Kind::Output)->id == 48);
  CHECK(ac.defaultDevice(AudioControl::Kind::Input)->id == 49);
  CHECK(!ac.setVolume(AudioControl::Kind::Output, -1).isEmpty());
  CHECK(!ac.setVolume(AudioControl::Kind::Output, 151).isEmpty());
  CHECK(!ac.setDefault(AudioControl::Kind::Output, 12345).isEmpty());
  CHECK(!ac.setDefault(AudioControl::Kind::Output, 49).isEmpty());  // a source is not an output
  CHECK(!QFile::exists(log));
  Applied applied(&ac, &AudioControl::applied);
  Count refreshed(&ac, &AudioControl::refreshed);
  auto step = [&](int n, const QString& expected) {
    CHECK(waitFor([&] { return applied.count() == n; }));
    CHECK(applied.ok(n - 1));
    CHECK(readFile(log).trimmed() == expected);
    QFile::remove(log);
    const int r = refreshed.count();
    CHECK(waitFor([&] { return refreshed.count() > r; }));
    return true;
  };
  CHECK(ac.setVolume(AudioControl::Kind::Output, 35).isEmpty());
  CHECK(step(1, "set-volume @DEFAULT_AUDIO_SINK@ 0.35"));
  CHECK(ac.setVolume(AudioControl::Kind::Input, 80).isEmpty());
  CHECK(step(2, "set-volume @DEFAULT_AUDIO_SOURCE@ 0.80"));
  CHECK(ac.setMuted(AudioControl::Kind::Output, true).isEmpty());
  CHECK(step(3, "set-mute @DEFAULT_AUDIO_SINK@ 1"));
  CHECK(ac.setMuted(AudioControl::Kind::Input, false).isEmpty());
  CHECK(step(4, "set-mute @DEFAULT_AUDIO_SOURCE@ 0"));
  CHECK(ac.setDefault(AudioControl::Kind::Output, 52).isEmpty());
  CHECK(step(5, "set-default 52"));
}

SCREW_TEST(audio_control_reports_missing_tool_dead_server_and_no_devices) {
  ensureApp();
  QTemporaryDir t;
  {
    const QByteArray oldPath = qgetenv("PATH");
    qputenv("PATH", t.path().toUtf8());
    AudioControl ac;
    qputenv("PATH", oldPath);
    CHECK(!ac.toolInstalled() && !ac.known());
    CHECK(ac.unavailableReason().contains("not installed"));
    ac.refresh();
    CHECK(!ac.setMuted(AudioControl::Kind::Output, true).isEmpty());
  }
  {
    AudioControl ac(writeScript(t.path(), "dead", "echo 'Could not connect to PipeWire' >&2; exit 1"));
    ac.refresh();
    CHECK(waitFor([&] { return !ac.unavailableReason().contains("not been read"); }));
    CHECK(!ac.known());
    CHECK(ac.unavailableReason().contains("not reachable") && ac.unavailableReason().contains("Could not connect"));
  }
  {
    AudioControl ac(writeScript(t.path(), "empty", "printf \"PipeWire 'pipewire-0'\\n\\nAudio\\n ├─ Sinks:\\n ├─ Sources:\\n\""));
    ac.refresh();
    CHECK(waitFor([&] { return !ac.unavailableReason().contains("not been read"); }));
    CHECK(!ac.known() && ac.unavailableReason().contains("No audio devices"));
  }
  {
    AudioControl ac(t.path() + "/missing");
    ac.refresh();
    CHECK(waitFor([&] { return ac.unavailableReason().contains("could not be started"); }));
  }
}

// ---- interface sounds --------------------------------------------------------------------------

SCREW_TEST(sound_assets_exist_are_small_and_documented) {
  const QString dir = SCREW_SOUNDS_SOURCE_DIR;
  qint64 total = 0;
  const QString lic = readFile(dir + "/LICENSES.md");
  CHECK(!lic.isEmpty());
  for (SoundPlayer::Event e : SoundPlayer::allEvents()) {
    const QString f = SoundPlayer::fileName(e);
    CHECK(QFileInfo::exists(dir + "/" + f));
    QFile file(dir + "/" + f);
    file.open(QIODevice::ReadOnly);
    CHECK(file.read(4) == "OggS");  // a real Ogg container
    total += QFileInfo(dir + "/" + f).size();
    CHECK(lic.contains(f));  // every bundled file has a licence entry
    CHECK(!SoundPlayer::eventName(e).isEmpty());
  }
  CHECK(total < 100 * 1024);
  CHECK(lic.contains("CC-BY-SA-3.0") && lic.contains("CC-BY-3.0"));
  CHECK(QFileInfo::exists(dir + "/UPSTREAM-copyright"));
}

SCREW_TEST(sound_player_plays_with_fake_player_and_honours_settings) {
  ensureApp();
  QTemporaryDir t;
  const QString log = t.path() + "/played.txt";
  const QString player = writeScript(t.path(), "pw-play", "echo \"$@\" >> '" + log + "'");
  SoundPlayer sp(SCREW_SOUNDS_SOURCE_DIR, player);
  CHECK(sp.available() && sp.unavailableReason().isEmpty() && sp.playerName() == "pw-play");
  CHECK(sp.play(SoundPlayer::Event::Notification));
  CHECK(waitFor([&] { return readFile(log).contains("message.oga"); }));
  QFile::remove(log);
  // Test sound ignores the "interface sounds off" setting; other events obey it.
  bool on = false;
  sp.setEnabledProvider([&] { return on; });
  CHECK(!sp.play(SoundPlayer::Event::DeviceAdded));
  CHECK(sp.play(SoundPlayer::Event::Test, true));
  CHECK(waitFor([&] { return readFile(log).contains("complete.oga"); }));
  on = true;
  CHECK(sp.play(SoundPlayer::Event::VolumeChange));
  CHECK(!sp.play(SoundPlayer::Event::VolumeChange));  // throttled while dragging
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  CHECK(sp.play(SoundPlayer::Event::VolumeChange));
  CHECK(waitFor([&] { return readFile(log).count("audio-volume-change.oga") == 2; }));
  // Every event maps to a file that the player is actually given.
  for (SoundPlayer::Event e : SoundPlayer::allEvents()) {
    if (e == SoundPlayer::Event::VolumeChange) continue;
    CHECK(sp.play(e, true));
  }
  CHECK(waitFor([&] { return readFile(log).count('\n') >= 2 + 1 + 6; }));
}

SCREW_TEST(sound_player_reports_what_is_missing) {
  ensureApp();
  QTemporaryDir t;
  const QString player = writeScript(t.path(), "pw-play", "true");
  SoundPlayer noDir(t.path() + "/empty-dir-that-does-not-exist", player);
  CHECK(!noDir.available() && noDir.unavailableReason().contains("not installed"));
  CHECK(!noDir.play(SoundPlayer::Event::Test, true));
  const QByteArray oldPath = qgetenv("PATH");
  QTemporaryDir emptyBin;
  qputenv("PATH", emptyBin.path().toUtf8());
  SoundPlayer noPlayer(SCREW_SOUNDS_SOURCE_DIR);
  qputenv("PATH", oldPath);
  CHECK(!noPlayer.available() && noPlayer.unavailableReason().contains("No audio player"));
  CHECK(!noPlayer.play(SoundPlayer::Event::Test, true));
  // A player that cannot start must not crash or leak.
  SoundPlayer broken(SCREW_SOUNDS_SOURCE_DIR, t.path() + "/nope");
  CHECK(broken.play(SoundPlayer::Event::Error, true));
  for (int i = 0; i < 20; ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

SCREW_TEST(tool_runner_reports_output_exit_codes_and_timeouts) {
  ensureApp();
  QTemporaryDir t;
  screw::shell::ToolResult r;
  bool done = false;
  auto run = [&](const QString& prog, int timeout) {
    done = false;
    screw::shell::runTool(QCoreApplication::instance(), prog, {}, timeout, [&](const screw::shell::ToolResult& x) {
      r = x;
      done = true;
    });
    return waitFor([&] { return done; }, 8000);
  };
  CHECK(run(writeScript(t.path(), "ok", "echo hello"), 3000));
  CHECK(r.started && r.ok && r.output.trimmed() == "hello");
  CHECK(run(writeScript(t.path(), "bad", "echo oops >&2; exit 3"), 3000));
  CHECK(r.started && !r.ok && r.exitCode == 3 && r.error == "oops");
  CHECK(run(t.path() + "/missing", 3000));
  CHECK(!r.started && !r.ok && !r.error.isEmpty());
  CHECK(run(writeScript(t.path(), "slow", "sleep 5"), 300));
  CHECK(r.started && !r.ok && r.error == "timed out");
}
