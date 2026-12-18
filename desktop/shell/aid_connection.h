#pragma once

#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <memory>
#include <mutex>

class QThread;

namespace screw::ai {
class AidClient;
}

namespace screw::shell {

class AidWorker;

/// The desktop's connection to the screw-aid service. All blocking socket work happens on one worker thread, so the
/// GUI never waits for the model or the daemon; results arrive as queued signals. Everything the desktop learns
/// from the service (replies, tool output, window requests) is untrusted data and is only ever displayed or checked.
class AidConnection : public QObject {
  Q_OBJECT
 public:
  enum class State { Disconnected, Connecting, Connected };
  explicit AidConnection(QObject* parent = nullptr);
  ~AidConnection() override;

  State state() const noexcept { return state_; }
  bool busy() const noexcept { return busy_; }
  QString mode() const { return mode_; }
  QString maxMode() const { return maxMode_; }
  QString model() const { return model_; }

  void connectToService(const QString& socketPath, const QString& mode, bool desktopCapable);
  void disconnectFromService();
  void sendPrompt(const QString& text);
  void cancel();
  void answerConfirm(qint64 id, bool allow);
  void answerDesktop(qint64 id, bool ok, const QString& text);
  /// A single-reply request (status, tools, set_mode, history, new_session, clear, view_session, delete_session).
  void rpc(const QString& op, const QString& key = {}, const QString& value = {});

 signals:
  void stateChanged(AidConnection::State s, const QString& message);
  void piece(const QString& text);
  void notice(const QString& text);
  void toolRequested(const QString& tool);
  void toolFinished(const QString& tool, bool ok, bool denied, const QString& text);
  void confirmRequested(qint64 id, const QString& tool, const QString& why, const QVariantMap& args, const QStringList& argv);
  void desktopRequested(qint64 id, const QString& tool, const QVariantMap& args);
  void done(const QString& text, const QString& stop, int steps, int toolCalls);
  void failed(const QString& message);          ///< The request failed (daemon error, or the connection was lost).
  void rpcReply(const QString& op, const QString& replyJson);

 private:
  friend class AidWorker;
  void setState(State s, const QString& message);

  QThread* thread_;
  AidWorker* worker_;
  std::shared_ptr<screw::ai::AidClient> client_;
  std::mutex clientMutex_;
  State state_ = State::Disconnected;
  bool busy_ = false;
  QString mode_, maxMode_, model_;
};

}  // namespace screw::shell
Q_DECLARE_METATYPE(screw::shell::AidConnection::State)
