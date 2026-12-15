#include "store_client.h"

#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkReply>

namespace screw::store {

bool isAcceptableServerUrl(const QUrl& url, QString* why) {
  auto bad = [&](const QString& m) {
    if (why) *why = m;
    return false;
  };
  if (!url.isValid() || url.host().isEmpty()) return bad("The store address is not a valid URL.");
  if (url.scheme() == "https") return true;
  const QString h = url.host();
  if (url.scheme() == "http" && (h == "localhost" || h == "127.0.0.1" || h == "::1")) return true;
  return bad("The store address must use https:// (plain http is only allowed for localhost).");
}

StoreClient::StoreClient(QObject* parent) : QObject(parent) { nam_.setTransferTimeout(30000); }

bool StoreClient::setServer(const QUrl& url, QString* why) {
  if (!isAcceptableServerUrl(url, why)) return false;
  server_ = url;
  return true;
}

QNetworkRequest StoreClient::request(const QString& path) const {
  QUrl u = server_;
  const int q = path.indexOf('?');
  u.setPath(server_.path() + (q < 0 ? path : path.left(q)));
  if (q >= 0) u.setQuery(path.mid(q + 1));
  QNetworkRequest r(u);
  r.setRawHeader("Accept", "application/json");
  r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
  if (!token_.isEmpty()) r.setRawHeader("Authorization", "Bearer " + token_.toUtf8());
  return r;
}

void StoreClient::finish(QNetworkReply* r, ApiCallback cb) {
  connect(r, &QNetworkReply::finished, this, [r, cb] {
    ApiReply out;
    out.status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = r->readAll();
    out.json = QJsonDocument::fromJson(body);
    if (r->error() != QNetworkReply::NoError && out.status == 0) {
      out.error = r->error() == QNetworkReply::SslHandshakeFailedError
                      ? "The store's secure connection could not be verified (certificate problem). Nothing was sent."
                      : "Cannot reach the store: " + r->errorString();
    } else if (out.status < 200 || out.status >= 300) {
      QString detail;
      const QJsonValue d = out.json.object()["detail"];
      if (d.isString()) detail = d.toString();
      else if (d.isArray() && !d.toArray().isEmpty()) detail = d.toArray().first().toObject()["msg"].toString();
      out.error = detail.isEmpty() ? QString("The store returned an error (HTTP %1).").arg(out.status) : detail;
    }
    r->deleteLater();
    if (cb) cb(out);
  });
}

void StoreClient::get(const QString& path, ApiCallback cb) {
  if (!server_.isValid()) {
    cb({0, {}, "No store server is configured. Open Settings > Store."});
    return;
  }
  finish(nam_.get(request(path)), std::move(cb));
}

void StoreClient::send(const QByteArray& verb, const QString& path, const QJsonObject& body, ApiCallback cb) {
  if (!server_.isValid()) {
    cb({0, {}, "No store server is configured. Open Settings > Store."});
    return;
  }
  QNetworkRequest r = request(path);
  r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
  finish(nam_.sendCustomRequest(r, verb, QJsonDocument(body).toJson(QJsonDocument::Compact)), std::move(cb));
}

void StoreClient::upload(const QString& path, const QString& fileField, const QString& filePath, const QMap<QString, QString>& fields, ApiCallback cb) {
  auto* file = new QFile(filePath);
  if (!file->open(QIODevice::ReadOnly)) {
    cb({0, {}, "Cannot read " + filePath});
    delete file;
    return;
  }
  auto* mp = new QHttpMultiPart(QHttpMultiPart::FormDataType);
  for (auto it = fields.begin(); it != fields.end(); ++it) {
    QHttpPart p;
    p.setHeader(QNetworkRequest::ContentDispositionHeader, QString("form-data; name=\"%1\"").arg(it.key()));
    p.setBody(it.value().toUtf8());
    mp->append(p);
  }
  QHttpPart fp;
  fp.setHeader(QNetworkRequest::ContentDispositionHeader, QString("form-data; name=\"%1\"; filename=\"%2\"").arg(fileField, QFileInfo(filePath).fileName()));
  fp.setBodyDevice(file);
  file->setParent(mp);
  mp->append(fp);
  QNetworkReply* r = nam_.post(request(path), mp);
  mp->setParent(r);
  finish(r, std::move(cb));
}

}  // namespace screw::store
