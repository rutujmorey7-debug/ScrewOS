#pragma once
#include <QLocalServer>
#include <QObject>
#include <QPointer>
#include <QWebEngineProfile>

#include "database.h"
#include "downloads.h"
#include "kryscheme.h"
#include "newsfeed.h"
#include "settings.h"
#include "theme.h"

namespace screwb {

class BrowserWindow;

/// Process-wide state: preferences, database, the normal (persistent) profile, theme and the single-instance server.
class BrowserApp : public QObject {
  Q_OBJECT
 public:
  explicit BrowserApp(QObject* parent = nullptr);
  ~BrowserApp() override;

  Settings* settings() { return &settings_; }
  Database* db() { return &db_; }
  DownloadManager* downloads() { return &downloads_; }
  NewsService* news() { return &news_; }
  Services services() { return {&settings_, &db_, &news_, &downloads_}; }
  QWebEngineProfile* profile() { return profile_; }
  const Palette& palette() const { return dark_ ? Theme::dark() : Theme::light(); }

  BrowserWindow* newWindow(bool isPrivate, const QUrl& url = QUrl());
  void openUrls(const QStringList& args, bool inNewWindow = false);
  void applyTheme();
  void windowGone(BrowserWindow* w) { windows_.removeAll(w); }
  QList<QPointer<BrowserWindow>> windows() const { return windows_; }

  /// Tries to hand `args` to an already running instance. Returns true when one accepted them.
  static bool sendToRunning(const QStringList& args);
  bool listen();

 private:
  static QString serverName();
  Settings settings_;
  Database db_;
  NewsService news_;
  DownloadManager downloads_;
  QWebEngineProfile* profile_;
  KrySchemeHandler* handler_;
  QLocalServer server_;
  QList<QPointer<BrowserWindow>> windows_;
  bool dark_ = false;
};

}  // namespace screwb
