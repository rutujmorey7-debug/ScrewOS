#pragma once

#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>

#include <functional>

namespace screw::store {

/// True for https URLs and for plain http only to a loopback host (local development server).
bool isAcceptableServerUrl(const QUrl& url, QString* why = nullptr);

struct ApiReply {
  int status = 0;       ///< HTTP status, 0 = network error.
  QJsonDocument json;
  QString error;        ///< Human-readable; empty on success (2xx).
  bool ok() const { return error.isEmpty(); }
};
using ApiCallback = std::function<void(const ApiReply&)>;

/// JSON REST client for the SCREW PLAY STORE backend. TLS errors are never ignored.
class StoreClient : public QObject {
  Q_OBJECT
 public:
  explicit StoreClient(QObject* parent = nullptr);
  bool setServer(const QUrl& url, QString* why = nullptr);
  QUrl server() const { return server_; }
  void setToken(const QString& t) { token_ = t; }
  QString token() const { return token_; }
  QNetworkAccessManager* network() { return &nam_; }

  void get(const QString& path, ApiCallback cb);
  void send(const QByteArray& verb, const QString& path, const QJsonObject& body, ApiCallback cb);
  /// Multipart upload of one file field (+ text fields), used by the developer portal.
  void upload(const QString& path, const QString& fileField, const QString& filePath, const QMap<QString, QString>& fields, ApiCallback cb);
  QNetworkRequest request(const QString& path) const;

 private:
  void finish(QNetworkReply* r, ApiCallback cb);
  QNetworkAccessManager nam_;
  QUrl server_;
  QString token_;
};

}  // namespace screw::store
