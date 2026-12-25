#include <QtTest>

#include "urlutil.h"

using namespace screwb;

class UrlTest : public QObject {
  Q_OBJECT
  const QString ddg = "https://duckduckgo.com/?q=%s";
 private slots:
  void internal_data() {
    QTest::addColumn<QString>("in");
    QTest::addColumn<QString>("out");
    QTest::newRow("home") << "kry://home" << "kry://home";
    QTest::newRow("case+slash") << "KRY://History/" << "kry://history";
    QTest::newRow("no slashes") << "kry:news" << "kry://news";
    QTest::newRow("spaces") << "  kry://settings  " << "kry://settings";
    QTest::newRow("unknown host") << "kry://nope" << "kry://nope";
  }
  void internal() {
    QFETCH(QString, in);
    QFETCH(QString, out);
    const auto c = classify(in, ddg);
    QCOMPARE(c.kind, Classified::Internal);
    QCOMPARE(c.url.toString(), out);
  }
  void website_data() {
    QTest::addColumn<QString>("in");
    QTest::addColumn<QString>("out");
    QTest::newRow("full") << "https://example.org/a?b=1#c" << "https://example.org/a?b=1#c";
    QTest::newRow("http kept") << "http://example.org" << "http://example.org";
    QTest::newRow("bare domain gets https") << "example.org" << "https://example.org";
    QTest::newRow("www path") << "www.example.co.uk/path?x=1" << "https://www.example.co.uk/path?x=1";
    QTest::newRow("localhost is http") << "localhost" << "http://localhost";
    QTest::newRow("localhost port") << "localhost:8080/x" << "http://localhost:8080/x";
    QTest::newRow("ipv4") << "192.168.1.1" << "http://192.168.1.1";
    QTest::newRow("ipv4 port") << "10.0.0.5:3000" << "http://10.0.0.5:3000";
    QTest::newRow("domain port") << "example.org:8443" << "https://example.org:8443";
  }
  void website() {
    QFETCH(QString, in);
    QFETCH(QString, out);
    const auto c = classify(in, ddg);
    QCOMPARE(c.kind, Classified::Website);
    QCOMPARE(c.url.toString(), out);
  }
  void search_data() {
    QTest::addColumn<QString>("in");
    QTest::addColumn<QString>("out");
    QTest::newRow("words") << "hello world" << "https://duckduckgo.com/?q=hello%20world";
    QTest::newRow("single word") << "weather" << "https://duckduckgo.com/?q=weather";
    QTest::newRow("sentence with dot") << "what is c++ 17." << "https://duckduckgo.com/?q=what%20is%20c%2B%2B%2017.";
    QTest::newRow("empty") << "" << "https://duckduckgo.com/?q=";
    QTest::newRow("javascript") << "javascript:alert(1)" << "https://duckduckgo.com/?q=javascript%3Aalert%281%29";
    QTest::newRow("data") << "data:text/html,<b>x</b>" << "https://duckduckgo.com/?q=data%3Atext%2Fhtml%2C%3Cb%3Ex%3C%2Fb%3E";
    QTest::newRow("amp injection") << "a&b=c#d" << "https://duckduckgo.com/?q=a%26b%3Dc%23d";
    QTest::newRow("bad tld digits") << "foo.123" << "https://duckduckgo.com/?q=foo.123";
  }
  void search() {
    QFETCH(QString, in);
    QFETCH(QString, out);
    const auto c = classify(in, ddg);
    QCOMPARE(c.kind, Classified::Search);
    QCOMPARE(c.url.toString(QUrl::FullyEncoded), out);
  }
  void searchTemplates() {
    QVERIFY(isValidSearchTemplate("https://www.google.com/search?q=%s"));
    QVERIFY(!isValidSearchTemplate("https://x.org/"));            // no %s
    QVERIFY(!isValidSearchTemplate("https://x.org/%s/%s"));       // twice
    QVERIFY(!isValidSearchTemplate("javascript:alert('%s')"));    // not http(s)
    QVERIFY(!isValidSearchTemplate("file:///etc/%s"));
    // an invalid template falls back to DuckDuckGo instead of producing a broken URL
    QCOMPARE(searchUrl("nonsense", "a b").toString(QUrl::FullyEncoded), QString("https://duckduckgo.com/?q=a%20b"));
    QCOMPARE(classify("rust lang", "https://www.bing.com/search?q=%s").url.host(), QString("www.bing.com"));
  }
  void viewSource() {
    QCOMPARE(classify("view-source:https://example.org/", ddg).kind, Classified::Website);
    QCOMPARE(classify("view-source:javascript:1", ddg).kind, Classified::Search);
  }
  void fileUrls() { QCOMPARE(classify("file:///tmp/a.html", ddg).url.toString(), QString("file:///tmp/a.html")); }
  void webUrl() {
    QVERIFY(isWebUrl(QUrl("https://a.org")));
    QVERIFY(!isWebUrl(QUrl("kry://home")));
    QVERIFY(!isWebUrl(QUrl("javascript:1")));
    QVERIFY(!isWebUrl(QUrl("https://")));
  }
  void display() {
    QCOMPARE(displayText(QUrl("kry://history/")), QString("kry://history"));
    QCOMPARE(displayText(QUrl("https://example.org/a b")), QString("https://example.org/a b"));
  }
};
QTEST_APPLESS_MAIN(UrlTest)
#include "test_urlutil.moc"
