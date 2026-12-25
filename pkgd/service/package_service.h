// screw-pkgd: the only component that changes the installed package set from the Play Store.
// It runs as root on the system D-Bus, never executes anything built from UI text, and refuses to act
// unless polkit confirms the *caller* is an authenticated administrator.
#pragma once
#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <functional>
#include <memory>

#include "apt_catalog.h"
#include "pkg_types.h"

namespace screw::pkg {

inline constexpr const char* kServiceName = "org.screwos.PackageManager";
inline constexpr const char* kObjectPath = "/org/screwos/PackageManager";
inline constexpr const char* kInterface = "org.screwos.PackageManager1";
inline constexpr const char* kPolkitAction = "org.screwos.packagemanager.modify";

// Asks "may this bus caller do this?". Production: polkit. Tests inject their own (there is no flag that
// disables authorisation in the shipped binary).
class Authorizer {
 public:
  virtual ~Authorizer() = default;
  // `done(authorized, error)` is called exactly once, possibly after the user answered an auth dialog.
  virtual void check(const QString& busName, const QString& actionId, std::function<void(bool, QString)> done) = 0;
};

class PolkitAuthorizer : public Authorizer {
 public:
  explicit PolkitAuthorizer(QDBusConnection bus, QString service = "org.freedesktop.PolicyKit1", QString path = "/org/freedesktop/PolicyKit1/Authority")
      : bus_(std::move(bus)), service_(std::move(service)), path_(std::move(path)) {}
  void check(const QString& busName, const QString& actionId, std::function<void(bool, QString)> done) override;

 private:
  QDBusConnection bus_;
  QString service_, path_;
};

// Builds apt-get argument vectors. Pure functions, so the exact command lines are unit-tested.
struct AptCommand {
  QString program;
  QStringList args;
  QStringList env;  // complete environment, NAME=value
};

struct ServiceConfig {
  QString aptGet = "/usr/bin/apt-get";
  QStringList extraAptArgs;   // tests only (set from code, never from the command line)
  QString logPath = "/var/log/screw/pkgd.log";
  int idleExitMs = 60000;     // 0 = never exit when idle
  CatalogOptions catalog;     // buildAppList is forced off: the service only plans
};

AptCommand buildCommand(const ServiceConfig& cfg, Op op, const Plan& plan, bool refresh);

struct StatusLine {
  enum Kind { None, Download, Install, Error, ConfFile } kind = None;
  QString subject;
  double percent = 0;
  QString message;
};
StatusLine parseStatusLine(const QString& line);

class PackageService : public QObject {
  Q_OBJECT
 public:
  PackageService(QDBusConnection bus, Authorizer* authorizer, ServiceConfig cfg = {}, QObject* parent = nullptr);
  ~PackageService() override;
  bool registerOnBus(QString* error = nullptr);

  // D-Bus entry points (called by the adaptor).
  void start(const QString& op, const QStringList& targets, const QString& planHash, const QDBusMessage& msg);
  void refresh(const QDBusMessage& msg);
  QString currentOperation() const { return busy_ ? opId_ : QString(); }

 signals:
  void progress(const QString& opId, const QString& phase, double percent, const QString& message);
  void logLine(const QString& opId, const QString& line);
  void finished(const QString& opId, bool success, const QString& message);

 private:
  void fail(const QDBusMessage& msg, const QString& errorName, const QString& text);
  void authorizeThenRun(const QDBusMessage& msg, std::function<void(const QString& uidText)> run);
  void runCommand(const AptCommand& cmd, const QString& description);
  void onStdout();
  void onFinished(int code, QProcess::ExitStatus st);
  void audit(const QString& line);
  void rearmIdle();

  QDBusConnection bus_;
  Authorizer* auth_;
  ServiceConfig cfg_;
  bool busy_ = false;
  QString opId_;
  int nextId_ = 1;
  std::unique_ptr<QProcess> proc_;
  QByteArray buf_;
  QString lastError_;
  QString description_;
  QTimer idle_;
};

}  // namespace screw::pkg
