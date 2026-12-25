#include <QtTest>
#include <QTcpServer>
#include <QTcpSocket>

#include "feed_fixtures.h"
#include "newsfeed.h"

using namespace screwb;

class NewsTest : public QObject {
  Q_OBJECT
 private slots:
  void rss() {
    QString err;
    const auto items = parseFeed(kRss, "Src", "Technology", 30, &err);
    QCOMPARE(items.size(), 3);  // javascript: link and empty title dropped
    QCOMPARE(items[0].title, QString("First & best"));
    QCOMPARE(items[0].description, QString("Hello world & more"));
    QCOMPARE(items[0].image, QString("https://img.example.org/a.jpg"));
    QCOMPARE(items[0].source, QString("Src"));
    QCOMPARE(items[0].category, QString("Technology"));
    QCOMPARE(items[0].published.toUTC(), QDateTime(QDate(2026, 12, 1), QTime(10, 0), QTimeZone::utc()));
    QCOMPARE(items[1].image, QString("https://img.example.org/body.png"));
    QCOMPARE(items[2].image, QString());  // http image refused (the pages only allow https images)
  }
  void atom() {
    const auto items = parseFeed(kAtom, "S", "World");
    QCOMPARE(items.size(), 1);
    QCOMPARE(items[0].link, QString("https://example.org/atom1"));
    QCOMPARE(items[0].description, QString("Summary text"));
    QVERIFY(items[0].published.isValid());
  }
  void limitsAndErrors() {
    QString err;
    QCOMPARE(parseFeed(kRss, "S", "C", 1).size(), 1);
    QVERIFY(parseFeed("<html><body>not a feed", "S", "C", 30, &err).isEmpty());
    QVERIFY(!err.isEmpty());
    QVERIFY(parseFeed("", "S", "C", 30, &err).isEmpty());
    QVERIFY(parseFeed("<rss><channel></channel></rss>", "S", "C", 30, &err).isEmpty());
  }
  void htmlStripping() {
    QCOMPARE(stripHtml("<script>x</script>a &lt;b&gt; &#65;&#x42; &nbsp;c"), QString("x a <b> AB c"));
    QVERIFY(stripHtml(QString(1000, 'x'), 50).size() <= 50);
  }
  void feedConfig() {
    QString err;
    const auto bad = parseFeedsJson("{\"feeds\":[{\"name\":\"x\",\"category\":\"World\",\"url\":\"file:///etc/passwd\"}]}", &err);
    QVERIFY(bad.isEmpty());
    QVERIFY(parseFeedsJson("not json", &err).isEmpty());
    QVERIFY(parseFeedsJson("{\"feeds\":[]}", &err).isEmpty());
    QVERIFY(parseFeedsJson("{\"feeds\":[{\"name\":\"\",\"category\":\"World\",\"url\":\"https://a.org/f\"}]}", &err).isEmpty());
    const auto ok = parseFeedsJson(feedsToJson(defaultFeeds()), &err);
    QCOMPARE(ok.size(), defaultFeeds().size());
    QSet<QString> cats;
    for (const auto& f : defaultFeeds()) cats << f.category;
    for (const char* c : {"Technology", "Science", "Business", "World", "Gaming"}) QVERIFY2(cats.contains(c), c);
    QTemporaryDir d;
    const QString path = d.filePath("sub/feeds.json");
    QCOMPARE(loadFeeds(path).size(), defaultFeeds().size());  // creates the default file
    QVERIFY(QFile::exists(path));
    QVERIFY(!saveFeedsJson(path, "{\"feeds\":[{\"name\":\"a\",\"category\":\"b\",\"url\":\"ftp://x\"}]}", &err));
    QVERIFY(saveFeedsJson(path, "{\"feeds\":[{\"name\":\"a\",\"category\":\"World\",\"url\":\"https://a.org/f\"}]}", &err));
    QCOMPARE(loadFeeds(path).size(), 1);
  }
  void fetchesInParallelAndSurvivesFailures() {
    QTcpServer srv;
    QVERIFY(srv.listen(QHostAddress::LocalHost));
    int served = 0;
    connect(&srv, &QTcpServer::newConnection, [&] {
      while (QTcpSocket* s = srv.nextPendingConnection()) {
        connect(s, &QTcpSocket::readyRead, s, [&, s] {
          const QByteArray req = s->readAll();
          ++served;
          QByteArray body;
          int code = 200;
          if (req.startsWith("GET /rss")) body = kRss;
          else if (req.startsWith("GET /atom")) body = kAtom;
          else if (req.startsWith("GET /garbage")) body = "<<<not xml";
          else code = 500;
          s->write(QString("HTTP/1.1 %1 X\r\nContent-Length: %2\r\nConnection: close\r\n\r\n").arg(code).arg(body.size()).toUtf8() + body);
          s->disconnectFromHost();
        });
      }
    });
    const QString base = QString("http://127.0.0.1:%1").arg(srv.serverPort());
    QList<FeedSource> feeds{{"R", "Technology", QUrl(base + "/rss")}, {"A", "World", QUrl(base + "/atom")}, {"G", "Gaming", QUrl(base + "/garbage")},
                            {"E", "Science", QUrl(base + "/boom")}, {"Dead", "Business", QUrl("http://127.0.0.1:1/x")}};
    NewsService svc;
    NewsService::Result got;
    bool done = false;
    svc.fetch(feeds, true, [&](const NewsService::Result& r) { got = r; done = true; });
    QTRY_VERIFY_WITH_TIMEOUT(done, 20000);
    QCOMPARE(got.items.size(), 4);  // 3 from RSS + 1 Atom
    QCOMPARE(got.errors.size(), 3); // garbage, HTTP 500, connection refused: reported, not fatal
    QCOMPARE(got.items.first().link, QString("https://example.org/atom1"));  // newest first
    const int before = served;
    bool done2 = false;
    svc.fetch(feeds, false, [&](const NewsService::Result&) { done2 = true; });
    QVERIFY(done2);               // served from cache synchronously
    QCOMPARE(served, before);
  }
};
QTEST_MAIN(NewsTest)
#include "test_newsfeed.moc"
