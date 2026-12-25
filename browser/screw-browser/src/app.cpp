#include "app.h"

#include <QApplication>
#include <QDir>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#include <unistd.h>

#include "browserwindow.h"
#include "urlutil.h"

namespace screwb {

BrowserApp::BrowserApp(QObject* parent) : QObject(parent), downloads_(&db_) {
  const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  QDir().mkpath(data);
  profile_ = new QWebEngineProfile("screw-browser", this);
  profile_->setPersistentStoragePath(data + "/web");
  profile_->setCachePath(cache + "/web");
  profile_->setHttpCacheType(QWebEngineProfile::DiskHttpCache);
  profile_->setHttpCacheMaximumSize(150 * 1024 * 1024);
  profile_->setPersistentCookiesPolicy(QWebEngineProfile::AllowPersistentCookies);
  handler_ = new KrySchemeHandler(services(), false, this);
  profile_->installUrlSchemeHandler("kry", handler_);
  connect(profile_, &QWebEngineProfile::downloadRequested, this, [this](QWebEngineDownloadRequest* r) { downloads_.handle(r, false); });
  connect(&settings_, &Settings::changed, this, [this](const QString& key) {
    if (key == "theme" || key == "reduceMotion") {
      applyTheme();
      for (auto& w : windows_) if (w) { w->refreshTheme(); }
    }
    if (key == "theme" || key == "wallpaper") for (auto& w : windows_) if (w) w->reloadInternalPages();
  });
  applyTheme();
}

BrowserApp::~BrowserApp() {
  // Pages must be gone before the profile they belong to (Chromium aborts or warns otherwise).
  const auto ws = windows_;
  for (const auto& w : ws) delete w.data();
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void BrowserApp::applyTheme() {
  dark_ = resolvedDark(&settings_);
  const Palette& p = palette();
  QPalette pal;
  pal.setColor(QPalette::Window, p.bg);
  pal.setColor(QPalette::WindowText, p.text);
  pal.setColor(QPalette::Base, p.surface);
  pal.setColor(QPalette::AlternateBase, p.surface2);
  pal.setColor(QPalette::Text, p.text);
  pal.setColor(QPalette::Button, p.surface2);
  pal.setColor(QPalette::ButtonText, p.text);
  pal.setColor(QPalette::ToolTipBase, p.surface);
  pal.setColor(QPalette::ToolTipText, p.text);
  pal.setColor(QPalette::Highlight, p.accent);
  pal.setColor(QPalette::HighlightedText, p.accentText);
  pal.setColor(QPalette::PlaceholderText, p.muted);
  qApp->setPalette(pal);
  qApp->setStyleSheet(Theme::styleSheet(p, settings_.reduceMotion()));
}

BrowserWindow* BrowserApp::newWindow(bool isPrivate, const QUrl& url) {
  auto* w = new BrowserWindow(this, isPrivate);
  windows_.append(w);
  w->createTab(url.isEmpty() ? QUrl(isPrivate ? "kry://home" : settings_.homepage()) : url, false);
  w->show();
  w->raise();
  w->activateWindow();
  return w;
}

void BrowserApp::openUrls(const QStringList& args, bool inNewWindow) {
  QPointer<BrowserWindow> target;
  for (int i = windows_.size() - 1; i >= 0; --i)
    if (windows_[i] && !windows_[i]->isPrivate()) { target = windows_[i]; break; }
  if (args.isEmpty()) {
    if (target && !inNewWindow) { target->raise(); target->activateWindow(); }
    else newWindow(false);
    return;
  }
  for (const QString& a : args) {
    const auto c = classify(a, settings_.searchTemplate());
    if (!target || inNewWindow) { target = newWindow(false, c.url); inNewWindow = false; }
    else { target->createTab(c.url, false); target->raise(); target->activateWindow(); }
  }
}

QString BrowserApp::serverName() { return QString("screw-browser-%1").arg(getuid()); }

bool BrowserApp::sendToRunning(const QStringList& args) {
  QLocalSocket s;
  s.connectToServer(serverName());
  if (!s.waitForConnected(300)) return false;
  s.write(args.join('\n').toUtf8() + '\0');
  s.flush();
  return s.waitForBytesWritten(1000);
}

bool BrowserApp::listen() {
  QLocalServer::removeServer(serverName());  // stale socket from a crash (a live instance was already probed in sendToRunning)
  server_.setSocketOptions(QLocalServer::UserAccessOption);
  connect(&server_, &QLocalServer::newConnection, this, [this] {
    while (QLocalSocket* c = server_.nextPendingConnection()) {
      connect(c, &QLocalSocket::readyRead, this, [this, c] {
        const QByteArray all = c->readAll();
        c->deleteLater();
        QStringList args;
        for (const QByteArray& a : all.split('\n'))
          if (const QString t = QString::fromUtf8(a).remove(QChar(0)).trimmed(); !t.isEmpty() && t.size() < 8192) args << t;
        openUrls(args);
      });
    }
  });
  return server_.listen(serverName());
}

}  // namespace screwb
