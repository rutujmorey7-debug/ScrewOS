#include <QtTest>

#include "database.h"
#include "settings.h"

using namespace screwb;

class StorageTest : public QObject {
  Q_OBJECT
 private slots:
  void history() {
    Database db(":memory:");
    QVERIFY(db.isOpen());
    const qint64 t0 = QDateTime::currentSecsSinceEpoch() - 10000;
    db.addVisit(QUrl("https://a.org/x"), "Alpha page", t0);
    db.addVisit(QUrl("https://a.org/x"), "Alpha page", t0 + 2);   // bounce within 5 s: ignored
    db.addVisit(QUrl("https://b.org/"), "Beta", t0 + 1000);
    db.addVisit(QUrl("https://a.org/x"), "Alpha page", t0 + 2000);
    db.addVisit(QUrl("kry://home"), "internal", t0 + 2100);          // never stored
    db.addVisit(QUrl("javascript:1"), "bad", t0 + 2200);
    const auto all = db.history("", 100);
    QCOMPARE(all.size(), 3);
    QCOMPARE(all[0].ts, t0 + 2000);  // newest first
    QCOMPARE(db.history("beta", 10).size(), 1);
    QCOMPARE(db.history("b.org", 10).size(), 1);
    QCOMPARE(db.history("100%", 10).size(), 0);  // LIKE wildcards are escaped
    QCOMPARE(db.history("a_b", 10).size(), 0);
    db.updateTitle(QUrl("https://b.org/"), "Beta renamed");
    QCOMPARE(db.history("renamed", 10).size(), 1);
    const auto top = db.topSites(5);
    QVERIFY(!top.isEmpty());
    QCOMPARE(top[0].url, QString("https://a.org/x"));
    QCOMPARE(top[0].visits, 2);
    QVERIFY(db.deleteHistory(all[0].id));
    QCOMPARE(db.history("", 100).size(), 2);
    QVERIFY(!db.deleteHistory(99999));
    db.clearHistory();
    QCOMPARE(db.history("", 100).size(), 0);
  }
  void sqlInjectionIsInert() {
    Database db(":memory:");
    db.addVisit(QUrl("https://a.org/"), "x", 1);
    QCOMPARE(db.history("' OR 1=1 --", 10).size(), 0);
    db.addVisit(QUrl("https://a.org/q"), "t'); DROP TABLE history;--", 100);
    QCOMPARE(db.history("", 10).size(), 2);
  }
  void bookmarks() {
    Database db(":memory:");
    QVERIFY(db.addBookmark(QUrl("https://a.org/#frag"), "A"));
    QVERIFY(db.isBookmarked(QUrl("https://a.org/")));  // fragment is ignored
    db.addBookmark(QUrl("https://a.org/"), "again");   // duplicate: ignored
    QCOMPARE(db.bookmarks().size(), 1);
    QVERIFY(!db.addBookmark(QUrl("kry://home"), "no"));
    QVERIFY(!db.addBookmark(QUrl("javascript:alert(1)"), "no"));
    QVERIFY(db.removeBookmarkByUrl(QUrl("https://a.org/")));
    QVERIFY(!db.isBookmarked(QUrl("https://a.org/")));
  }
  void suggestions() {
    Database db(":memory:");
    db.addBookmark(QUrl("https://rust-lang.org/"), "Rust");
    db.addVisit(QUrl("https://rustacean.net/"), "Crabs", 10);
    db.addVisit(QUrl("https://unrelated.org/"), "Other", 11);
    const auto s = db.suggest("rust", 5);
    QCOMPARE(s.size(), 2);
    QVERIFY(s[0].startsWith("https://rust-lang.org/"));  // bookmarks first
    QVERIFY(db.suggest("r", 5).isEmpty());                // too short
  }
  void persistenceAndFavicons() {
    QTemporaryDir dir;
    const QString path = dir.filePath("b.db");
    {
      Database db(path);
      db.addVisit(QUrl("https://keep.org/"), "Keep", 5);
      db.setFavicon("Keep.org", QByteArray("\x89PNG-bytes"));
      const qint64 id = db.addDownload(QUrl("https://x.org/f.zip"), "/tmp/f.zip", "f.zip", 10);
      QVERIFY(id > 0);
    }
    Database db(path);  // reopened: data persisted; the download left "active" is marked interrupted
    QCOMPARE(db.history("", 10).size(), 1);
    QCOMPARE(db.favicon("keep.org"), QByteArray("\x89PNG-bytes"));
    QCOMPARE(db.downloads().size(), 1);
    QCOMPARE(db.downloads()[0].state, QString("interrupted"));
    db.clearFinishedDownloads();
    QCOMPARE(db.downloads().size(), 0);
  }
  void settings() {
    QTemporaryDir dir;
    const QString f = dir.filePath("p.ini");
    Settings s(f);
    QCOMPARE(s.searchEngine(), QString("duckduckgo"));
    QCOMPARE(s.searchTemplate(), QString("https://duckduckgo.com/?q=%s"));
    QVERIFY(s.set("searchEngine", "google"));
    QCOMPARE(s.searchTemplate(), QString("https://www.google.com/search?q=%s"));
    QVERIFY(s.set("searchEngine", "bing"));
    QString err;
    QVERIFY(!s.set("searchEngine", "custom", &err));  // no custom URL yet
    QVERIFY(!err.isEmpty());
    QVERIFY(!s.set("customSearch", "https://x.org/no-placeholder", &err));
    QVERIFY(s.set("customSearch", "https://search.example.org/?query=%s"));
    QVERIFY(s.set("searchEngine", "custom"));
    QCOMPARE(s.searchTemplate(), QString("https://search.example.org/?query=%s"));
    QVERIFY(!s.set("searchEngine", "altavista"));
    QVERIFY(!s.set("theme", "purple"));
    QVERIFY(s.set("theme", "dark"));
    QCOMPARE(s.theme(), Settings::Dark);
    QVERIFY(!s.set("homepage", "javascript:alert(1)"));
    QVERIFY(s.set("homepage", "kry://news"));
    QCOMPARE(s.homepage(), QString("kry://news"));
    QVERIFY(s.set("homepage", "example.org"));
    QCOMPARE(s.homepage(), QString("https://example.org"));
    QVERIFY(!s.set("nonexistent", "x"));
    QVERIFY(!s.set("wallpaper", "../../etc/passwd"));
    QVERIFY(s.set("reduceMotion", "true"));
    Settings again(f);  // persisted
    QCOMPARE(again.theme(), Settings::Dark);
    QVERIFY(again.reduceMotion());
    QCOMPARE(again.searchEngine(), QString("custom"));
  }
  void wallpapers() {
    QTemporaryDir dir;
    QFile(dir.filePath("screw-a.jpg")).open(QIODevice::WriteOnly);
    QFile(dir.filePath("notes.txt")).open(QIODevice::WriteOnly);
    qputenv("SCREW_BROWSER_WALLPAPERS", dir.path().toLocal8Bit());
    QCOMPARE(Settings::availableWallpapers(), QStringList{"screw-a.jpg"});
    Settings s(dir.filePath("p.ini"));
    QVERIFY(s.set("wallpaper", "screw-a.jpg"));
    QVERIFY(!s.set("wallpaper", "notes.txt"));
    qunsetenv("SCREW_BROWSER_WALLPAPERS");
  }
};
QTEST_MAIN(StorageTest)
#include "test_storage.moc"
