#include "download_manager.h"

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QSaveFile>
#include <QTimer>

namespace screw::store {

const char* toString(JobState s) {
  switch (s) {
    case JobState::Queued: return "Queued";
    case JobState::WaitingForDependencies: return "Waiting for dependencies";
    case JobState::Downloading: return "Downloading";
    case JobState::Paused: return "Paused";
    case JobState::Verifying: return "Verifying";
    case JobState::Installing: return "Installing";
    case JobState::Done: return "Done";
    case JobState::Failed: return "Failed";
    case JobState::Canceled: return "Canceled";
  }
  return "";
}

DownloadManager::DownloadManager(StoreClient* client, Installer* installer, QString dataDir, QObject* parent)
    : QObject(parent), client_(client), installer_(installer), dataDir_(std::move(dataDir)) {
  QDir().mkpath(packagesDir());
  QFile::setPermissions(dataDir_, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  load();
}

Job* DownloadManager::find(int id) {
  for (Job& j : jobs_)
    if (j.id == id) return &j;
  return nullptr;
}
const Job* DownloadManager::job(int id) const {
  for (const Job& j : jobs_)
    if (j.id == id) return &j;
  return nullptr;
}

bool DownloadManager::busyWith(const QString& appId) const {
  for (const Job& j : jobs_)
    if (j.appId == appId && j.state != JobState::Done && j.state != JobState::Failed && j.state != JobState::Canceled) return true;
  return false;
}

void DownloadManager::setState(Job& j, JobState s, const QString& err) {
  j.state = s;
  j.error = err;
  if (s == JobState::Done || s == JobState::Failed || s == JobState::Canceled) j.finishedAt = QDateTime::currentSecsSinceEpoch();
  save();
  emit jobChanged(j.id);
  if (s == JobState::Failed) {
    const int id = j.id;
    QTimer::singleShot(0, this, [this, id] { depFinished(id, false); });  // wake any job waiting on this dependency
  }
}

int DownloadManager::enqueue(const QString& appId, const QString& name, bool isUpdate) {
  if (busyWith(appId)) {  // prevents conflicting concurrent installs of the same app
    for (const Job& j : jobs_)
      if (j.appId == appId && j.state != JobState::Done && j.state != JobState::Failed && j.state != JobState::Canceled) return j.id;
  }
  Job j;
  j.id = nextId_++;
  j.appId = appId;
  j.name = name.isEmpty() ? appId : name;
  j.isUpdate = isUpdate;
  jobs_.push_back(j);
  save();
  emit jobChanged(j.id);
  const int id = j.id;
  QTimer::singleShot(0, this, [this, id] { fetchMeta(id); });
  return id;
}

void DownloadManager::fetchMeta(int id) {
  Job* j = find(id);
  if (!j || j->state == JobState::Canceled) return;
  setState(*j, JobState::Queued);
  const QString appId = j->appId;
  client_->get("/api/v1/apps/" + appId, [this, id](const ApiReply& a) {
    Job* jj = find(id);
    if (!jj || jj->state == JobState::Canceled) return;
    if (!a.ok()) return setState(*jj, JobState::Failed, a.error);
    const QJsonObject o = a.json.object();
    if (!o["installable"].toBool()) return setState(*jj, JobState::Failed, o["availability_note"].toString().isEmpty() ? "This application is not available for download." : o["availability_note"].toString());
    jj->name = o["name"].toString();
    const QString ver = o["latest"].toObject()["version"].toString();
    client_->get(QString("/api/v1/apps/%1/versions/%2/meta").arg(jj->appId, ver), [this, id](const ApiReply& m) {
      Job* j2 = find(id);
      if (!j2 || j2->state == JobState::Canceled) return;
      if (!m.ok()) return setState(*j2, JobState::Failed, m.error);
      j2->meta = PackageMeta::fromJson(m.json.object());
      j2->version = j2->meta.version;
      j2->total = j2->meta.sizeBytes;
      if (j2->isUpdate ? installer_->installedVersion(j2->appId).isEmpty() : !installer_->installedVersion(j2->appId).isEmpty())
        return setState(*j2, JobState::Failed, j2->isUpdate ? "This application is not installed." : "This application is already installed.");
      resolveDependencies(id, {j2->appId});
    });
  });
}

void DownloadManager::resolveDependencies(int id, QSet<QString> chain) {
  Job* j = find(id);
  if (!j) return;
  QList<int> deps;
  for (const PackageMeta::Dep& d : j->meta.dependencies) {
    if (installer_->dependencySatisfied(d, systemApps_)) continue;
    if (chain.contains(d.appId)) return setState(*j, JobState::Failed, "Circular dependency on " + d.appId + ".");
    deps << enqueue(d.appId, d.appId, !installer_->installedVersion(d.appId).isEmpty());
    j = find(id);
    j->waitingOn << d.appId;
  }
  if (deps.isEmpty()) return startDownload(id);
  depsOf_[id] = deps;
  setState(*j, JobState::WaitingForDependencies);
  for (int d : deps) {
    if (const Job* dj = job(d); dj && (dj->state == JobState::Done || dj->state == JobState::Failed || dj->state == JobState::Canceled)) {
      const bool good = dj->state == JobState::Done;
      QTimer::singleShot(0, this, [this, d, good] { depFinished(d, good); });
    }
  }
}

void DownloadManager::depFinished(int depId, bool ok) {
  for (auto it = depsOf_.begin(); it != depsOf_.end(); ++it) {
    if (!it.value().contains(depId)) continue;
    const int parent = it.key();
    Job* p = find(parent);
    if (!p || p->state != JobState::WaitingForDependencies) continue;
    if (!ok) {
      QString name = job(depId) ? job(depId)->name : QString::number(depId);
      setState(*p, JobState::Failed, "A required component (" + name + ") could not be installed: " + (job(depId) ? job(depId)->error : QString()));
      continue;
    }
    bool all = true;
    for (int d : it.value()) {
      const Job* dj = job(d);
      if (!dj || dj->state != JobState::Done) all = false;
    }
    if (all) {
      p->waitingOn.clear();
      startDownload(parent);
    }
  }
}

void DownloadManager::startDownload(int id) {
  Job* j = find(id);
  if (!j || j->state == JobState::Canceled) return;
  j->packagePath = packagesDir() + "/" + j->appId + "-" + j->version + ".screwapp";
  const QString part = j->packagePath + ".part";
  Active& a = active_[id];
  a.pausing = false;
  a.file = std::make_unique<QFile>(part);
  if (!a.file->open(QIODevice::WriteOnly | QIODevice::Append)) {
    active_.erase(id);
    return setState(*j, JobState::Failed, "Cannot write to the downloads folder: " + part);
  }
  QFile::setPermissions(part, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  j->received = a.file->size();
  QNetworkRequest req = client_->request(QString("/api/v1/apps/%1/versions/%2/download").arg(j->appId, j->version));
  req.setRawHeader("Accept", "application/octet-stream");
  if (j->received > 0) req.setRawHeader("Range", "bytes=" + QByteArray::number(j->received) + "-");
  QNetworkReply* r = client_->network()->get(req);
  a.reply = r;
  setState(*j, JobState::Downloading);
  connect(r, &QNetworkReply::metaDataChanged, this, [this, id, r] {
    Job* jj = find(id);
    if (!jj || !(active_.count(id) != 0)) return;
    const int st = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (st == 200 && jj->received > 0) {  // server ignored Range: start over
      active_.at(id).file->resize(0);
      jj->received = 0;
    }
  });
  connect(r, &QNetworkReply::readyRead, this, [this, id, r] {
    Job* jj = find(id);
    if (!jj || !(active_.count(id) != 0)) return;
    const int st = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (st != 200 && st != 206) return;
    const QByteArray chunk = r->readAll();
    if (active_.at(id).file->write(chunk) != chunk.size()) {
      r->abort();
      return;
    }
    jj->received += chunk.size();
    if (jj->meta.sizeBytes > 0 && jj->received > jj->meta.sizeBytes + 1024) {  // more data than announced
      r->abort();
      return;
    }
    emit jobChanged(id);
  });
  connect(r, &QNetworkReply::finished, this, [this, id, r] {
    Job* jj = find(id);
    const bool pausing = (active_.count(id) != 0) && active_.at(id).pausing;
    const int st = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString err = r->error() == QNetworkReply::NoError ? QString() : r->errorString();
    const QByteArray rest = (st == 200 || st == 206) ? r->readAll() : QByteArray();
    if ((active_.count(id) != 0) && active_.at(id).file) {
      if (!rest.isEmpty()) active_.at(id).file->write(rest);
      active_.at(id).file->close();
    }
    active_.erase(id);
    r->deleteLater();
    if (!jj) return;
    if (jj->state == JobState::Canceled) return;
    if (pausing) return;  // pause() already set the state
    if (st == 416) {      // our partial file is already complete (or stale): verify it
      return afterDownload(id);
    }
    if (!err.isEmpty() || (st != 200 && st != 206)) {
      return setState(*jj, JobState::Failed, st == 404 ? "The store no longer offers this package." : err.isEmpty() ? QString("The store returned HTTP %1.").arg(st) : "Download failed: " + err);
    }
    afterDownload(id);
  });
}

void DownloadManager::afterDownload(int id) {
  Job* j = find(id);
  if (!j) return;
  const QString part = j->packagePath + ".part";
  setState(*j, JobState::Verifying);
  QFile::remove(j->packagePath);
  if (!QFile::rename(part, j->packagePath)) return setState(*j, JobState::Failed, "Could not finish the download file.");
  const QString verr = installer_->verify(j->packagePath, j->meta);
  if (!verr.isEmpty()) {
    QFile::remove(j->packagePath);  // never keep a package that failed verification
    report(*j, false, "verification failed");
    return setState(*j, JobState::Failed, verr);
  }
  QSaveFile side(j->packagePath + ".meta.json");  // lets the package be (re)installed offline with its signature
  if (side.open(QIODevice::WriteOnly)) {
    side.write(QJsonDocument(j->meta.toJson()).toJson());
    side.commit();
  }
  setState(*j, JobState::Installing);
  const OpResult r = j->isUpdate ? installer_->update(j->packagePath, j->meta) : installer_->install(j->packagePath, j->meta);
  Job* jj = find(id);
  if (!jj) return;
  report(*jj, r.ok, r.ok ? QString() : r.error);
  setState(*jj, r.ok ? JobState::Done : JobState::Failed, r.error);
  emit installedOrRemoved();
  emit jobFinished(id, r.ok);
  depFinished(id, r.ok);
}

void DownloadManager::report(const Job& j, bool ok, const QString& detail) {
  if (client_->token().isEmpty()) return;  // only signed-in users send install records
  client_->send("POST", "/api/v1/installations", {{"app_id", j.appId}, {"version", j.version}, {"action", ok ? (j.isUpdate ? "update" : "install") : "failed"}, {"detail", detail.left(300)}}, {});
}

void DownloadManager::pause(int id) {
  Job* j = find(id);
  if (!j || j->state != JobState::Downloading || !(active_.count(id) != 0)) return;
  active_.at(id).pausing = true;
  setState(*j, JobState::Paused);
  active_.at(id).reply->abort();
}

void DownloadManager::resume(int id) {
  Job* j = find(id);
  if (!j || (j->state != JobState::Paused)) return;
  startDownload(id);
}

void DownloadManager::cancel(int id) {
  Job* j = find(id);
  if (!j || j->state == JobState::Done || j->state == JobState::Failed || j->state == JobState::Canceled) return;
  if ((active_.count(id) != 0) && active_.at(id).reply) active_.at(id).reply->abort();
  QFile::remove(j->packagePath + ".part");
  setState(*j, JobState::Canceled);
  for (int dep : depsOf_.value(id)) cancel(dep);
  emit jobFinished(id, false);
  depFinished(id, false);
}

int DownloadManager::retry(int id) {
  const Job* j = job(id);
  if (!j || (j->state != JobState::Failed && j->state != JobState::Canceled)) return 0;
  const QString app = j->appId, name = j->name;
  const bool upd = j->isUpdate;
  const int n = enqueue(app, name, upd && !installer_->installedVersion(app).isEmpty());
  return n;
}

void DownloadManager::clearFinished() {
  jobs_.erase(std::remove_if(jobs_.begin(), jobs_.end(), [](const Job& j) { return j.state == JobState::Done || j.state == JobState::Failed || j.state == JobState::Canceled; }), jobs_.end());
  save();
  emit jobChanged(0);
}

void DownloadManager::save() const {
  QJsonArray arr;
  for (const Job& j : jobs_) {
    arr.append(QJsonObject{{"id", j.id}, {"app_id", j.appId}, {"name", j.name}, {"version", j.version}, {"update", j.isUpdate}, {"state", static_cast<int>(j.state)},
                           {"total", static_cast<double>(j.total)}, {"received", static_cast<double>(j.received)}, {"error", j.error}, {"finished", static_cast<double>(j.finishedAt)},
                           {"path", j.packagePath}, {"meta", j.meta.toJson()}});
  }
  QSaveFile f(dataDir_ + "/downloads.json");
  if (f.open(QIODevice::WriteOnly)) {
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    f.commit();
  }
}

void DownloadManager::load() {
  QFile f(dataDir_ + "/downloads.json");
  if (!f.open(QIODevice::ReadOnly)) return;
  for (const QJsonValue& v : QJsonDocument::fromJson(f.readAll()).array()) {
    const QJsonObject o = v.toObject();
    Job j;
    j.id = o["id"].toInt();
    j.appId = o["app_id"].toString();
    j.name = o["name"].toString();
    j.version = o["version"].toString();
    j.isUpdate = o["update"].toBool();
    j.state = static_cast<JobState>(o["state"].toInt());
    j.total = static_cast<qint64>(o["total"].toDouble());
    j.received = static_cast<qint64>(o["received"].toDouble());
    j.error = o["error"].toString();
    j.finishedAt = static_cast<qint64>(o["finished"].toDouble());
    j.packagePath = o["path"].toString();
    j.meta = PackageMeta::fromJson(o["meta"].toObject());
    // Jobs that were running when the app closed are resumable downloads, not lost ones.
    if (j.state == JobState::Downloading || j.state == JobState::Queued || j.state == JobState::WaitingForDependencies || j.state == JobState::Verifying || j.state == JobState::Installing)
      j.state = j.state == JobState::Downloading ? JobState::Paused : JobState::Failed;
    if (j.state == JobState::Failed && j.error.isEmpty()) j.error = "Interrupted when the store was closed. Retry to continue.";
    nextId_ = std::max(nextId_, j.id + 1);
    jobs_.push_back(j);
  }
}

}  // namespace screw::store
