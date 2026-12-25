#pragma once
#include <QDBusAbstractAdaptor>
#include <QDBusMessage>

#include "package_service.h"

namespace screw::pkg {

// The exported D-Bus API. Everything that can change the system goes through PackageService::start / refresh.
class PackageManagerAdaptor : public QDBusAbstractAdaptor {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.screwos.PackageManager1")
 public:
  explicit PackageManagerAdaptor(PackageService* s) : QDBusAbstractAdaptor(s), svc_(s) {
    connect(s, &PackageService::progress, this, &PackageManagerAdaptor::Progress);
    connect(s, &PackageService::logLine, this, &PackageManagerAdaptor::Log);
    connect(s, &PackageService::finished, this, &PackageManagerAdaptor::Finished);
  }

 public slots:
  // op: "install" | "remove" | "upgrade" | "upgrade-all". Returns an operation id; progress arrives as signals.
  void Start(const QString& op, const QStringList& targets, const QString& planHash, const QDBusMessage& msg) { svc_->start(op, targets, planHash, msg); }
  // Runs "apt-get update" (administrator authentication required).
  void Refresh(const QDBusMessage& msg) { svc_->refresh(msg); }
  // Operation id currently running, or "" when idle.
  QString CurrentOperation() { return svc_->currentOperation(); }

 signals:
  void Progress(const QString& opId, const QString& phase, double percent, const QString& message);
  void Log(const QString& opId, const QString& line);
  void Finished(const QString& opId, bool success, const QString& message);

 private:
  PackageService* svc_;
};

}  // namespace screw::pkg
