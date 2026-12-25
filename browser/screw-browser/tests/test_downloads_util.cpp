#include <QtTest>

#include "downloads.h"

using namespace screwb;

class DlUtilTest : public QObject {
  Q_OBJECT
 private slots:
  void sanitize_data() {
    QTest::addColumn<QString>("in");
    QTest::addColumn<QString>("out");
    QTest::newRow("plain") << "report.pdf" << "report.pdf";
    QTest::newRow("traversal") << "../../etc/cron.d/evil" << "evil";
    QTest::newRow("backslash traversal") << "..\\..\\evil.exe" << "evil.exe";
    QTest::newRow("absolute") << "/root/.bashrc" << "bashrc";
    QTest::newRow("hidden") << ".bashrc" << "bashrc";
    QTest::newRow("dots only") << ".." << "download";
    QTest::newRow("empty") << "" << "download";
    QTest::newRow("control chars") << QString("a\nb\x01.txt") << "a_b_.txt";
    QTest::newRow("reserved") << "a:b*c?.txt" << "a_b_c_.txt";
  }
  void sanitize() {
    QFETCH(QString, in);
    QFETCH(QString, out);
    QCOMPARE(DownloadManager::sanitizeName(in), out);
  }
  void longNames() {
    const QString n = DownloadManager::sanitizeName(QString(500, 'a') + ".tar.gz");
    QVERIFY(n.toUtf8().size() <= 200);
    QVERIFY(n.endsWith(".gz"));
  }
  void unique() {
    QTemporaryDir d;
    QCOMPARE(DownloadManager::uniqueName(d.path(), "a.txt"), QString("a.txt"));
    QFile(d.filePath("a.txt")).open(QIODevice::WriteOnly);
    QCOMPARE(DownloadManager::uniqueName(d.path(), "a.txt"), QString("a (1).txt"));
    QFile(d.filePath("a (1).txt")).open(QIODevice::WriteOnly);
    QCOMPARE(DownloadManager::uniqueName(d.path(), "a.txt"), QString("a (2).txt"));
  }
  void risky() {
    for (const char* f : {"x.sh", "setup.EXE", "pkg.deb", "App.AppImage", "evil.desktop", "run.py"}) QVERIFY2(DownloadManager::isRiskyType(f), f);
    for (const char* f : {"a.pdf", "photo.jpg", "notes.txt", "archive.zip", "noext"}) QVERIFY2(!DownloadManager::isRiskyType(f), f);
  }
};
QTEST_MAIN(DlUtilTest)
#include "test_downloads_util.moc"
