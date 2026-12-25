#pragma once
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QWebEngineDownloadRequest>

#include "database.h"

namespace screwb {

/// Handles profile downloads: fixed save folder, sanitised unique names, never auto-opened.
class DownloadManager : public QObject {
  Q_OBJECT
 public:
  explicit DownloadManager(Database* db, QObject* parent = nullptr);
  static QString downloadDir();  // SCREW_BROWSER_DOWNLOADS overrides (tests)
  static QString sanitizeName(const QString& suggested);
  static QString uniqueName(const QString& dir, const QString& name);
  static bool isRiskyType(const QString& fileName);  // executables / scripts / packages: listed but never opened from the browser

  void handle(QWebEngineDownloadRequest* req, bool isPrivate);
  QList<DownloadRow> rows(bool includePrivate) const;
  bool cancel(qint64 id);
  bool openFile(qint64 id, QString* error);
  bool showFolder(qint64 id, QString* error);
  bool remove(qint64 id);
  void clearFinished();
  int activeCount() const;

 signals:
  void changed();
  void downloadStarted(const QString& name);
  void downloadFinished(const QString& name, bool ok);

 private:
  struct Live { QPointer<QWebEngineDownloadRequest> req; bool priv; };
  DownloadRow find(qint64 id) const;
  Database* db_;
  QHash<qint64, Live> live_;
  QList<DownloadRow> privateRows_;
  qint64 nextPrivateId_ = -2;
};

}  // namespace screwb
