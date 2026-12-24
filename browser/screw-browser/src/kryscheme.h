#pragma once
#include <QWebEngineUrlRequestJob>
#include <QWebEngineUrlSchemeHandler>

#include "database.h"
#include "downloads.h"
#include "newsfeed.h"
#include "settings.h"

namespace screwb {

struct Services {
  Settings* settings = nullptr;
  Database* db = nullptr;
  NewsService* news = nullptr;
  DownloadManager* downloads = nullptr;
};

/// Serves kry:// pages (resources compiled into the binary) and their JSON API.
///
/// Security model: pages only run with a strict CSP (own scripts, no inline script, no remote script/connect). /api/* is answered
/// only to requests whose initiator is a kry:// page on the same host, and state changes only to POST. A website cannot reach it
/// because the scheme is not CORS-enabled and its requests carry a different initiator.
class KrySchemeHandler : public QWebEngineUrlSchemeHandler {
  Q_OBJECT
 public:
  KrySchemeHandler(Services s, bool isPrivate, QObject* parent = nullptr);
  static void registerScheme();  // call before QApplication is constructed
  void requestStarted(QWebEngineUrlRequestJob* job) override;

 private:
  void servePage(QWebEngineUrlRequestJob* job, const QString& page);
  void serveAsset(QWebEngineUrlRequestJob* job, const QString& name);
  void serveApi(QWebEngineUrlRequestJob* job);
  Services s_;
  bool private_;
};

/// Reads a kry:// page's dark/light choice (resolves "system").
bool resolvedDark(const Settings* s);

}  // namespace screwb
