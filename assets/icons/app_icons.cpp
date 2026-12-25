#include "app_icons.h"

#include <QDir>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>

// Q_INIT_RESOURCE must be used from the global namespace.
static void screwAppiconsInitResources() { Q_INIT_RESOURCE(appicons); }

namespace screw::appicons {
namespace {

const int kSizes[] = {16, 32, 48, 64, 128, 256};

void initResources() {
  static const bool once = [] {
    screwAppiconsInitResources();
    return true;
  }();
  (void)once;
}

QStringList names() {
  initResources();
  QStringList out;
  for (const QString& f : QDir(":/screw-icons/256").entryList({"*.png"})) out << f.chopped(4);
  return out;
}

}  // namespace

QStringList allNames() {
  static const QStringList n = names();
  return n;
}

QString resolve(const QString& keyIn) {
  QString k = keyIn.trimmed();
  if (k.isEmpty()) return {};
  if (k.startsWith("org.screwos.")) k = k.mid(12);
  if (k.startsWith("screw-")) k = k.mid(6);
  if (k.endsWith(".desktop")) k.chop(8);
  static const QHash<QString, QString> alias = {
      {"wine", "wincompat"},
      {"screw-wincompat", "wincompat"},
      {"application-x-executable", "appimage-launcher"},
      {"system-software-install", "pkg-installer"},
      {"system-file-manager", "explorer"},
      {"preferences-system", "settings"},
      {"utilities-terminal", "terminal"},
      {"utilities-system-monitor", "taskmanager"},
      {"accessories-calculator", "calculator"},
      {"accessories-text-editor", "notepad"},
      {"applications-graphics", "paint"},
      {"web-browser", "browser"},
      {"falkon", "browser"},
      {"kry-browse", "browser"},
      {"screw-browser", "browser"},
      {"multimedia-video-player", "mediaplayer"},
      {"image-x-generic", "imageviewer"},
      {"org.screwos.explorer", "explorer"},
      {"screw-appimage", "appimage-launcher"},
      {"screw-pkg", "pkg-installer"},
  };
  if (alias.contains(k)) k = alias.value(k);
  return allNames().contains(k) ? k : QString();
}

bool has(const QString& key) { return !resolve(key).isEmpty(); }

QPixmap pixmap(const QString& key, int logicalSize, qreal dpr) {
  const QString n = resolve(key);
  if (n.isEmpty() || logicalSize <= 0) return {};
  const int want = qRound(logicalSize * dpr);
  int use = kSizes[5];
  for (int s : kSizes) {
    if (s >= want) {
      use = s;
      break;
    }
  }
  static QMutex mutex;
  static QHash<QString, QPixmap> cache;
  const QString ck = QString("%1/%2/%3").arg(n).arg(want).arg(use);
  QMutexLocker lock(&mutex);
  auto it = cache.constFind(ck);
  if (it != cache.constEnd()) return *it;
  QPixmap src(QString(":/screw-icons/%1/%2.png").arg(use).arg(n));
  if (src.isNull()) return {};
  if (src.width() != want) src = src.scaled(want, want, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  src.setDevicePixelRatio(dpr);
  cache.insert(ck, src);
  return src;
}

QIcon icon(const QString& key) {
  const QString n = resolve(key);
  if (n.isEmpty()) return {};
  QIcon ic;
  for (int s : kSizes) ic.addFile(QString(":/screw-icons/%1/%2.png").arg(s).arg(n), QSize(s, s));
  return ic;
}

QString categoryLogo(const QString& c) {
  if (c == "folder") return "explorer";
  if (c == "setting") return "settings";
  if (c == "command") return "terminal";
  return "file";
}

}  // namespace screw::appicons
