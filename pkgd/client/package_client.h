// Client side of screw-pkgd for the (unprivileged) Play Store. Only talks D-Bus; builds no commands.
#pragma once
#include <QDBusConnection>
#include <QObject>

#include "pkg_types.h"

namespace screw::pkg {

class PackageClient : public QObject {
  Q_OBJECT
 public:
  explicit PackageClient(QDBusConnection bus = QDBusConnection::systemBus(), QObject* parent = nullptr);

  // Starts an operation the user already reviewed: `plan` must come from AptCatalog::plan() and be ok().
  void start(const Plan& plan);
  void refresh();
  bool busy() const { return !currentOp_.isEmpty() || pending_; }
  QString currentOperation() const { return currentOp_; }

 signals:
  // Request accepted (after the administrator authenticated): operation id.
  void started(const QString& opId);
  // Request rejected: short error name (Busy, NotAuthorized, PlanMismatch, Refused, ...) and text for the user.
  void rejected(const QString& errorName, const QString& text);
  void progress(const QString& opId, const QString& phase, double percent, const QString& message);
  void log(const QString& opId, const QString& line);
  void finished(const QString& opId, bool success, const QString& message);

 private slots:
  void onProgress(const QString& opId, const QString& phase, double percent, const QString& message);
  void onLog(const QString& opId, const QString& line);
  void onFinished(const QString& opId, bool success, const QString& message);

 private:
  void call(const QString& method, const QVariantList& args);
  QDBusConnection bus_;
  QString currentOp_;
  bool pending_ = false;
};

}  // namespace screw::pkg
