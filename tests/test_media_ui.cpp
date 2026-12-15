// SCREW Media Player window with REAL playback (GStreamer via Qt Multimedia) of generated media files.
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QMediaDevices>
#include <QProcess>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QVideoFrame>
#include <QVideoSink>

#include "items_view.h"
#include "media_window.h"
#include "mime_defaults.h"
#include "now_playing.h"
#include "pages.h"
#include "playback_bar.h"
#include "test_framework.h"

using namespace screw::media_ui;
using screw::media::Kind;

namespace {
bool pumpUntil(const std::function<bool()>& c, int ms = 20000) {
  QElapsedTimer t;
  t.start();
  while (!c() && t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 20);
  return c();
}
void wait(int ms) { pumpUntil([] { return false; }, ms); }
bool ff(const QStringList& a) {
  QProcess p;
  p.start("ffmpeg", QStringList{"-loglevel", "error", "-y"} + a);
  return p.waitForFinished(90000) && p.exitCode() == 0;
}
void writeFile(const QString& p, const QByteArray& d) {
  QFile f(p);
  f.open(QIODevice::WriteOnly);
  f.write(d);
}
}  // namespace

SCREW_TEST(media_player_real_playback) {
  static int argc = 1;
  static char a0[] = "test_media_ui";
  static char* argv[] = {a0, nullptr};
  static QApplication* app = new QApplication(argc, argv);  // leaked on purpose (static teardown order crashes Qt)
  (void)app;
  if (QStandardPaths::findExecutable("ffmpeg").isEmpty()) {
    qWarning("SKIPPED: ffmpeg is needed to generate test media");
    return;
  }
  if (QMediaDevices::audioOutputs().isEmpty()) {
    qWarning("SKIPPED: no audio output device (start a null sink to run this test)");
    return;
  }
  QTemporaryDir t;
  qputenv("XDG_CONFIG_HOME", (t.path() + "/cfg").toUtf8());
  qputenv("XDG_CACHE_HOME", (t.path() + "/cache").toUtf8());
  const QString M = t.path() + "/media";
  QDir().mkpath(M + "/Music");
  QDir().mkpath(M + "/Videos");
  QImage cover(48, 48, QImage::Format_RGB32);
  cover.fill(Qt::blue);
  cover.save(t.path() + "/c.png");
  CHECK(ff({"-f", "lavfi", "-i", "sine=frequency=440:duration=4", "-i", t.path() + "/c.png", "-map", "0", "-map", "1", "-c:a", "libmp3lame", "-c:v", "copy", "-id3v2_version", "3", "-metadata", "title=Alpha", "-metadata", "artist=Tester",
            "-metadata", "album=Tones", M + "/Music/a.mp3"}));
  CHECK(ff({"-f", "lavfi", "-i", "sine=frequency=550:duration=4", "-metadata", "title=Bravo", "-metadata", "artist=Tester", "-metadata", "album=Tones", M + "/Music/b.flac"}));
  CHECK(ff({"-f", "lavfi", "-i", "sine=frequency=660:duration=3", "-c:a", "libvorbis", M + "/Music/c.ogg"}));
  CHECK(ff({"-f", "lavfi", "-i", "sine=frequency=770:duration=3", M + "/Music/d.wav"}));
  writeFile(M + "/Music/broken.mp3", "this is definitely not audio data");
  writeFile(t.path() + "/s.srt", "1\n00:00:01,000 --> 00:00:04,000\nHello subtitle\n\n2\n00:00:06,000 --> 00:00:09,000\nSecond cue\n");
  CHECK(ff({"-f", "lavfi", "-i", "testsrc=duration=12:size=320x240:rate=25", "-f", "lavfi", "-i", "sine=frequency=330:duration=12", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", M + "/Videos/clip.mp4"}));
  QFile::copy(t.path() + "/s.srt", M + "/Videos/clip.srt");
  CHECK(ff({"-f", "lavfi", "-i", "testsrc=duration=8:size=320x240:rate=25", "-f", "lavfi", "-i", "sine=frequency=330:duration=8", "-f", "lavfi", "-i", "sine=frequency=880:duration=8", "-i", t.path() + "/s.srt", "-map", "0", "-map", "1", "-map", "2", "-map", "3",
            "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-c:s", "srt", "-metadata:s:a:0", "language=eng", "-metadata:s:a:1", "language=fra", M + "/Videos/multi.mkv"}));
  writeFile(M + "/Videos/corrupt.mp4", "not a real mp4 container at all");

  MediaWindow w(t.path() + "/lib/library.json");
  w.resize(1100, 720);
  w.show();
  Player* pl = w.player();
  auto* lib = w.library();

  // ---- library scan through the real UI path
  QString err;
  CHECK(lib->addFolder(M, &err));
  CHECK(pumpUntil([&] { return !lib->scanning(); }));
  CHECK(lib->libraryItems(Kind::Audio).size() == 5);
  CHECK(lib->libraryItems(Kind::Video).size() == 3);
  w.showPage("music");
  auto* table = w.page("music")->findChild<SongTable*>();
  CHECK(table != nullptr && table->rowCount() == 5);
  CHECK(table->pathAt(0).endsWith("a.mp3"));  // sorted by title: Alpha first

  // ---- audio: play, pause, seek, volume, mute, speed
  pl->playPaths({M + "/Music/a.mp3", M + "/Music/b.flac", M + "/Music/c.ogg"}, 0);
  CHECK(pumpUntil([&] { return pl->isPlaying() && pl->position() > 600; }));
  CHECK(pl->currentItem().title.toStdString() == "Alpha");
  CHECK(lib->recents().first() == M + "/Music/a.mp3");
  pl->pause();
  CHECK(pumpUntil([&] { return pl->state() == QMediaPlayer::PausedState; }));
  const qint64 pausedAt = pl->position();
  wait(500);
  CHECK(std::abs(pl->position() - pausedAt) < 150);  // really paused
  pl->seekTo(2500);
  CHECK(pumpUntil([&] { return pl->position() >= 2400; }));
  pl->play();
  CHECK(pumpUntil([&] { return pl->isPlaying(); }));
  pl->setVolume(0.35);
  CHECK(std::abs(pl->volume() - 0.35) < 0.01);
  pl->setMuted(true);
  CHECK(pl->muted());
  pl->setMuted(false);
  pl->setRate(1.5);
  CHECK(std::abs(pl->rate() - 1.5) < 0.01);
  pl->setRate(1.0);
  // next / previous
  pl->next();
  CHECK(pumpUntil([&] { return pl->currentItem().title == "Bravo" && pl->isPlaying(); }));
  pl->seekTo(2000);
  wait(300);
  pl->previous();  // more than 3 s? no (2.x s) -> goes to previous entry? position < 3 s so it moves back
  CHECK(pumpUntil([&] { return pl->currentItem().title == "Alpha"; }));
  // auto advance at the end of a track
  pl->seekTo(pl->duration() - 800);
  CHECK(pumpUntil([&] { return pl->currentItem().title == "Bravo"; }, 15000));
  // repeat one replays the same file
  pl->setRepeat(screw::media::Repeat::One);
  pl->seekTo(pl->duration() - 700);
  CHECK(pumpUntil([&] { return pl->position() < 1500 && pl->currentItem().title == "Bravo" && pl->isPlaying(); }, 15000));
  pl->setRepeat(screw::media::Repeat::Off);
  // end of queue stops
  pl->playPaths({M + "/Music/d.wav"}, 0);
  CHECK(pumpUntil([&] { return pl->isPlaying(); }));
  pl->seekTo(pl->duration() - 600);
  CHECK(pumpUntil([&] { return !pl->isPlaying(); }, 15000));

  // ---- errors are reported, never crash, and playback moves on
  QStringList errors;
  QObject::connect(pl, &Player::errorMessage, [&](const QString& m) { errors << m; });
  pl->playPaths({M + "/Music/broken.mp3", M + "/Music/c.ogg"}, 0);
  CHECK(pumpUntil([&] { return !errors.isEmpty(); }));
  CHECK(errors.first().contains("broken.mp3"));
  CHECK(pumpUntil([&] { return pl->currentItem().title == "c" && pl->isPlaying(); }, 15000));  // skipped to the next playable entry
  errors.clear();
  pl->playPaths({t.path() + "/gone.mp3"}, 0);
  CHECK(pumpUntil([&] { return !errors.isEmpty(); }));
  CHECK(errors.first().contains("no longer exists"));
  w.openPaths({t.path() + "/notes.txt"});
  auto* toast = w.findChild<QLabel*>("toast");
  CHECK(toast != nullptr && toast->isVisible() && toast->text().contains("notes.txt"));
  pl->stop();

  // ---- video: real frames, subtitles, audio tracks, fullscreen, resume
  pl->playPaths({M + "/Videos/clip.mp4"}, 0);
  CHECK(pumpUntil([&] { return pl->isPlaying() && pl->position() > 500; }));
  CHECK(w.currentPage() == "now");  // starting a video shows it
  CHECK(pl->isVideo());
  // external subtitle found next to the video is applied automatically
  CHECK(pl->externalSubtitle().endsWith("clip.srt"));
  pl->seekTo(2000);
  CHECK(pumpUntil([&] { return pl->currentSubtitleText() == "Hello subtitle"; }));
  auto* sub = w.videoView()->findChild<QLabel*>("subtitle");
  CHECK(sub != nullptr && sub->isVisible() && sub->text() == "Hello subtitle");
  pl->seekTo(5000);
  CHECK(pumpUntil([&] { return pl->currentSubtitleText().isEmpty(); }));
  pl->setSubtitleDelay(1500);  // cue 2 starts at 6 s -> shown from 7.5 s
  pl->seekTo(6500);
  wait(400);
  CHECK(pl->currentSubtitleText().isEmpty());
  pl->setSubtitleDelay(0);
  pl->clearSubtitles();
  CHECK(pl->externalSubtitle().isEmpty());
  // real decoded frames reach the video widget's sink and are not black (testsrc is colourful)
  bool nonBlack = false;
  int frames = 0;
  QObject::connect(w.videoView()->video()->videoSink(), &QVideoSink::videoFrameChanged, [&](const QVideoFrame& f) {
    ++frames;
    const QImage img = f.toImage();
    for (int y = 0; y < img.height() && !nonBlack; y += 9)
      for (int x = 0; x < img.width(); x += 9)
        if (qGray(img.pixel(x, y)) > 40) {
          nonBlack = true;
          break;
        }
  });
  CHECK(pumpUntil([&] { return nonBlack && frames > 5; }));
  // aspect modes
  w.videoView()->setAspect(1);
  CHECK(w.videoView()->aspect() == 1);
  w.videoView()->setAspect(0);
  // fullscreen: the video moves into its own top-level window and back
  w.enterFullscreen();
  CHECK(w.isFullscreenVideo());
  CHECK(w.videoView()->window() != &w);
  CHECK(w.videoView()->window()->isFullScreen());
  CHECK(w.bar()->window() == w.videoView()->window());
  wait(500);
  CHECK(pl->isPlaying());
  w.exitFullscreen();
  CHECK(!w.isFullscreenVideo());
  CHECK(w.videoView()->window() == &w && w.bar()->window() == &w);
  // resume: stop at 7 s, play again, continue near 7 s
  pl->seekTo(6000);
  CHECK(pumpUntil([&] { return pl->position() >= 5900; }));
  pl->pause();
  pl->savePositionNow();
  CHECK(lib->position(M + "/Videos/clip.mp4") >= 5900);
  bool resumed = false;
  QObject::connect(pl, &Player::resumed, [&](qint64) { resumed = true; });
  pl->playPaths({M + "/Videos/clip.mp4"}, 0);
  CHECK(pumpUntil([&] { return resumed; }));
  CHECK(pumpUntil([&] { return pl->position() >= 5500 && pl->isPlaying(); }));
  // embedded audio tracks and embedded subtitles (Matroska)
  pl->playPaths({M + "/Videos/multi.mkv"}, 0);
  CHECK(pumpUntil([&] { return pl->isPlaying() && pl->position() > 400; }));
  CHECK(pumpUntil([&] { return pl->audioTrackNames().size() == 2; }));
  CHECK(pl->embeddedSubtitleNames().size() == 1);
  const int before = pl->activeAudioTrack();
  pl->setAudioTrack(1 - std::max(0, before));
  wait(300);
  CHECK(pl->activeAudioTrack() == 1 - std::max(0, before));
  pl->setEmbeddedSubtitle(0);
  pl->seekTo(2000);
  CHECK(pumpUntil([&] { return pl->currentSubtitleText().contains("Hello subtitle"); }, 8000));
  pl->setEmbeddedSubtitle(-1);
  // corrupt video: error, no crash
  errors.clear();
  pl->playPaths({M + "/Videos/corrupt.mp4"}, 0);
  CHECK(pumpUntil([&] { return !errors.isEmpty(); }));
  pl->stop();

  // ---- thumbnails come from real video frames
  w.showPage("videos");
  const QString thumbs = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/screw/media/thumbs";
  CHECK(pumpUntil([&] { return QDir(thumbs).entryList({"*.jpg"}).size() >= 2; }, 30000));
  QImage th(thumbs + "/" + QDir(thumbs).entryList({"*.jpg"}).first());
  CHECK(!th.isNull() && th.width() >= 160);

  // ---- playlists + queue management + favourites through the library the UI uses
  QString pid = lib->createPlaylist("Mix", &err);
  CHECK(!pid.isEmpty());
  CHECK(lib->addToPlaylist(pid, {M + "/Music/a.mp3", M + "/Music/b.flac", M + "/Videos/clip.mp4"}) == 3);
  w.showPage("playlists");
  auto* ptable = w.page("playlists")->findChild<SongTable*>();
  CHECK(pumpUntil([&] { return ptable->rowCount() == 3; }));
  pl->playPaths(ptable->paths(), 1);
  CHECK(pumpUntil([&] { return pl->currentItem().title == "Bravo"; }));
  pl->enqueue({M + "/Music/c.ogg"});
  pl->playNextAfterCurrent({M + "/Music/d.wav"});
  CHECK(pl->queue().size() == 5 && pl->queue().items().at(2).endsWith("d.wav"));
  pl->moveInQueue(4, 0);
  pl->removeFromQueue(1);
  CHECK(pl->queue().size() == 4);
  lib->setFavourite(M + "/Music/a.mp3", true);
  CHECK(lib->isFavourite(M + "/Music/a.mp3"));
  pl->stop();

  // ---- themes
  lib->setSetting("theme", "dark");
  w.setSystemDark(false);
  CHECK(w.env().dark);
  const QImage dark = w.grab().toImage();
  lib->setSetting("theme", "light");
  w.setSystemDark(true);
  CHECK(!w.env().dark);
  const QImage light = w.grab().toImage();
  CHECK(qGray(dark.pixel(400, 300)) < qGray(light.pixel(400, 300)));
  lib->setSetting("theme", "system");
  w.setSystemDark(true);
  CHECK(w.env().dark);

  // ---- remote commands (media keys / second instance)
  pl->playPaths({M + "/Music/a.mp3", M + "/Music/b.flac"}, 0);
  CHECK(pumpUntil([&] { return pl->isPlaying(); }));
  w.handleCommand({{"cmd", "toggle"}});
  CHECK(pumpUntil([&] { return pl->state() == QMediaPlayer::PausedState; }));
  w.handleCommand({{"cmd", "next"}});
  CHECK(pumpUntil([&] { return pl->currentItem().title == "Bravo"; }));
  pl->stop();

  // ---- file associations are written, other settings preserved
  const QString mime = userMimeAppsFile();
  QDir().mkpath(QFileInfo(mime).absolutePath());
  writeFile(mime, "[Default Applications]\ntext/plain=other.desktop\naudio/mpeg=old.desktop\n\n[Added Associations]\nfoo/bar=baz.desktop;\n");
  CHECK(!isDefaultPlayer());
  QString e2;
  CHECK(makeDefaultPlayer("screw-media.desktop", &e2));
  CHECK(isDefaultPlayer());
  CHECK(currentDefault("video/mp4") == "screw-media.desktop");
  QFile mf(mime);
  mf.open(QIODevice::ReadOnly);
  const QString content = QString::fromUtf8(mf.readAll());
  CHECK(content.contains("text/plain=other.desktop") && content.contains("foo/bar=baz.desktop;") && !content.contains("old.desktop"));
}
