#include "sidebar.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QDrag>
#include <QFileInfo>
#include <QHeaderView>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QStyledItemDelegate>
#include <QUrl>

#include "icon_painter.h"
#include "screw/explorer/directory_listing.h"
#include "view_helpers.h"

namespace screw::explorer_app {

namespace {
constexpr int kRoleLoc = Qt::UserRole + 1;
constexpr int kRolePath = Qt::UserRole + 2;
constexpr int kRoleKind = Qt::UserRole + 3;
constexpr int kRoleGlyph = Qt::UserRole + 4;
constexpr int kRoleUsage = Qt::UserRole + 5;
constexpr int kRoleSub = Qt::UserRole + 6;
constexpr const char* kPinnedMime = "application/x-screw-pinned";
constexpr int kRowH = 34, kDriveH = 50, kSepH = 10;

QString kindOf(const QTreeWidgetItem* it) { return it ? it->data(0, kRoleKind).toString() : QString(); }
}  // namespace

class SidebarDelegate : public QStyledItemDelegate {
 public:
  explicit SidebarDelegate(Sidebar* s) : QStyledItemDelegate(s), sb_(s) {}
  QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& idx) const override {
    const QString k = idx.data(kRoleKind).toString();
    if (k == "sep") return {10, kSepH};
    if (k == "drive" && idx.data(kRoleUsage).toDouble() >= 0) return {10, kDriveH};
    return {10, kRowH};
  }
  void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
    const ExplorerTheme& t = sb_->theme_;
    const QString k = idx.data(kRoleKind).toString();
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(opt.rect).adjusted(6, 1, -6, -1);
    if (k == "sep") {
      p->setPen(t.border);
      p->drawLine(QPointF(r.left() + 8, r.center().y()), QPointF(r.right() - 8, r.center().y()));
      p->restore();
      return;
    }
    const bool selected = opt.state & QStyle::State_Selected;
    QTreeWidgetItem* it = sb_->itemFromIndex(idx);
    const bool isDrop = it && it == sb_->dropTarget_;
    if (selected) {
      p->setPen(Qt::NoPen);
      p->setBrush(t.selection);
      p->drawRoundedRect(r, 6, 6);
    } else if (isDrop) {
      p->setPen(QPen(t.accent, 1.5));
      p->setBrush(t.selection);
      p->drawRoundedRect(r.adjusted(1, 1, -1, -1), 6, 6);
    } else if (const qreal a = sb_->fader_->alpha(idx); a > 0.01) {
      QColor h = t.hover;
      h.setAlphaF(h.alphaF() * a);
      p->setPen(Qt::NoPen);
      p->setBrush(h);
      p->drawRoundedRect(r, 6, 6);
    }
    const bool group = k == "group";
    const bool hasChildren = it && it->childCount() > 0 && group;
    qreal x = r.left() + 8;
    const bool isChild = it && it->parent();
    if (isChild) x += 14;
    const double usage = idx.data(kRoleUsage).toDouble();
    const bool withBar = k == "drive" && usage >= 0;
    const qreal cy = withBar ? r.top() + 17 : r.center().y();
    if (hasChildren || (group && it && it->childCount() == 0 && kindOf(it) == "group")) {
      QPixmap chev = icons::glyph(it->isExpanded() ? icons::Glyph::ChevronDown : icons::Glyph::ChevronRight, 12, t.muted, p->device()->devicePixelRatio());
      p->drawPixmap(QPointF(r.left() + 6, cy - 6), chev);
    }
    if (group) x += 14;
    const int gl = idx.data(kRoleGlyph).toInt();
    const auto glyph = static_cast<icons::Glyph>(gl);
    const qreal dpr = p->device()->devicePixelRatio();
    p->drawPixmap(QPointF(x, cy - 9), icons::glyph(glyph, 18, icons::glyphColor(glyph, t.dark), dpr));
    p->setPen(t.text);
    QFont f = opt.font;
    f.setPointSizeF(f.pointSizeF() * 0.97);
    p->setFont(f);
    const QRectF tr(x + 28, cy - 11, r.right() - x - 34, 22);
    p->drawText(tr, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(f).elidedText(idx.data(Qt::DisplayRole).toString(), Qt::ElideRight, static_cast<int>(tr.width())));
    if (withBar) {
      const QRectF bar(x + 28, r.top() + 29, r.right() - x - 38, 5);
      p->setPen(Qt::NoPen);
      p->setBrush(t.border);
      p->drawRoundedRect(bar, 2.5, 2.5);
      p->setBrush(usage > 0.9 ? t.danger : t.accent);
      p->drawRoundedRect(QRectF(bar.left(), bar.top(), std::max(5.0, bar.width() * usage), bar.height()), 2.5, 2.5);
      QFont sf = f;
      sf.setPointSizeF(sf.pointSizeF() * 0.8);
      p->setFont(sf);
      p->setPen(t.muted);
      p->drawText(QRectF(bar.left(), r.top() + 34, bar.width(), 14), Qt::AlignLeft | Qt::AlignTop, idx.data(kRoleSub).toString());
    }
    p->restore();
  }

 private:
  Sidebar* sb_;
};

Sidebar::Sidebar(QWidget* parent) : QTreeWidget(parent) {
  setObjectName("sidebar");
  setHeaderHidden(true);
  setRootIsDecorated(false);
  setIndentation(0);
  setUniformRowHeights(false);
  setFocusPolicy(Qt::StrongFocus);
  setSelectionMode(QAbstractItemView::SingleSelection);
  setEditTriggers(QAbstractItemView::NoEditTriggers);
  setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  setFrameShape(QFrame::NoFrame);
  setAnimated(false);
  setAcceptDrops(true);
  setDragEnabled(true);
  setDragDropMode(QAbstractItemView::DragDrop);
  setDropIndicatorShown(false);
  setItemDelegate(new SidebarDelegate(this));
  fader_ = new HoverFader(this);
  viewport()->setAutoFillBackground(false);
  indicator_.setDuration(180);
  indicator_.setEasingCurve(QEasingCurve::OutCubic);
  connect(&indicator_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
    const QVariantList l = v.toList();
    if (l.size() == 3) {
      indY_ = l[0].toReal();
      indH_ = l[1].toReal();
      indOpacity_ = l[2].toReal();
    }
    viewport()->update();
  });
  connect(this, &QTreeWidget::itemExpanded, this, [this] { moveIndicator(false); });
  connect(this, &QTreeWidget::itemCollapsed, this, [this] { moveIndicator(false); });
  theme_ = ExplorerTheme::make(false, QColor("#0067C0"));
}

void Sidebar::setTheme(const ExplorerTheme& t) {
  theme_ = t;
  viewport()->update();
}

QTreeWidgetItem* Sidebar::add(QTreeWidgetItem* parent, const QString& title, int glyph, const QString& kind, const QString& loc, const QString& path) {
  auto* it = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(this);
  it->setText(0, title);
  it->setData(0, kRoleGlyph, glyph);
  it->setData(0, kRoleKind, kind);
  it->setData(0, kRoleLoc, loc);
  it->setData(0, kRolePath, path);
  it->setData(0, kRoleUsage, -1.0);
  it->setToolTip(0, path.isEmpty() ? title : path);
  return it;
}

static QString sizeText(qint64 n) { return QString::fromStdString(screw::explorer::formatSize(static_cast<std::uint64_t>(n))); }

void Sidebar::reload() {
  const bool quickOpen = !quick_ || quick_->isExpanded();
  const bool pcOpen = !pc_ || pc_->isExpanded();
  const Location keep = current_ ? Location::fromString(current_->data(0, kRoleLoc).toString()) : Location();
  const bool hadCurrent = current_ != nullptr;
  current_ = nullptr;
  clear();
  using G = icons::Glyph;
  add(nullptr, "Home", static_cast<int>(G::Home), "home", "screw:home");
  add(nullptr, "Gallery", static_cast<int>(G::Gallery), "gallery", "screw:gallery");
  add(nullptr, {}, 0, "sep", {})->setFlags(Qt::NoItemFlags);
  quick_ = add(nullptr, "Quick access", static_cast<int>(G::Star), "group", {});
  for (const QString& p : places::pinned()) {
    if (!QFileInfo(p).isDir()) continue;
    add(quick_, places::titleFor(p), static_cast<int>(icons::glyphForKey(places::iconKeyFor(p))), "pinned", p, p);
  }
  add(nullptr, {}, 0, "sep", {})->setFlags(Qt::NoItemFlags);
  pc_ = add(nullptr, "This PC", static_cast<int>(G::Pc), "group", "screw:thispc");
  for (const PlaceEntry& e : places::standardFolders()) add(pc_, e.title, static_cast<int>(icons::glyphForKey(e.iconKey)), "place", e.path, e.path);
  for (const DriveInfo& d : places::drives()) {
    auto* it = add(pc_, d.title(), static_cast<int>(G::Drive), "drive", d.root, d.root);
    if (d.total > 0) {
      it->setData(0, kRoleUsage, static_cast<double>(d.total - d.free) / static_cast<double>(d.total));
      it->setData(0, kRoleSub, sizeText(d.free) + " free of " + sizeText(d.total));
      it->setToolTip(0, d.root + "\n" + sizeText(d.free) + " free of " + sizeText(d.total) + (d.fsType.isEmpty() ? QString() : "  (" + d.fsType + ")"));
    }
  }
  add(nullptr, "Network", static_cast<int>(G::Network), "net", "screw:network");
  add(nullptr, "Linux Files", static_cast<int>(G::Linux), "place", "/", "/");
  add(nullptr, "Recycle Bin", static_cast<int>(G::Trash), "trash", "screw:trash");
  quick_->setExpanded(quickOpen);
  pc_->setExpanded(pcOpen);
  if (hadCurrent) setCurrentLocation(keep);
}

QStringList Sidebar::pinnedPathsShown() const {
  QStringList out;
  if (quick_)
    for (int i = 0; i < quick_->childCount(); ++i) out << quick_->child(i)->data(0, kRolePath).toString();
  return out;
}

QTreeWidgetItem* Sidebar::findRow(const QString& title) const {
  QTreeWidgetItemIterator it(const_cast<Sidebar*>(this));
  while (*it) {
    if ((*it)->text(0) == title) return *it;
    ++it;
  }
  return nullptr;
}

QTreeWidgetItem* Sidebar::itemForLocation(const Location& loc) const {
  const QString want = loc.toString();
  QTreeWidgetItem* quickMatch = nullptr;
  QTreeWidgetItemIterator it(const_cast<Sidebar*>(this));
  while (*it) {
    const QString k = kindOf(*it);
    if (k != "sep" && k != "group" && (*it)->data(0, kRoleLoc).toString() == want) {
      // A folder that is both pinned and a standard folder: prefer the Quick access row only if it was current already.
      if (k == "pinned") quickMatch = quickMatch ? quickMatch : *it;
      else return *it;
    }
    ++it;
  }
  if (quickMatch) return quickMatch;
  if (loc.kind == Location::ThisPC) return pc_;
  return nullptr;
}

void Sidebar::setCurrentLocation(const Location& loc) {
  QTreeWidgetItem* it = itemForLocation(loc);
  if (it && it->parent() && !it->parent()->isExpanded()) {
    // A collapsed group hides the row: show the group row as current instead of expanding behind the user's back.
    it = it->parent();
  }
  const bool animate = current_ != nullptr && it != nullptr;
  current_ = it;
  blockSignals(true);
  clearSelection();
  if (it) it->setSelected(true);
  blockSignals(false);
  moveIndicator(animate);
  viewport()->update();
}

void Sidebar::moveIndicator(bool animate) {
  qreal y = indY_, h = 0, op = 0;
  if (current_) {
    const QRect r = visualItemRect(current_);
    if (r.isValid() && !r.isEmpty()) {
      h = 16;
      y = r.center().y() - h / 2.0;
      op = 1;
    }
  }
  indicator_.stop();
  const int ms = animMs(180);
  if (!animate || ms == 0 || indOpacity_ == 0) {
    indY_ = y;
    indH_ = h;
    indOpacity_ = op;
    viewport()->update();
    return;
  }
  indicator_.setDuration(ms);
  indicator_.setStartValue(QVariantList{indY_, indH_ > 0 ? indH_ : h, indOpacity_});
  indicator_.setEndValue(QVariantList{y, h, op});
  indicator_.start();
}

void Sidebar::paintEvent(QPaintEvent* e) {
  QTreeWidget::paintEvent(e);
  if (indOpacity_ <= 0.01 || indH_ <= 0) return;
  QPainter p(viewport());
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(Qt::NoPen);
  QColor c = theme_.accent;
  c.setAlphaF(indOpacity_);
  p.setBrush(c);
  p.drawRoundedRect(QRectF(3, indY_, 3, indH_), 1.5, 1.5);
}

void Sidebar::onClicked(QTreeWidgetItem* it, bool middle) {
  if (!it) return;
  const QString k = kindOf(it);
  if (k == "sep") return;
  const QString loc = it->data(0, kRoleLoc).toString();
  if (k == "group" && loc.isEmpty()) {
    it->setExpanded(!it->isExpanded());
    viewport()->update();
    return;
  }
  if (loc.isEmpty()) return;
  emit locationRequested(Location::fromString(loc), middle);
}

void Sidebar::mousePressEvent(QMouseEvent* e) {
  pressPos_ = e->pos();
  QTreeWidgetItem* it = itemAt(e->pos());
  dragPath_.clear();
  if (it && e->button() == Qt::LeftButton && (kindOf(it) == "pinned" || kindOf(it) == "place" || kindOf(it) == "drive")) dragPath_ = it->data(0, kRolePath).toString();
  if (e->button() == Qt::LeftButton && it && kindOf(it) != "sep") {
    // Selection is driven by the application (setCurrentLocation), but a press must feel immediate.
    blockSignals(true);
    clearSelection();
    it->setSelected(true);
    blockSignals(false);
    viewport()->update();
  }
  e->accept();
}

void Sidebar::mouseReleaseEvent(QMouseEvent* e) {
  QTreeWidgetItem* it = itemAt(e->pos());
  if (it && (e->pos() - pressPos_).manhattanLength() < QApplication::startDragDistance()) {
    if (e->button() == Qt::LeftButton) {
      const QRect r = visualItemRect(it);
      if (kindOf(it) == "group" && !it->data(0, kRoleLoc).toString().isEmpty() && e->pos().x() < r.left() + 26) {
        it->setExpanded(!it->isExpanded());  // chevron of "This PC" toggles; the label navigates
        viewport()->update();
      } else {
        onClicked(it, false);
      }
    } else if (e->button() == Qt::MiddleButton) {
      onClicked(it, true);
    }
  }
  e->accept();
}

void Sidebar::leaveEvent(QEvent* e) {
  QTreeWidget::leaveEvent(e);
}

QMenu* Sidebar::menuFor(QTreeWidgetItem* it) {
  auto* m = new QMenu(this);
  const QString k = kindOf(it);
  const QString path = it->data(0, kRolePath).toString();
  const QString loc = it->data(0, kRoleLoc).toString();
  if (k == "group" && loc.isEmpty()) {
    m->addAction(it->isExpanded() ? "Collapse" : "Expand", this, [this, it] { onClicked(it, false); });
    return m;
  }
  m->addAction("Open", this, [this, loc] { emit locationRequested(Location::fromString(loc), false); });
  m->addAction("Open in new tab", this, [this, loc] { emit locationRequested(Location::fromString(loc), true); });
  m->addAction("Open in new window", this, [this, loc] { emit newWindowRequested(Location::fromString(loc)); });
  if (!path.isEmpty()) {
    m->addSeparator();
    if (places::isPinned(path)) {
      m->addAction("Unpin from Quick access", this, [this, path] {
        places::unpin(path);
        reload();
        emit pinsChanged();
      });
      if (k == "pinned") {
        const int idx = quick_->indexOfChild(it);
        QAction* up = m->addAction("Move up", this, [this, path, idx] {
          places::movePinned(path, idx - 1);
          reload();
          emit pinsChanged();
        });
        up->setEnabled(idx > 0);
        QAction* down = m->addAction("Move down", this, [this, path, idx] {
          places::movePinned(path, idx + 1);
          reload();
          emit pinsChanged();
        });
        down->setEnabled(idx < quick_->childCount() - 1);
      }
    } else {
      m->addAction("Pin to Quick access", this, [this, path] {
        places::pin(path);
        reload();
        emit pinsChanged();
      });
    }
    m->addSeparator();
    m->addAction("Properties", this, [this, path] { emit propertiesRequested(path); });
  }
  if (k == "trash") {
    m->addSeparator();
    m->addAction("Empty Recycle Bin", this, [this] { emit emptyTrashRequested(); });
  }
  return m;
}

void Sidebar::contextMenuEvent(QContextMenuEvent* e) {
  QTreeWidgetItem* it = itemAt(e->pos());
  if (!it || kindOf(it) == "sep") return;
  QMenu* m = menuFor(it);
  m->setAttribute(Qt::WA_DeleteOnClose);
  m->popup(e->globalPos());
}

// ---------------------------------------------------------------- drag and drop
void Sidebar::startDrag(Qt::DropActions) {
  if (dragPath_.isEmpty()) return;
  auto* d = new QDrag(this);
  auto* m = new QMimeData;
  m->setUrls({QUrl::fromLocalFile(dragPath_)});
  m->setData(kPinnedMime, dragPath_.toUtf8());
  d->setMimeData(m);
  d->exec(Qt::CopyAction | Qt::MoveAction | Qt::LinkAction, Qt::LinkAction);
}

void Sidebar::dragEnterEvent(QDragEnterEvent* e) {
  if (e->mimeData()->hasUrls()) e->acceptProposedAction();
}

void Sidebar::dragMoveEvent(QDragMoveEvent* e) {
  QTreeWidgetItem* it = itemAt(e->position().toPoint());
  QTreeWidgetItem* old = dropTarget_;
  dropTarget_ = nullptr;
  const QString k = kindOf(it);
  const bool internal = e->mimeData()->hasFormat(kPinnedMime);
  if (it && (k == "pinned" || k == "place" || k == "drive" || (k == "group" && it == quick_))) dropTarget_ = it;
  if (dropTarget_ && internal && kindOf(dropTarget_) != "pinned" && dropTarget_ != quick_) dropTarget_ = nullptr;
  if (old != dropTarget_) viewport()->update();
  if (dropTarget_) e->acceptProposedAction();
  else e->ignore();
}

void Sidebar::dropEvent(QDropEvent* e) {
  QTreeWidgetItem* it = dropTarget_;
  dropTarget_ = nullptr;
  viewport()->update();
  if (!it || !e->mimeData()->hasUrls()) {
    e->ignore();
    return;
  }
  QStringList paths;
  for (const QUrl& u : e->mimeData()->urls())
    if (u.isLocalFile()) paths << u.toLocalFile();
  const QString k = kindOf(it);
  const bool internal = e->mimeData()->hasFormat(kPinnedMime);
  if (internal) {
    // Reordering a pinned folder: drop it on another pinned row (takes that row's place) or on the heading (goes first).
    const QString path = QString::fromUtf8(e->mimeData()->data(kPinnedMime));
    int idx = it == quick_ ? 0 : quick_->indexOfChild(it);
    if (places::isPinned(path)) places::movePinned(path, idx);
    else if (places::pin(path)) places::movePinned(path, idx);
    reload();
    emit pinsChanged();
    e->setDropAction(Qt::LinkAction);
    e->accept();
    return;
  }
  if (k == "group" || k == "pinned") {
    if (k == "pinned") {
      emit dropRequested(paths, it->data(0, kRolePath).toString(), e->proposedAction());
      e->accept();
      return;
    }
    bool any = false;
    for (const QString& p : paths)
      if (QFileInfo(p).isDir() && places::pin(p)) any = true;  // dropping folders on "Quick access" pins them
    if (any) {
      reload();
      emit pinsChanged();
    }
    e->setDropAction(Qt::LinkAction);
    e->accept();
    return;
  }
  emit dropRequested(paths, it->data(0, kRolePath).toString(), e->proposedAction());
  e->accept();
}

}  // namespace screw::explorer_app
