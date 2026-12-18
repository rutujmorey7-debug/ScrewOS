// Audit of the SCREW OS application logo system: every app has a unique, transparent, multi-size PNG logo.
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QRegularExpression>
#include <QSet>

#include "app_icons.h"
#include "test_framework.h"


static void ensureApp() {
  static int argc = 1;
  static char name[] = "test_app_icons";
  static char* argv[] = {name, nullptr};
  static QGuiApplication* app = new QGuiApplication(argc, argv);
  (void)app;
}

static QStringList iconKeysIn(const QString& dir) {
  QStringList keys;
  for (const QFileInfo& fi : QDir(dir).entryInfoList({"*.desktop"})) {
    QFile f(fi.absoluteFilePath());
    if (!f.open(QIODevice::ReadOnly)) continue;
    for (const QByteArray& l : f.readAll().split('\n'))
      if (l.startsWith("Icon=")) keys << QString::fromUtf8(l.mid(5)).trimmed();
  }
  return keys;
}

SCREW_TEST(every_logo_has_all_sizes_alpha_and_is_unique) {
  ensureApp();
  const QStringList names = screw::appicons::allNames();
  CHECK(names.size() >= 25);
  QSet<QByteArray> hashes;
  for (const QString& n : names) {
    for (int s : {16, 32, 48, 64, 128, 256}) {
      QImage img(QString(":/screw-icons/%1/%2.png").arg(s).arg(n));
      CHECK(!img.isNull());
      CHECK(img.width() == s && img.height() == s);
      CHECK(img.hasAlphaChannel());
      CHECK(qAlpha(img.pixel(0, 0)) == 0);                 // transparent corner (rounded tile)
      CHECK(qAlpha(img.pixel(s / 2, s / 2)) > 200);       // opaque centre
    }
    QImage big(QString(":/screw-icons/256/%1.png").arg(n));
    const QByteArray h = QCryptographicHash::hash(QByteArray(reinterpret_cast<const char*>(big.constBits()), static_cast<qsizetype>(big.sizeInBytes())), QCryptographicHash::Sha1);
    CHECK(!hashes.contains(h));
    hashes.insert(h);
  }
}

SCREW_TEST(every_builtin_app_and_launcher_resolves_to_a_logo) {
  ensureApp();
  QFile f(QString(SCREW_SOURCE_DIR) + "/desktop/shell/builtin_apps.cpp");
  CHECK(f.open(QIODevice::ReadOnly));
  const QString src = QString::fromUtf8(f.readAll());
  QRegularExpressionMatchIterator it = QRegularExpression("a\\.id = \"(org\\.screwos\\.[a-z]+)\"").globalMatch(src);
  int apps = 0;
  QSet<QString> used;
  while (it.hasNext()) {
    const QString id = it.next().captured(1);
    ++apps;
    CHECK(screw::appicons::has(id));
    const QString r = screw::appicons::resolve(id);
    CHECK(!used.contains(r));  // no two apps share one logo
    used.insert(r);
    CHECK(!screw::appicons::pixmap(id, 24, 2.0).isNull());
  }
  CHECK(apps >= 11);
  for (const QString& dir : {QString(SCREW_SOURCE_DIR) + "/config/rootfs/usr/share/applications", QString(SCREW_SOURCE_DIR) + "/kryoffice/data"})
    for (const QString& k : iconKeysIn(dir)) CHECK(screw::appicons::has(k));
  CHECK(screw::appicons::has("screw-wincompat") && screw::appicons::has("wine"));
  CHECK(!screw::appicons::has("no-such-app"));
}

