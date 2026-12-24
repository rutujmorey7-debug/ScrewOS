#include "desktop_view.h"

#include <QColorDialog>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFile>
#include <QFileIconProvider>
#include <app_icons.h>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QUrl>

#include "shell_context.h"

namespace screw::shell {

constexpr int kGridW = 78;
constexpr int kGridH = 68;

/// Icon view whose items snap to the grid after being dragged.
class IconList : public QListWidget {
 public:
  using QListWidget::QListWidget;
  void snapToGrid() {
    for (int i = 0; i < count(); ++i) {
      QListWidgetItem* it = item(i);
      const QRect r = visualItemRect(it);
      const int col = std::max(0, (r.left() + kGridW / 2) / kGridW);
      const int row = std::max(0, (r.top() + kGridH / 2) / kGridH);
      setPositionForIndex(QPoint(col * kGridW, row * kGridH), indexFromItem(it));
    }
  }
  void arrange() {
    const int rows = std::max(1, viewport()->height() / kGridH);
    for (int i = 0; i < count(); ++i) setPositionForIndex(QPoint((i / rows) * kGridW, (i % rows) * kGridH), indexFromItem(item(i)));
  }

 protected:
  void mouseReleaseEvent(QMouseEvent* e) override {
    QListWidget::mouseReleaseEvent(e);
    if (e->button() == Qt::LeftButton) snapToGrid();
  }
};

DesktopView::DesktopView(ShellContext& context, QWidget* parent) : QWidget(parent), ctx_(context) {
  folder_ = QDir::homePath() + "/Desktop";
  icons_ = new IconList(this);
  icons_->setViewMode(QListView::IconMode);
  icons_->setMovement(QListView::Free);  // drag icons to arrange them
  icons_->setFlow(QListView::TopToBottom);
  icons_->setWrapping(true);
  icons_->setResizeMode(QListView::Adjust);
  icons_->setIconSize(QSize(32, 32));
  icons_->setGridSize(QSize(kGridW, kGridH));
  icons_->setSpacing(0);
  icons_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  icons_->setFrameShape(QFrame::NoFrame);
  icons_->setWordWrap(true);
  icons_->setStyleSheet("QListWidget{background:transparent;color:white;border:none;} QListWidget::item:selected{background:#0A246A;color:white;}");
  icons_->setTextElideMode(Qt::ElideMiddle);
  icons_->setContextMenuPolicy(Qt::NoContextMenu);  // the desktop menu handles right-clicks
  connect(icons_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
    const QString path = item->data(Qt::UserRole).toString();
    if (QFileInfo(path).isDir()) emit ctx_.openRequested("org.screwos.explorer", path);
    else if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) emit ctx_.notify("Cannot open file", "No application is registered for " + QFileInfo(path).fileName());
  });
  watcher_ = new QFileSystemWatcher(this);
  connect(watcher_, &QFileSystemWatcher::directoryChanged, this, [this] { reloadIcons(); });
  connect(&ctx_.themes(), &ThemeManager::themeChanged, this, [this] { update(); });
  reloadIcons();
}

void DesktopView::reloadIcons() {
  icons_->clear();
  const QDir dir(folder_);
  if (!dir.exists()) return;  // no Desktop folder: show an empty desktop, not invented icons
  if (!watcher_->directories().contains(folder_)) watcher_->addPath(folder_);
  QFileIconProvider provider;
  for (const QFileInfo& fi : dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name)) {
    QIcon ic = provider.icon(fi);
    if (fi.suffix() == "desktop") {  // launchers show the application's bundled logo (Icon= key, else the file name)
      QString key;
      QFile f(fi.absoluteFilePath());
      if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        for (const QByteArray& line : f.read(64 * 1024).split('\n'))
          if (line.startsWith("Icon=")) key = QString::fromUtf8(line.mid(5)).trimmed();
      }
      for (const QString& k : {key, fi.completeBaseName()}) {
        const QIcon logo = appicons::icon(k);
        if (!logo.isNull()) {
          ic = logo;
          break;
        }
      }
    }
    auto* item = new QListWidgetItem(ic, fi.fileName());
    item->setData(Qt::UserRole, fi.absoluteFilePath());
    item->setToolTip(fi.absoluteFilePath());
    icons_->addItem(item);
  }
  icons_->arrange();
}

void DesktopView::arrangeIcons() { icons_->arrange(); }
int DesktopView::iconCount() const { return icons_->count(); }

void DesktopView::resizeEvent(QResizeEvent*) { icons_->setGeometry(4, 4, width() - 8, height() - 8); }

void DesktopView::setSnapPreview(desktop::Snap zone) {
  if (zone == preview_) return;
  preview_ = zone;
  update();
}

QString DesktopView::createNew(bool folder) {
  QDir().mkpath(folder_);
  const QString base = folder ? "New Folder" : "New Text Document";
  const QString ext = folder ? "" : ".txt";
  QString path;
  for (int n = 1; n < 1000; ++n) {
    path = folder_ + "/" + base + (n == 1 ? "" : QString(" (%1)").arg(n)) + ext;
    if (!QFileInfo::exists(path)) break;
  }
  bool ok = false;
  if (folder) {
    ok = QDir().mkdir(path);
  } else {
    QFile f(path);
    ok = f.open(QIODevice::WriteOnly | QIODevice::NewOnly);
  }
  if (!ok) {
    emit ctx_.notify("Cannot create item", "Could not create " + path);
    return {};
  }
  reloadIcons();
  return path;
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
      scaledFor_ = QSize();
    }
    if (image_.isNull()) {
      p.fillRect(rect(), QColor("#3A6EA5"));  // unreadable image: show the default colour, not black
    } else {
      if (scaledFor_ != size()) {  // smooth scaling once per size, not on every repaint
        scaled_ = image_.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        scaledFor_ = size();
      }
      p.drawPixmap((width() - scaled_.width()) / 2, (height() - scaled_.height()) / 2, scaled_);
    }
  } else {
    // Static subtle vertical gradients (legacy names from older settings files).
    const QString name = QString::fromStdString(wp.value);
    QColor top("#3A6EA5"), bottom("#1F3F66");
    if (name == "aurora") { top = QColor("#2F7D7A"); bottom = QColor("#1B4A4F"); }
    else if (name == "graphite") { top = QColor("#6B7075"); bottom = QColor("#3C4044"); }
    else if (name == "ember") { top = QColor("#8A4B3A"); bottom = QColor("#4A2A22"); }
    QLinearGradient g(0, 0, 0, height());
    g.setColorAt(0, top);
    g.setColorAt(1, bottom);
    p.fillRect(rect(), g);
  }
  if (preview_ != desktop::Snap::None) {
    const desktop::Rect r = ctx_.windows().snapRect(preview_);
    QPen pen(QColor("#FFFFFF"), 3, Qt::DotLine);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRect(r.x, r.y, r.w, r.h).adjusted(2, 2, -3, -3));
  }
}

void DesktopView::contextMenuEvent(QContextMenuEvent* e) {
  QMenu menu(this);
  auto& wm = ctx_.windows();
  menu.addAction("Open Desktop folder", this, [this] { emit ctx_.openRequested("org.screwos.explorer", folder_); })->setEnabled(QDir(folder_).exists());
  auto* newMenu = menu.addMenu("New");
  newMenu->addAction("Folder", this, [this] { createNew(true); });
  newMenu->addAction("Text Document", this, [this] { createNew(false); });
  menu.addSeparator();
  menu.addAction("Arrange Icons", this, [this] { arrangeIcons(); });
  menu.addAction("Refresh", this, [this] { reloadIcons(); });
  menu.addSeparator();
  auto* wall = menu.addMenu("Wallpaper");
  for (const char* n : {"Blue", "Aurora", "Ember", "Violet", "Forest", "Graphite"}) {
    const QString f = QString("/usr/share/backgrounds/screw/screw-%1.jpg").arg(QString(n).toLower() == "blue" ? "default" : QString(n).toLower());
    if (!QFile::exists(f)) continue;  // only offer pictures that are installed
    wall->addAction(QString("SCREW ") + n, this, [this, f] {
      desktop::Theme t = ctx_.themes().theme();
      t.wallpaper = "image:" + f.toStdString();
      ctx_.themes().setTheme(t);
    });
  }
  wall->addSeparator();
  struct Swatch { const char* name; const char* color; };
  for (const Swatch& s : {Swatch{"Classic blue", "#3A6EA5"}, Swatch{"Teal", "#008080"}, Swatch{"Grey", "#808080"}, Swatch{"Dark blue", "#1E2A38"}, Swatch{"Black", "#000000"}}) {
    wall->addAction(s.name, this, [this, s] {
      desktop::Theme t = ctx_.themes().theme();
      t.wallpaper = std::string("solid:") + s.color;
      ctx_.themes().setTheme(t);
    });
  }
  wall->addSeparator();
  wall->addAction("Other colour…", this, [this] {
    const QColor c = QColorDialog::getColor(Qt::white, this, "Desktop colour");
    if (!c.isValid()) return;
    desktop::Theme t = ctx_.themes().theme();
    t.wallpaper = "solid:" + c.name(QColor::HexRgb).toUpper().toStdString();
    ctx_.themes().setTheme(t);
  });
  wall->addAction("Picture…", this, [this] {
    const QString f = QFileDialog::getOpenFileName(this, "Choose a wallpaper", QDir::homePath(), "Images (*.png *.jpg *.jpeg *.bmp)");
    if (f.isEmpty()) return;
    desktop::Theme t = ctx_.themes().theme();
    t.wallpaper = "image:" + f.toStdString();
    ctx_.themes().setTheme(t);
  });
  auto* desks = menu.addMenu("Virtual desktops");
  for (int i = 0; i < wm.workspaceCount(); ++i) {
    QAction* a = desks->addAction(QString("Desktop %1").arg(i + 1), this, [&wm, i] { wm.switchWorkspace(i); });
    a->setCheckable(true);
    a->setChecked(i == wm.currentWorkspace());
  }
  desks->addSeparator();
  desks->addAction("New desktop", this, [&wm] { wm.addWorkspace(); })->setEnabled(wm.workspaceCount() < desktop::WindowManager::kMaxWorkspaces);
  menu.addSeparator();
  menu.addAction("Properties", this, [this] { emit ctx_.openRequested("org.screwos.appearance", {}); });
  menu.exec(e->globalPos());
}

}  // namespace screw::shell
