#pragma once

#include <QCache>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPixmap>
#include <QPointer>
#include <QSet>
#include <QWidget>

#include <functional>
#include <memory>

#include "download_manager.h"
#include "screw/appfs/screw_appfs.h"
#include "installer.h"
#include "signature.h"
#include "store_client.h"

class QStackedWidget;

namespace screw::store_ui {

struct Config {
  QString server;                 ///< empty = not configured
  QString theme = "system";       ///< system | light | dark
  QString dataDir;                ///< downloads + history
  bool autoUpdates = true;
  bool notifications = true;
  QStringList searchHistory;
  static QString dir();
  static Config load();
  void save() const;
  static QString loadToken();
  static void saveToken(const QString& t);
};

/// Everything the pages share. Owned by StoreWindow.
struct Ctx {
  Config cfg;
  std::unique_ptr<store::StoreClient> client;
  std::unique_ptr<store::TrustStore> trust;
  std::unique_ptr<store::Installer> installer;
  std::unique_ptr<store::DownloadManager> downloads;
  appfs::ScrewAppFS* fs = nullptr;
  bool dark = false;
  QJsonObject user;               ///< /auth/me, empty when signed out
  QJsonArray updates;             ///< last update check result
  QStringList systemApps;         ///< catalogue entries with availability == system
  std::function<void(const QString&, bool)> toast;      ///< message, isError
  std::function<void(const QString&)> openApp;          ///< show app details
  std::function<void(const QString&)> openCategory;     ///< slug
  std::function<void(const QString&)> navigate;         ///< page id
  std::function<void()> userChanged;
  std::function<void()> checkUpdates;
  std::function<void()> reconnect;
  bool signedIn() const { return !user.isEmpty(); }
  QString role() const { return user["role"].toString(); }
  bool isAdmin() const { return role() == "admin"; }
  bool isMod() const { return role() == "admin" || role() == "moderator"; }
  bool isDeveloper() const { return !user["developer"].isNull() && !user["developer"].toObject().isEmpty(); }
};

/// Base class of every page.
class Page : public QWidget {
  Q_OBJECT
 public:
  explicit Page(Ctx& c, QWidget* parent = nullptr) : QWidget(parent), ctx(c) { setAttribute(Qt::WA_StyledBackground, true); }
  virtual void refresh() {}
  virtual void onShown() { refresh(); }
  Ctx& ctx;
};

QString humanSize(qint64 bytes);
QPixmap appIconPixmap(Ctx& c, const QString& appId, const QString& serverIconPath, int px, qreal dpr, std::function<void()> onLoaded = {});
QString styleSheet(bool dark);
/// Small helpers used by pages.
QLabel* heading(const QString& text, int px = 22);
QLabel* muted(const QString& text);
QWidget* emptyState(const QString& title, const QString& detail, const QString& logo = "applications");
QWidget* errorState(const QString& message, std::function<void()> retry);
bool confirm(QWidget* parent, const QString& title, const QString& text, const QString& okText, bool danger = false);

}  // namespace screw::store_ui
