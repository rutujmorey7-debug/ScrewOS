#include "desktop_view.h"

#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QTimer>
#include <QUrl>
#include <cmath>

#include "shell_context.h"

namespace screw::shell {

DesktopView::DesktopView(ShellContext& context, QWidget* parent) : QWidget(parent), ctx_(context) {
  folder_ = QDir::homePath() + "/Desktop";
  icons_ = new QListWidget(this);
  icons_->setViewMode(QListView::IconMode);
  icons_->setMovement(QListView::Free);  // drag icons to arrange them
  icons_->setFlow(QListView::TopToBottom);
  icons_->setWrapping(true);
  icons_->setResizeMode(QListView::Adjust);
  icons_->setIconSize(QSize(48, 48));
  icons_->setGridSize(QSize(96, 92));
  icons_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  icons_->setFrameShape(QFrame::NoFrame);
  icons_->setStyleSheet("QListWidget{background:transparent;color:#F0EEE7;border:none;} QListWidget::item:selected{background:rgba(255,106,56,0.35);border-radius:6px;}");
  icons_->setTextElideMode(Qt::ElideMiddle);
  icons_->setContextMenuPolicy(Qt::NoContextMenu);  // the desktop menu handles right-clicks
  connect(icons_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
    const QString path = item->data(Qt::UserRole).toString();
    if (QFileInfo(path).isDir()) emit ctx_.openRequested("org.screwos.finder", path);
    else if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) emit ctx_.notify("Cannot open file", "No application is registered for " + QFileInfo(path).fileName());
  });
  watcher_ = new QFileSystemWatcher(this);
  connect(watcher_, &QFileSystemWatcher::directoryChanged, this, [this] { reloadIcons(); });
  reloadIcons();

  ambient_ = new QTimer(this);
  ambient_->setInterval(66);  // about 15 fps: the animation is slow, so more would only burn CPU
  connect(ambient_, &QTimer::timeout, this, [this] {
    phase_ += 0.0035;
    update();
  });
  connect(&ctx_.themes(), &ThemeManager::themeChanged, this, [this] {
    updateTimer();
    update();
  });
  connect(&ctx_.themes(), &ThemeManager::motionChanged, this, [this] { updateTimer(); });
  updateTimer();
}

void DesktopView::reloadIcons() {
  icons_->clear();
  const QDir dir(folder_);
  if (!dir.exists()) return;  // no Desktop folder: show an empty desktop, not invented icons
  if (!watcher_->directories().contains(folder_)) watcher_->addPath(folder_);
  QFileIconProvider provider;
  for (const QFileInfo& fi : dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name)) {
    auto* item = new QListWidgetItem(provider.icon(fi), fi.fileName());
    item->setData(Qt::UserRole, fi.absoluteFilePath());
    item->setToolTip(fi.absoluteFilePath());
    icons_->addItem(item);
  }
}

int DesktopView::iconCount() const { return icons_->count(); }

void DesktopView::resizeEvent(QResizeEvent*) {
  icons_->setGeometry(8, ctx_.themes().theme().topBarHeight + 8, width() / 3, height() - 220);
}

void DesktopView::setSnapPreview(desktop::Snap zone) {
  if (zone == preview_) return;
  preview_ = zone;
  update();
}

void DesktopView::setAmbientAllowed(bool allowed) {
  ambientAllowed_ = allowed;
  updateTimer();
}

void DesktopView::updateTimer() {
  const bool run = ambientAllowed_ && ctx_.themes().ambientMotionAllowed() && isVisible();
  if (run && !ambient_->isActive()) ambient_->start();
  else if (!run && ambient_->isActive()) ambient_->stop();
}

void DesktopView::drawGradient(QPainter& p, const QString& name) {
  const core::Palette pal = desktop::resolvePalette(ctx_.themes().effective());
  QColor a("#080A0B"), b("#14191C"), glowA(QString::fromStdString(pal.accent)), glowB(QString::fromStdString(pal.secondary));
  if (name == "aurora") {
    a = QColor("#0B1417");
    b = QColor("#10242B");
    glowA = QColor(pal.secondary.c_str());
    glowB = QColor("#8B5CF6");
  } else if (name == "graphite") {
    a = QColor("#101214");
    b = QColor("#1B1F22");
    glowA = glowB = QColor("#A9B2B7");
  }
  if (!pal.dark) {
    a = QColor("#F0EEE7");
    b = QColor("#E4E1D6");
  }
  QLinearGradient base(0, 0, width() * 0.3, height());
  base.setColorAt(0, a);
  base.setColorAt(1, b);
  p.fillRect(rect(), base);
  if (ctx_.themes().effective().reducedGraphics) return;  // flat: no glows
  const double w = width(), h = height();
  auto blob = [&](double cx, double cy, double radius, QColor c, double alpha) {
    QRadialGradient g(cx, cy, radius);
    c.setAlphaF(alpha);
    g.setColorAt(0, c);
    c.setAlphaF(0);
    g.setColorAt(1, c);
    p.fillRect(rect(), g);
  };
  const double dx = std::sin(phase_) * w * 0.04, dy = std::cos(phase_ * 0.8) * h * 0.04;
  blob(w * 0.78 + dx, h * 0.18 + dy, std::max(w, h) * 0.55, glowA, pal.dark ? 0.20 : 0.18);
  blob(w * 0.15 - dx, h * 0.88 - dy, std::max(w, h) * 0.50, glowB, pal.dark ? 0.12 : 0.12);
}

void DesktopView::paintEvent(QPaintEvent*) {
  QPainter p(this);
  std::string err;
  const desktop::WallpaperSpec wp = desktop::parseWallpaper(ctx_.themes().theme().wallpaper, &err);
  using Kind = desktop::WallpaperSpec::Kind;
  if (wp.kind == Kind::Solid) {
    p.fillRect(rect(), QColor(QString::fromStdString(wp.value)));
  } else if (wp.kind == Kind::Image) {
    const QString path = QString::fromStdString(wp.value);
    if (path != imagePath_) {
      imagePath_ = path;
      image_ = QPixmap(path);
    }
    if (image_.isNull()) {
      drawGradient(p, "ember");  // unreadable image: fall back visibly rather than show black
    } else {
      const QPixmap scaled = image_.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
      p.drawPixmap((width() - scaled.width()) / 2, (height() - scaled.height()) / 2, scaled);
    }
  } else {
    drawGradient(p, QString::fromStdString(wp.value));
  }
  if (preview_ != desktop::Snap::None) {
    const desktop::Rect r = ctx_.windows().snapRect(preview_);
    QColor c(QString::fromStdString(ctx_.themes().theme().accent));
    c.setAlphaF(0.22);
    p.setPen(QPen(QColor(QString::fromStdString(ctx_.themes().theme().accent)), 2));
    p.setBrush(c);
    p.drawRoundedRect(QRect(r.x, r.y, r.w, r.h).adjusted(6, 6, -6, -6), 12, 12);
  }
}

void DesktopView::contextMenuEvent(QContextMenuEvent* e) {
  QMenu menu(this);
  menu.addAction("New Finder window", this, [this] { emit ctx_.openRequested("org.screwos.finder", {}); });
  menu.addAction("Open Desktop folder", this, [this] { emit ctx_.openRequested("org.screwos.finder", folder_); })->setEnabled(QDir(folder_).exists());
  menu.addSeparator();
  auto* wall = menu.addMenu("Wallpaper");
  for (const char* name : {"ember", "aurora", "graphite"}) {
    wall->addAction(QString(name).replace(0, 1, QString(name).left(1).toUpper()), this, [this, name] {
      desktop::Theme t = ctx_.themes().theme();
      t.wallpaper = std::string("gradient:") + name;
      ctx_.themes().setTheme(t);
    });
  }
  menu.addAction("Appearance settings…", this, [this] { emit ctx_.openRequested("org.screwos.appearance", {}); });
  QAction* reduced = menu.addAction("Reduced graphics");
  reduced->setCheckable(true);
  reduced->setChecked(ctx_.themes().theme().reducedGraphics);
  connect(reduced, &QAction::toggled, this, [this](bool on) {
    desktop::Theme t = ctx_.themes().theme();
    t.reducedGraphics = on;
    ctx_.themes().setTheme(t);
  });
  menu.addSeparator();
  menu.addAction("Refresh icons", this, [this] { reloadIcons(); });
  menu.exec(e->globalPos());
}

}  // namespace screw::shell
