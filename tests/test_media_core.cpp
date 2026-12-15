// SCREW Media Player core: metadata/cover art from real files, subtitles, queue logic, library + playlists persistence.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include "library.h"
#include "metadata.h"
#include "play_queue.h"
#include "subtitles.h"
#include "test_framework.h"

using namespace screw::media;

namespace {
bool ff(const QStringList& args) {
  QProcess p;
  p.start("ffmpeg", QStringList{"-loglevel", "error", "-y"} + args);
  return p.waitForFinished(60000) && p.exitCode() == 0;
}
}  // namespace

SCREW_TEST(types_and_time) {
  CHECK(kindForPath("/x/a.MP3") == Kind::Audio);
  CHECK(kindForPath("/x/a.mkv") == Kind::Video);
  CHECK(kindForPath("/x/a.txt") == Kind::Unknown);
  CHECK(isSubtitleFile("a.SRT"));
  CHECK(formatTime(0).toStdString() == "0:00");
  CHECK(formatTime(187000).toStdString() == "3:07");
  CHECK(formatTime(3729000).toStdString() == "1:02:09");
}

SCREW_TEST(subtitles_srt_vtt) {
  Subtitles s;
  CHECK(s.parse("1\n00:00:01,000 --> 00:00:03,500\nHello <i>world</i>\n\n2\n00:00:04,000 --> 00:00:05,000\nSecond\nline\n", false));
  CHECK(s.count() == 2);
  CHECK(s.textAt(500).isEmpty());
  CHECK(s.textAt(1500).toStdString() == "Hello world");
  CHECK(s.textAt(4500).toStdString() == "Second\nline");
  CHECK(s.textAt(3500).isEmpty());
  CHECK(s.textAt(2500, 1500).isEmpty() == false);  // delay shifts cues later: 2500-1500 = 1000 -> first cue
  Subtitles v;
  CHECK(v.parse("WEBVTT\n\n00:01.000 --> 00:02.000 align:start\nVtt line\n", true));
  CHECK(v.textAt(1200).toStdString() == "Vtt line");
  Subtitles bad;
  CHECK(!bad.parse("not a subtitle file", false));
  QTemporaryDir d;
  QFile f(d.filePath("a.srt"));
  f.open(QIODevice::WriteOnly);
  f.write("\xEF\xBB\xBF" "1\r\n00:00:00,000 --> 00:00:01,000\r\nBOM and CRLF\r\n");
  f.close();
  Subtitles l;
  QString err;
  CHECK(l.load(d.filePath("a.srt"), &err));
  CHECK(l.textAt(100).toStdString() == "BOM and CRLF");
  CHECK(!l.load(d.filePath("missing.srt"), &err));
  CHECK(!err.isEmpty());
  QFile v2(d.filePath("movie.mkv"));
  v2.open(QIODevice::WriteOnly);
  v2.close();
  QFile s2(d.filePath("movie.en.srt"));
  s2.open(QIODevice::WriteOnly);
  s2.close();
  CHECK(Subtitles::findFor(d.filePath("movie.mkv")).endsWith("movie.en.srt"));
}

SCREW_TEST(queue_logic) {
  PlayQueue q;
  q.setItems({"a", "b", "c"}, 0);
  CHECK(q.advance(true) == 1 && q.currentPath().toStdString() == "b");
  CHECK(q.advance(true) == 2);
  CHECK(q.advance(true) == -1);                 // end, repeat off
  CHECK(q.currentPath().toStdString() == "c");  // unchanged
  q.setRepeat(Repeat::All);
  CHECK(q.advance(true) == 0);
  q.setRepeat(Repeat::One);
  CHECK(q.advance(true) == 0);   // auto-advance replays
  CHECK(q.advance(false) == 1);  // manual next skips
  CHECK(q.retreat() == 0);
  q.setRepeat(Repeat::Off);
  CHECK(q.retreat() == -1);
  // edit operations keep the current entry
  q.setItems({"a", "b", "c", "d"}, 1);
  q.move(3, 0);  // d a b c -> current b is index 2
  CHECK(q.currentPath().toStdString() == "b");
  q.removeAt(0);  // a b c
  CHECK(q.currentPath().toStdString() == "b");
  q.insertNext({"x"});
  CHECK(q.items().at(q.current() + 1).toStdString() == "x");
  q.removeAt(q.current());
  CHECK(q.current() == -1);
  // shuffle visits every entry exactly once before ending
  q.setItems({"1", "2", "3", "4", "5", "6"}, 0);
  q.setShuffle(true);
  QSet<QString> seen{q.currentPath()};
  int steps = 0;
  while (q.advance(true) >= 0 && steps++ < 20) seen.insert(q.currentPath());
  CHECK(seen.size() == 6);
  CHECK(q.advance(true) == -1);
  q.setRepeat(Repeat::All);
  CHECK(q.advance(true) >= 0);  // reshuffles instead of stopping
  q.clear();
  CHECK(q.advance(false) == -1);
}

SCREW_TEST(metadata_cover_library_playlists) {
  static int argc = 1;
  static char a0[] = "test_media_core";
  static char* argv[] = {a0, nullptr};
  static QCoreApplication* app = new QCoreApplication(argc, argv);
  (void)app;
  QTemporaryDir t;
  const QString music = t.filePath("Music/Album");
  QDir().mkpath(music);
  QImage img(64, 64, QImage::Format_RGB32);
  img.fill(Qt::red);
  CHECK(img.save(t.filePath("cover.png")));
  const bool haveFf = !QStandardPaths::findExecutable("ffmpeg").isEmpty();
  if (!haveFf) {
    qWarning("ffmpeg not found: skipping real-file checks");
    return;
  }
  CHECK(ff({"-f", "lavfi", "-i", "sine=frequency=440:duration=2", "-i", t.filePath("cover.png"), "-map", "0", "-map", "1", "-c:a", "libmp3lame", "-c:v", "copy", "-id3v2_version", "3",
            "-metadata", "title=Tone A", "-metadata", "artist=Tester", "-metadata", "album=Tones", "-metadata", "track=3", "-metadata", "date=2024", music + "/a.mp3"}));
  CHECK(ff({"-f", "lavfi", "-i", "sine=frequency=550:duration=1", "-metadata", "title=Tone B", music + "/b.flac"}));
  CHECK(ff({"-f", "lavfi", "-i", "sine=frequency=660:duration=1", "-c:a", "libvorbis", music + "/c.ogg"}));
  CHECK(ff({"-f", "lavfi", "-i", "testsrc=duration=2:size=160x120:rate=10", "-pix_fmt", "yuv420p", t.filePath("Music/clip.mp4")}));
  QFile junk(music + "/broken.mp3");
  junk.open(QIODevice::WriteOnly);
  junk.write("this is not audio");
  junk.close();
  QFile txt(music + "/notes.txt");
  txt.open(QIODevice::WriteOnly);
  txt.close();

  MediaItem m;
  CHECK(readMetadata(music + "/a.mp3", &m));
  CHECK(m.title.toStdString() == "Tone A" && m.artist.toStdString() == "Tester" && m.album.toStdString() == "Tones");
  CHECK(m.track == 3 && m.year == 2024 && m.kind == Kind::Audio);
  CHECK(m.durationMs > 1500 && m.durationMs < 2600);
  const QImage cover = readCover(music + "/a.mp3");
  CHECK(!cover.isNull() && cover.width() == 64);
  CHECK(readCover(music + "/b.flac").isNull());
  CHECK(readMetadata(music + "/b.flac", &m) && m.title.toStdString() == "Tone B");
  CHECK(readMetadata(music + "/broken.mp3", &m) && m.title.toStdString() == "broken" && m.durationMs == 0);  // graceful
  CHECK(!readMetadata(music + "/nope.mp3", &m));

  const QString file = t.filePath("lib/library.json");
  {
    Library lib(file);
    CHECK(lib.load());
    QString err;
    CHECK(!lib.addFolder(t.filePath("nothing"), &err));
    CHECK(lib.addFolder(t.filePath("Music"), &err));
    int added = -1;
    QObject::connect(&lib, &Library::scanFinished, [&](int a, int) { added = a; });
    for (int i = 0; i < 400 && lib.scanning(); ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    // the first scan may have finished before we connected: check the state instead
    CHECK(!lib.scanning());
    CHECK(lib.itemCount() == 5);  // a.mp3 b.flac c.ogg clip.mp4 broken.mp3 (notes.txt ignored)
    CHECK(lib.libraryItems(Kind::Video).size() == 1);
    CHECK(lib.libraryItems(Kind::Audio).size() == 4);
    (void)added;
    // playlists
    const QString id = lib.createPlaylist("Road trip", &err);
    CHECK(!id.isEmpty());
    CHECK(lib.createPlaylist("road TRIP", &err).isEmpty() && !err.isEmpty());  // case-insensitive duplicate
    CHECK(lib.createPlaylist("   ", &err).isEmpty());
    CHECK(lib.addToPlaylist(id, {music + "/a.mp3", music + "/b.flac", music + "/a.mp3"}) == 2);  // duplicate skipped
    CHECK(lib.renamePlaylist(id, "Road trip 2", &err));
    lib.setFavourite(music + "/c.ogg", true);
    lib.noteRecent(music + "/a.mp3");
    lib.noteRecent(music + "/b.flac");
    CHECK(lib.recents().first() == music + "/b.flac");
    lib.savePosition(t.filePath("Music/clip.mp4"), 1200, 60000);  // < 5 s: not kept
    CHECK(lib.position(t.filePath("Music/clip.mp4")) == 0);
    lib.savePosition(t.filePath("Music/clip.mp4"), 30000, 60000);
    CHECK(lib.position(t.filePath("Music/clip.mp4")) == 30000);
    lib.setSetting("volume", 0.4);
    // removing an entry keeps the file and keeps playlist membership
    lib.removeEntry(music + "/a.mp3");
    CHECK(!lib.contains(music + "/a.mp3") && QFileInfo::exists(music + "/a.mp3"));
    CHECK(lib.playlist(id)->paths.size() == 2);
    lib.removeEntry(music + "/broken.mp3");
    CHECK(!lib.known(music + "/broken.mp3"));  // unreferenced -> forgotten entirely
    lib.save();
  }
  {
    Library lib(file);
    CHECK(lib.load());
    CHECK(lib.itemCount() == 3);
    CHECK(lib.playlists().size() == 1 && lib.playlists().first().name.toStdString() == "Road trip 2");
    CHECK(lib.isFavourite(music + "/c.ogg"));
    CHECK(lib.position(t.filePath("Music/clip.mp4")) == 30000);
    CHECK(lib.setting("volume").toDouble() == 0.4);
    CHECK(lib.resumable(Kind::Video).size() == 1);
    // rescan: re-adds a.mp3 (it is in a watched folder) and drops files deleted on disk
    QFile::remove(music + "/c.ogg");
    lib.rescan();
    for (int i = 0; i < 400 && lib.scanning(); ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    CHECK(lib.contains(music + "/a.mp3") && !lib.contains(music + "/c.ogg"));
    lib.deletePlaylist(lib.playlists().first().id);
    CHECK(lib.playlists().isEmpty());
  }
  // a damaged library file is moved aside, not silently overwritten
  QFile bad(file);
  bad.open(QIODevice::WriteOnly | QIODevice::Truncate);
  bad.write("{ not json");
  bad.close();
  Library lib3(file);
  QString err;
  CHECK(!lib3.load(&err));
  CHECK(QFileInfo::exists(file + ".corrupt"));
}
