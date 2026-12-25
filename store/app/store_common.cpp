#include <QPolygonF>
#include "store_common.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMessageBox>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <app_icons.h>

namespace screw::store_ui {

QString Config::dir() {
  const QString base = qEnvironmentVariableIsSet("XDG_CONFIG_HOME") ? qEnvironmentVariable("XDG_CONFIG_HOME") : QDir::homePath() + "/.config";
  return base + "/screw/store";
}

Config Config::load() {
  Config c;
  QFile f(dir() + "/config.json");
  if (f.open(QIODevice::ReadOnly)) {
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    c.server = o["server"].toString();
    c.theme = o["theme"].toString("system");
    c.dataDir = o["data_dir"].toString();
    c.autoUpdates = o["auto_updates"].toBool(true);
    c.notifications = o["notifications"].toBool(true);
    for (const QJsonValue& v : o["search_history"].toArray()) c.searchHistory << v.toString();
  }
  if (c.server.isEmpty() && qEnvironmentVariableIsSet("SCREW_STORE_URL")) c.server = qEnvironmentVariable("SCREW_STORE_URL");
  if (c.dataDir.isEmpty()) {
    const QString base = qEnvironmentVariableIsSet("XDG_DATA_HOME") ? qEnvironmentVariable("XDG_DATA_HOME") : QDir::homePath() + "/.local/share";
    c.dataDir = base + "/screw/store";
  }
  return c;
}

void Config::save() const {
  QDir().mkpath(dir());
  QJsonArray h;
  for (const QString& s : searchHistory) h.append(s);
  QSaveFile f(dir() + "/config.json");
  if (f.open(QIODevice::WriteOnly)) {
    f.write(QJsonDocument(QJsonObject{{"server", server}, {"theme", theme}, {"data_dir", dataDir}, {"auto_updates", autoUpdates}, {"notifications", notifications}, {"search_history", h}}).toJson());
    f.commit();
  }
}

QString Config::loadToken() {
  QFile f(dir() + "/session");
  return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
}

void Config::saveToken(const QString& t) {
  QDir().mkpath(dir());
  if (t.isEmpty()) {
    QFile::remove(dir() + "/session");
    return;
  }
  QSaveFile f(dir() + "/session");
  if (f.open(QIODevice::WriteOnly)) {
    f.write(t.toUtf8());
    f.commit();
    QFile::setPermissions(dir() + "/session", QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  }
}

QString humanSize(qint64 b) {
  if (b < 0) return "-";
  const char* u[] = {"B", "KB", "MB", "GB"};
  double v = static_cast<double>(b);
  int i = 0;
  while (v >= 1024 && i < 3) {
    v /= 1024;
    ++i;
  }
  return QString::number(v, 'f', i == 0 ? 0 : 1) + " " + u[i];
}

QPixmap appIconPixmap(Ctx& c, const QString& appId, const QString& serverIconPath, int px, qreal dpr, std::function<void()> onLoaded) {
  static QCache<QString, QPixmap> cache(200);
  static QSet<QString> pending;
  const QPixmap bundled = appicons::pixmap(appId, px, dpr);
  if (!bundled.isNull()) return bundled;  // SCREW OS's own apps use their designed logos
  if (!serverIconPath.isEmpty()) {
    const QString key = serverIconPath + "@" + QString::number(px);
    if (QPixmap* hit = cache.object(key)) return *hit;
    if (!pending.contains(key) && c.client->server().isValid()) {
      pending.insert(key);
      QNetworkReply* r = c.client->network()->get(c.client->request(serverIconPath));
      QObject::connect(r, &QNetworkReply::finished, r, [r, key, px, dpr, onLoaded] {
        QPixmap p;
        if (r->error() == QNetworkReply::NoError) p.loadFromData(r->readAll());
        pending.remove(key);
        if (!p.isNull()) {
          const int w = qRound(px * dpr);
          QPixmap s = p.scaled(w, w, Qt::KeepAspectRatio, Qt::SmoothTransformation);
          QPixmap rounded(w, w);
          rounded.fill(Qt::transparent);
          QPainter pr(&rounded);
          pr.setRenderHint(QPainter::Antialiasing);
          QPainterPath path;
          path.addRoundedRect(QRectF(0, 0, w, w), w * 0.22, w * 0.22);
          pr.setClipPath(path);
          pr.drawPixmap((w - s.width()) / 2, (w - s.height()) / 2, s);
          rounded.setDevicePixelRatio(dpr);
          cache.insert(key, new QPixmap(rounded));
          if (onLoaded) onLoaded();
        }
        r->deleteLater();
      });
    }
  }
  return appicons::pixmap("applications", px, dpr);  // generic logo until (or unless) the app's own icon arrives
}

// Small glyph images for the style sheet (it can only reference files), drawn once into the cache folder.
static QString glyphFile(const QString& kind, bool dark) {
  const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  QDir().mkpath(dir);
  const QString path = QString("%1/%2-%3.png").arg(dir, kind, kind == "check" ? "w" : (dark ? "d" : "l"));
  if (QFile::exists(path)) return path;
  QPixmap pm(24, 24);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  QPen pen(kind == "check" ? QColor("white") : (dark ? QColor("#c8ccd2") : QColor("#5f6670")), 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(pen);
  if (kind == "check") p.drawPolyline(QPolygonF{QPointF(5, 12.5), QPointF(10, 17), QPointF(19, 7)});
  else p.drawPolyline(QPolygonF{QPointF(5, 9), QPointF(12, 16), QPointF(19, 9)});
  p.end();
  pm.save(path);
  return path;
}

QString styleSheet(bool dark) {
  const QString bg = dark ? "#202124" : "#f3f4f6", card = dark ? "#2b2c30" : "#ffffff", text = dark ? "#f1f3f4" : "#1f2328", sub = dark ? "#a0a4ab" : "#5f6670",
                border = dark ? "#3a3c42" : "#e1e4e8", accent = "#2563eb", hover = dark ? "#34363c" : "#eef1f5", input = dark ? "#26272b" : "#ffffff";
  return QString(R"(
QWidget { color: %1; background: transparent; font-size: 13px; }
QDialog, QMessageBox, QInputDialog { background: %2; }
QWidget#storeRoot, QWidget#page, QScrollArea, QScrollArea > QWidget > QWidget { background: %2; }
QScrollArea { border: none; }
QScrollArea > QWidget { background: %2; }
QCheckBox { background: transparent; spacing: 8px; }
QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid %8; border-radius: 4px; background: %7; }
QCheckBox::indicator:checked { background: %6; border-color: %6; image: url(%10); }
QStackedWidget, QSplitter { background: %2; }
QFrame#card, QWidget#card { background: %3; border: 1px solid %4; border-radius: 12px; }
QListWidget#nav { background: %3; border: none; border-right: 1px solid %4; outline: 0; padding: 8px 6px; }
QListWidget#nav::item { padding: 9px 12px; border-radius: 8px; margin: 1px 0; }
QListWidget#nav::item:hover { background: %5; }
QListWidget#nav::item:selected { background: %5; color: %6; font-weight: 600; }
QLineEdit, QComboBox, QSpinBox, QTextEdit, QPlainTextEdit { background: %7; border: 1px solid %4; border-radius: 8px; padding: 6px 10px; selection-background-color: %6; }
QLineEdit:focus, QComboBox:focus, QTextEdit:focus { border: 1px solid %6; }
QComboBox { padding-right: 26px; }
QComboBox::drop-down { border: none; width: 24px; }
QComboBox::down-arrow { image: url(%11); width: 10px; height: 10px; }
QComboBox QAbstractItemView { background: %3; border: 1px solid %4; selection-background-color: %5; selection-color: %1; }
QPushButton { background: %3; border: 1px solid %4; border-radius: 8px; padding: 7px 16px; }
QPushButton:hover { background: %5; }
QPushButton:disabled { color: %8; }
QPushButton#primary { background: %6; color: white; border: 1px solid %6; font-weight: 600; }
QPushButton#primary:hover { background: #1d4fd8; }
QPushButton#primary:disabled { background: %5; color: %8; border: 1px solid %4; }
QPushButton#danger { color: #e5484d; }
QPushButton#chip { border-radius: 14px; padding: 5px 14px; }
QPushButton#chip:checked { background: %6; color: white; border-color: %6; }
QTableWidget, QListView, QTreeWidget { background: %3; border: 1px solid %4; border-radius: 10px; gridline-color: %4; outline: 0; }
QListView#grid { background: transparent; border: none; }
QHeaderView::section { background: %3; border: none; border-bottom: 1px solid %4; padding: 6px; color: %8; }
QTableWidget::item:selected, QListView::item:selected, QTreeWidget::item:selected { background: %5; color: %1; }
QProgressBar { background: %5; border: none; border-radius: 4px; max-height: 8px; text-align: center; }
QProgressBar::chunk { background: %6; border-radius: 4px; }
QTabWidget::pane { border: 1px solid %4; border-radius: 10px; background: %3; top: -1px; }
QTabBar::tab { padding: 8px 16px; border: none; color: %8; }
QTabBar::tab:selected { color: %6; border-bottom: 2px solid %6; }
QScrollBar:vertical { background: transparent; width: 10px; } QScrollBar::handle:vertical { background: %4; border-radius: 5px; min-height: 30px; }
QScrollBar:horizontal { background: transparent; height: 10px; } QScrollBar::handle:horizontal { background: %4; border-radius: 5px; min-width: 30px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QLabel#muted { color: %8; }
QLabel#toast { background: %9; color: white; border-radius: 10px; padding: 10px 16px; }
QMenu { background: %3; border: 1px solid %4; border-radius: 8px; padding: 4px; }
QMenu::item { padding: 6px 18px; border-radius: 6px; } QMenu::item:selected { background: %5; }
QToolTip { background: %3; color: %1; border: 1px solid %4; }
)").arg(text, bg, card, border, hover, accent, input, sub, "#323232", glyphFile("check", dark), glyphFile("chevron", dark));
}

QLabel* heading(const QString& text, int px) {
  auto* l = new QLabel(text);
  // A font, not a per-widget style sheet: a widget style sheet shadows the app-wide `QWidget { color }` rule,
  // which left headings dark-on-dark in the dark theme.
  QFont f = l->font();
  f.setPixelSize(px);
  f.setWeight(QFont::DemiBold);
  l->setFont(f);
  return l;
}

QLabel* muted(const QString& text) {
  auto* l = new QLabel(text);
  l->setObjectName("muted");
  l->setWordWrap(true);
  l->setStyleSheet("background: transparent;");
  return l;
}

QWidget* emptyState(const QString& title, const QString& detail, const QString& logo) {
  auto* w = new QWidget;
  auto* col = new QVBoxLayout(w);
  col->setAlignment(Qt::AlignCenter);
  auto* pic = new QLabel;
  pic->setPixmap(appicons::pixmap(logo, 72, w->devicePixelRatioF()));
  pic->setAlignment(Qt::AlignCenter);
  pic->setStyleSheet("background: transparent;");
  col->addWidget(pic);
  auto* t = heading(title, 17);
  t->setAlignment(Qt::AlignCenter);
  col->addWidget(t);
  auto* d = muted(detail);
  d->setAlignment(Qt::AlignCenter);
  d->setMaximumWidth(460);
  col->addWidget(d, 0, Qt::AlignHCenter);
  return w;
}

QWidget* errorState(const QString& message, std::function<void()> retry) {
  QWidget* w = emptyState("Something went wrong", message, "store");
  auto* b = new QPushButton("Try again");
  QObject::connect(b, &QPushButton::clicked, b, [retry] { if (retry) retry(); });
  w->layout()->addWidget(b);
  static_cast<QVBoxLayout*>(w->layout())->setAlignment(b, Qt::AlignHCenter);
  return w;
}

bool confirm(QWidget* parent, const QString& title, const QString& text, const QString& okText, bool danger) {
  QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
  QPushButton* ok = box.addButton(okText, QMessageBox::AcceptRole);
  if (danger) ok->setObjectName("danger");
  box.addButton("Cancel", QMessageBox::RejectRole);
  box.setDefaultButton(box.buttons().last() ? qobject_cast<QPushButton*>(box.buttons().last()) : nullptr);
  box.exec();
  return box.clickedButton() == ok;
}

}  // namespace screw::store_ui
