#pragma once

#include <QElapsedTimer>
#include <QFile>
#include <QJsonObject>
#include <QObject>
#include <QSet>

#include <map>
#include <memory>

#include "installer.h"
#include "store_client.h"

class QNetworkReply;

namespace screw::store {

enum class JobState { Queued, WaitingForDependencies, Downloading, Paused, Verifying, Installing, Done, Failed, Canceled };
const char* toString(JobState s);

struct Job {
  int id = 0;
  QString appId, name, version;
  bool isUpdate = false;
  JobState state = JobState::Queued;
  qint64 received = 0, total = 0;
  QString error, packagePath;
  qint64 finishedAt = 0;  ///< unix seconds
  QStringList waitingOn;  ///< dependency app ids still being installed
  PackageMeta meta;
};

/// Download → verify → install pipeline with pause/resume (HTTP Range), cancel, retry, dependency resolution and persisted history.
class DownloadManager : public QObject {
  Q_OBJECT
 public:
  DownloadManager(StoreClient* client, Installer* installer, QString dataDir, QObject* parent = nullptr);
  /// Systems apps (from the catalogue) count as satisfied dependencies.
  void setSystemApps(const QStringList& ids) { systemApps_ = ids; }
  int enqueue(const QString& appId, const QString& name, bool isUpdate);
  void pause(int id);
  void resume(int id);
  void cancel(int id);
  int retry(int id);
  void clearFinished();
  const QList<Job>& jobs() const { return jobs_; }
  const Job* job(int id) const;
  bool busyWith(const QString& appId) const;
  QString packagesDir() const { return dataDir_ + "/packages"; }

 signals:
  void jobChanged(int id);
  void jobFinished(int id, bool ok);
  void installedOrRemoved();

 private:
  Job* find(int id);
  void setState(Job& j, JobState s, const QString& err = {});
  void fetchMeta(int id);
  void resolveDependencies(int id, QSet<QString> chain);
  void startDownload(int id);
  void afterDownload(int id);
  void depFinished(int depId, bool ok);
  void save() const;
  void load();
  void report(const Job& j, bool ok, const QString& detail);

  StoreClient* client_;
  Installer* installer_;
  QString dataDir_;
  QStringList systemApps_;
  QList<Job> jobs_;
  int nextId_ = 1;
  struct Active {
    QNetworkReply* reply = nullptr;
    std::unique_ptr<QFile> file;
    bool pausing = false;
  };
  std::map<int, Active> active_;
  QMap<int, QList<int>> depsOf_;  ///< parent job id -> dependency job ids
};

}  // namespace screw::store
