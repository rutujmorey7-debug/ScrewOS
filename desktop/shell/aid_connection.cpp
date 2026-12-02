#include "aid_connection.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QThread>

#include "screw/ai/aid.h"

namespace screw::shell {

using screw::core::JsonValue;

namespace {
QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string field(const JsonValue& v, const char* k) {
  const JsonValue* f = v.find(k);
  return f != nullptr && f->isString() ? f->text : std::string();
}
bool boolField(const JsonValue& v, const char* k) {
  const JsonValue* f = v.find(k);
  return f != nullptr && f->isBool() && f->boolean;
}
}  // namespace

/// Lives on the worker thread. Owns no GUI objects; talks to AidConnection only through signals.
class AidWorker : public QObject {
  Q_OBJECT
 public:
  explicit AidWorker(AidConnection* owner) : owner_(owner) {}

 public slots:
  void doConnect(const QString& path, const QString& mode, bool desktop) {
    screw::ai::PermissionMode m = screw::ai::PermissionMode::ReadOnly;
    screw::ai::parsePermissionMode(mode.toStdString(), &m);
    auto c = std::make_shared<screw::ai::AidClient>();
    c->setDesktopCapable(desktop);
    JsonValue hello;
    const core::Status s = c->connect(path.toStdString(), "screw-desktop", m, &hello);
    if (!s.isOk()) {
      emit connectResult(false, qs(s.message()), {}, {}, {});
      return;
    }
    {
      std::lock_guard<std::mutex> g(owner_->clientMutex_);
      owner_->client_ = c;
    }
    const JsonValue* model = hello.find("model");
    emit connectResult(true, {}, qs(field(hello, "mode")), qs(field(hello, "max_mode")), model != nullptr && model->isString() ? qs(model->text) : QString());
  }

  void doChat(const QString& text) {
    std::shared_ptr<screw::ai::AidClient> c;
    {
      std::lock_guard<std::mutex> g(owner_->clientMutex_);
      c = owner_->client_;
    }
    if (!c) {
      emit chatFailed("not connected to the AI service", true);
      return;
    }
    bool gotDone = false;
    const core::Status s = c->chat(text.toStdString(), [&](const JsonValue& f) {
      const std::string type = field(f, "type");
      if (type == "piece") emit piece(qs(field(f, "text")));
      else if (type == "notice") emit notice(qs(field(f, "text")));
      else if (type == "tool_request") emit toolRequested(qs(field(f, "tool")));
      else if (type == "tool_result") emit toolFinished(qs(field(f, "tool")), boolField(f, "ok"), boolField(f, "denied"), qs(field(f, "text")));
      else if (type == "confirm" || type == "desktop_request") {
        QVariantMap args;
        if (const JsonValue* a = f.find("args"))
          for (const auto& [k, v] : a->members) args.insert(qs(k), qs(v.text));
        const qint64 id = f.find("id") != nullptr ? f.find("id")->asInt().value_or(-1) : -1;
        if (type == "confirm") {
          QStringList argv;
          if (const JsonValue* av = f.find("argv"))
            for (const auto& x : av->items) argv << qs(x.text);
          emit confirmRequested(id, qs(field(f, "tool")), qs(field(f, "why")), args, argv);
        } else {
          emit desktopRequested(id, qs(field(f, "tool")), args);
        }
      } else if (type == "done") {
        gotDone = true;
        emit done(qs(field(f, "text")), qs(field(f, "stop")), f.find("steps") != nullptr ? static_cast<int>(f.find("steps")->asInt().value_or(0)) : 0,
                  f.find("tool_calls") != nullptr ? static_cast<int>(f.find("tool_calls")->asInt().value_or(0)) : 0);
      }
    });
    if (!s.isOk() && !gotDone) {
      // A daemon "error" frame leaves the connection usable; a lost connection does not.
      const QString msg = qs(s.message());
      const bool lost = msg.contains("connection to the AI service lost") || msg.contains("did not answer") || msg.contains("malformed reply");
      emit chatFailed(msg, lost);
    }
  }

  void doRpc(const QString& op, const QString& key, const QString& value) {
    std::shared_ptr<screw::ai::AidClient> c;
    {
      std::lock_guard<std::mutex> g(owner_->clientMutex_);
      c = owner_->client_;
    }
    if (!c) {
      emit rpcDone(op, "{\"type\":\"error\",\"message\":\"not connected\"}", true);
      return;
    }
    JsonValue req = JsonValue::makeObject(), rep;
    req.set("op", JsonValue::makeString(op.toStdString()));
    if (!key.isEmpty()) req.set(key.toStdString(), JsonValue::makeString(value.toStdString()));
    const core::Status s = c->request(req, &rep);
    if (!s.isOk()) {
      emit rpcDone(op, QString("{\"type\":\"error\",\"message\":%1}").arg(qs(core::toJson(JsonValue::makeString(s.message())))), true);
      return;
    }
    emit rpcDone(op, qs(core::toJson(rep)), false);
  }

 signals:
  void connectResult(bool ok, const QString& error, const QString& mode, const QString& maxMode, const QString& model);
  void piece(const QString&);
  void notice(const QString&);
  void toolRequested(const QString&);
  void toolFinished(const QString&, bool, bool, const QString&);
  void confirmRequested(qint64, const QString&, const QString&, const QVariantMap&, const QStringList&);
  void desktopRequested(qint64, const QString&, const QVariantMap&);
  void done(const QString&, const QString&, int, int);
  void chatFailed(const QString& message, bool connectionLost);
  void rpcDone(const QString& op, const QString& json, bool connectionLost);

 private:
  AidConnection* owner_;
};

AidConnection::AidConnection(QObject* parent) : QObject(parent) {
  qRegisterMetaType<AidConnection::State>();
  thread_ = new QThread(this);
  worker_ = new AidWorker(this);
  worker_->moveToThread(thread_);
  connect(thread_, &QThread::finished, worker_, &QObject::deleteLater);
  connect(worker_, &AidWorker::connectResult, this, [this](bool ok, const QString& err, const QString& mode, const QString& maxMode, const QString& model) {
    if (ok) {
      mode_ = mode;
      maxMode_ = maxMode;
      model_ = model;
      setState(State::Connected, model.isEmpty() ? "connected (the service has no model loaded)" : "connected: " + model);
    } else {
      setState(State::Disconnected, err);
    }
  });
  connect(worker_, &AidWorker::piece, this, &AidConnection::piece);
  connect(worker_, &AidWorker::notice, this, &AidConnection::notice);
  connect(worker_, &AidWorker::toolRequested, this, &AidConnection::toolRequested);
  connect(worker_, &AidWorker::toolFinished, this, &AidConnection::toolFinished);
  connect(worker_, &AidWorker::confirmRequested, this, &AidConnection::confirmRequested);
  connect(worker_, &AidWorker::desktopRequested, this, &AidConnection::desktopRequested);
  connect(worker_, &AidWorker::done, this, [this](const QString& t, const QString& stop, int steps, int calls) {
    busy_ = false;
    emit done(t, stop, steps, calls);
  });
  connect(worker_, &AidWorker::chatFailed, this, [this](const QString& m, bool lost) {
    busy_ = false;
    if (lost) {
      std::lock_guard<std::mutex> g(clientMutex_);
      client_.reset();
    }
    emit failed(m);
    if (lost) setState(State::Disconnected, m);
  });
  connect(worker_, &AidWorker::rpcDone, this, [this](const QString& op, const QString& json, bool lost) {
    if (lost) {
      std::lock_guard<std::mutex> g(clientMutex_);
      client_.reset();
      setState(State::Disconnected, "connection to the AI service lost");
    }
    if (op == "set_mode" && !lost) {
      const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
      if (o.value("type").toString() == "mode") mode_ = o.value("mode").toString();  // what the service really granted
    }
    emit rpcReply(op, json);
  });
  thread_->start();
}

AidConnection::~AidConnection() {
  {
    std::lock_guard<std::mutex> g(clientMutex_);
    if (client_) client_->abort();  // unblocks a request that is waiting for the model
  }
  thread_->quit();
  thread_->wait(3000);
}

void AidConnection::setState(State s, const QString& message) {
  state_ = s;
  emit stateChanged(s, message);
}

void AidConnection::connectToService(const QString& socketPath, const QString& mode, bool desktopCapable) {
  disconnectFromService();
  setState(State::Connecting, "connecting...");
  QMetaObject::invokeMethod(worker_, "doConnect", Qt::QueuedConnection, Q_ARG(QString, socketPath), Q_ARG(QString, mode), Q_ARG(bool, desktopCapable));
}

void AidConnection::disconnectFromService() {
  std::shared_ptr<screw::ai::AidClient> old;
  {
    std::lock_guard<std::mutex> g(clientMutex_);
    old = client_;
    client_.reset();
  }
  if (old) old->abort();
  if (state_ != State::Disconnected) setState(State::Disconnected, "disconnected");
}

void AidConnection::sendPrompt(const QString& text) {
  busy_ = true;
  QMetaObject::invokeMethod(worker_, "doChat", Qt::QueuedConnection, Q_ARG(QString, text));
}

void AidConnection::cancel() {
  std::shared_ptr<screw::ai::AidClient> c;
  {
    std::lock_guard<std::mutex> g(clientMutex_);
    c = client_;
  }
  if (c) c->cancel();
}

void AidConnection::answerConfirm(qint64 id, bool allow) {
  std::shared_ptr<screw::ai::AidClient> c;
  {
    std::lock_guard<std::mutex> g(clientMutex_);
    c = client_;
  }
  if (c) c->answerConfirm(id, allow);
}

void AidConnection::answerDesktop(qint64 id, bool ok, const QString& text) {
  std::shared_ptr<screw::ai::AidClient> c;
  {
    std::lock_guard<std::mutex> g(clientMutex_);
    c = client_;
  }
  if (c) c->answerDesktop(id, ok, text.toStdString());
}

void AidConnection::rpc(const QString& op, const QString& key, const QString& value) {
  QMetaObject::invokeMethod(worker_, "doRpc", Qt::QueuedConnection, Q_ARG(QString, op), Q_ARG(QString, key), Q_ARG(QString, value));
}

}  // namespace screw::shell

#include "aid_connection.moc"
