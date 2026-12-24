#include "urlutil.h"

#include <QHostAddress>
#include <QRegularExpression>
#include <QStringList>

namespace screwb {

const QStringList& internalHosts() {
  static const QStringList h{"home", "history", "news", "bookmarks", "downloads", "settings", "about"};
  return h;
}

bool isValidSearchTemplate(const QString& t) {
  if (t.size() > 512 || t.count("%s") != 1) return false;
  const QUrl u(QString(t).replace("%s", "x"), QUrl::StrictMode);
  return u.isValid() && (u.scheme() == "http" || u.scheme() == "https") && !u.host().isEmpty();
}

QUrl searchUrl(const QString& tmpl, const QString& query) {
  QString t = isValidSearchTemplate(tmpl) ? tmpl : QStringLiteral("https://duckduckgo.com/?q=%s");
  return QUrl(t.replace("%s", QString::fromLatin1(QUrl::toPercentEncoding(query.simplified()))));
}

bool isWebUrl(const QUrl& u) { return u.isValid() && (u.scheme() == "http" || u.scheme() == "https") && !u.host().isEmpty(); }

namespace {
bool looksLikeHost(const QString& hostPort) {
  // hostPort: text before the first '/', '?' or '#'
  QString host = hostPort;
  if (host.startsWith('[')) return host.contains(']');  // IPv6 literal
  const int colon = host.lastIndexOf(':');
  if (colon >= 0) {
    bool ok = false;
    const int port = host.mid(colon + 1).toInt(&ok);
    if (!ok || port < 1 || port > 65535) return false;
    host = host.left(colon);
  }
  if (host.isEmpty()) return false;
  if (host.compare("localhost", Qt::CaseInsensitive) == 0) return true;
  if (QHostAddress(host).protocol() == QHostAddress::IPv4Protocol) return true;
  static const QRegularExpression re(QStringLiteral("^([A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?\\.)+[A-Za-z]{2,}$"));
  return re.match(host).hasMatch();
}
bool isLocalHost(const QString& hostPort) {
  QString host = hostPort.left(hostPort.lastIndexOf(':') > 0 && !hostPort.startsWith('[') ? hostPort.lastIndexOf(':') : hostPort.size());
  if (host.compare("localhost", Qt::CaseInsensitive) == 0 || host.startsWith('[')) return true;
  const QHostAddress a(host);
  return a.protocol() == QHostAddress::IPv4Protocol;
}
}  // namespace

Classified classify(const QString& raw, const QString& searchTemplate) {
  Classified c;
  const QString in = raw.trimmed();
  auto asSearch = [&] {
    c.kind = Classified::Search;
    c.url = searchUrl(searchTemplate, in);
    return c;
  };
  if (in.isEmpty()) return asSearch();

  // kry://page, kry:page, KRY://Page/
  static const QRegularExpression kry(QStringLiteral("^kry:(//)?([A-Za-z0-9_-]+)(/[^\\s]*)?$"), QRegularExpression::CaseInsensitiveOption);
  const auto km = kry.match(in);
  if (km.hasMatch()) {
    QUrl u;
    u.setScheme("kry");
    u.setHost(km.captured(2).toLower());
    const QString path = km.captured(3);
    if (!path.isEmpty() && path != "/") u.setPath(path);
    c.kind = Classified::Internal;
    c.url = u;
    return c;
  }
  if (in.contains(QChar(' ')) || in.contains(QChar('\t'))) return asSearch();

  static const QRegularExpression scheme(QStringLiteral("^([A-Za-z][A-Za-z0-9+.-]*):"));
  const auto sm = scheme.match(in);
  if (sm.hasMatch() && !in.mid(sm.capturedLength()).isEmpty() && !in.mid(sm.capturedLength(), 1).at(0).isDigit()) {
    const QString s = sm.captured(1).toLower();
    if (s == "http" || s == "https" || s == "file") {
      const QUrl u = QUrl::fromUserInput(in);
      if (s == "file" ? u.isValid() : isWebUrl(u)) {
        c.kind = Classified::Website;
        c.url = u;
        return c;
      }
      return asSearch();
    }
    if (s == "view-source") {
      const QUrl inner(in.mid(QStringLiteral("view-source:").size()));
      if (isWebUrl(inner)) {
        c.kind = Classified::Website;
        c.url = QUrl(in);
        return c;
      }
    }
    if (s == "javascript" || s == "data" || s == "vbscript" || s == "blob" || s == "about" || s == "filesystem") return asSearch();
    // "host:8080" has a scheme-looking prefix; fall through to the host check.
  }

  const int end = in.indexOf(QRegularExpression(QStringLiteral("[/?#]")));
  const QString hostPort = end < 0 ? in : in.left(end);
  if (looksLikeHost(hostPort)) {
    QUrl u(QString((isLocalHost(hostPort) ? "http://" : "https://") + in));
    if (isWebUrl(u)) {
      c.kind = Classified::Website;
      c.url = u;
      return c;
    }
  }
  return asSearch();
}

QString displayText(const QUrl& u) {
  if (u.scheme() == "kry") return u.toString(QUrl::RemoveQuery | QUrl::RemoveFragment).replace(QRegularExpression("/$"), "");
  return u.toString(QUrl::PrettyDecoded);
}

}  // namespace screwb
