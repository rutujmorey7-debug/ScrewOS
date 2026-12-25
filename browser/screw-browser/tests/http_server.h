#pragma once
#include <QTcpServer>
#include <QTcpSocket>
#include "feed_fixtures.h"

namespace {
class HttpServer : public QTcpServer {
 public:
  HttpServer() {
    connect(this, &QTcpServer::newConnection, this, [this] {
      while (QTcpSocket* s = nextPendingConnection()) {
        connect(s, &QTcpSocket::readyRead, s, [this, s] {
          const QByteArray req = s->readAll();
          QByteArray body, extra, type = "text/plain";
          if (req.startsWith("GET /rss")) { body = kRss; type = "application/rss+xml"; }
          else if (req.startsWith("GET /evil")) { body = "evil-data"; type = "application/octet-stream"; extra = "Content-Disposition: attachment; filename=\"../../evil.txt\"\r\n"; }
          else if (req.startsWith("GET /script")) { body = "#!/bin/sh\necho hi\n"; type = "application/octet-stream"; extra = "Content-Disposition: attachment; filename=\"run.sh\"\r\n"; }
          else if (req.startsWith("GET /page")) { body = "<html><head><title>Plain site</title></head><body style=\"font:20px sans-serif\"><p>hello world needle</p><p>needle two</p></body></html>"; type = "text/html"; }
          s->write("HTTP/1.1 200 OK\r\nContent-Type: " + type + "\r\n" + extra + "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
          s->disconnectFromHost();
        });
      }
    });
    listen(QHostAddress::LocalHost);
  }
  QString url(const QString& p) const { return QString("http://127.0.0.1:%1%2").arg(serverPort()).arg(p); }
};
}  // namespace
