#include "file_views.h"

#include <QContextMenuEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <QWheelEvent>

#include "item_model.h"
#include "screw/explorer/directory_listing.h"
#include "view_helpers.h"

namespace screw::explorer_app {

namespace {
QString sizeText(qint64 n) { return QString::fromStdString(screw::explorer::formatSize(static_cast<std::uint64_t>(n))); }

// Up to `maxLines` wrapped lines, the last one elided.
QStringList wrapLines(const QString& text, const QFont& f, int width, int maxLines) {
  QTextLayout lay(text, f);
  QTextOption o;
  o.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
  lay.setTextOption(o);
  lay.beginLayout();
  QStringList lines;
  while (true) {
    QTextLine l = lay.createLine();
    if (!l.isValid()) break;
    l.setLineWidth(width);
    lines << text.mid(l.textStart(), l.textLength());
    if (lines.size() == maxLines) {
      const int consumed = l.textStart() + l.textLength();
      if (consumed < text.size()) lines.last() = QFontMetrics(f).elidedText(text.mid(l.textStart()), Qt::ElideRight, width);
      break;
    }
  }
  lay.endLayout();
  for (QString& s : lines) s = s.trimmed();
  return lines;
}
}  // namespace

FileDelegate::FileDelegate(QAbstractItemView* view, HoverFader* fader) : QStyledItemDelegate(view), view_(view), fader_(fader) {
  selAnim_.setStartValue(0.0);
  selAnim_.setEndValue(1.0);
  connect(&selAnim_, &QVariantAnimation::valueChanged, view_->viewport(), qOverload<>(&QWidget::update));
  connect(&selAnim_, &QVariantAnimation::finished, this, [this] { fresh_.clear(); view_->viewport()->update(); });
}

void FileDelegate::setMode(ViewMode m, int px) {
  mode_ = m;
  iconPx_ = px;
}

QSize FileDelegate::cellSize() const {
  switch (mode_) {
    case ViewMode::Details: return {10, 32};
    case ViewMode::List: return {260, 30};
    case ViewMode::Tiles: return {270, 66};
    case ViewMode::Icons: return {std::max(88, iconPx_ + 36), iconPx_ + 58};
  }
  return {10, 32};
}

QSize FileDelegate::sizeHint(const QStyleOptionViewItem&, const QModelIndex& idx) const {
  if (const auto* m = qobject_cast<const ItemModel*>(idx.model()))
    if (m->isHeader(idx.row())) return {10, 38};
  return cellSize();
}

void FileDelegate::noteSelection(const QModelIndexList& n) {
  fresh_.clear();
  for (const QModelIndex& i : n) fresh_.insert(i.row());
  selAnim_.stop();
  selAnim_.setDuration(animMs(140));
  if (selAnim_.duration() > 0 && !fresh_.isEmpty()) selAnim_.start();
  else fresh_.clear();
}

qreal FileDelegate::selAlpha(const QModelIndex& idx) const {
  if (selAnim_.state() == QAbstractAnimation::Running && fresh_.contains(idx.row())) return selAnim_.currentValue().toReal();
  return 1.0;
}

void FileDelegate::setEditorData(QWidget* editor, const QModelIndex& idx) const {
  QStyledItemDelegate::setEditorData(editor, idx);
  if (auto* le = qobject_cast<QLineEdit*>(editor)) {
    const QString t = le->text();
    const int dot = t.lastIndexOf('.');
    le->setSelection(0, dot > 0 ? dot : static_cast<int>(t.size()));  // everything but the extension
  }
}

void FileDelegate::updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& opt, const QModelIndex&) const {
  QRect r = opt.rect;
  if (mode_ == ViewMode::Icons) r = QRect(r.left() + 2, r.top() + iconPx_ + 12, r.width() - 4, 26);
  else if (mode_ == ViewMode::Tiles) r = QRect(r.left() + 62, r.top() + 8, r.width() - 66, 26);
  else r = QRect(r.left() + 32, r.top() + 2, std::max(160, r.width() - 36), r.height() - 4);
  editor->setGeometry(r);
}

void FileDelegate::paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const {
  const auto* m = qobject_cast<const ItemModel*>(idx.model());
  if (!m) return;
  const ExplorerTheme& t = theme_;
  const Item& it = m->item(idx.row());
  p->save();
  p->setRenderHint(QPainter::Antialiasing);
  p->setRenderHint(QPainter::SmoothPixmapTransform);
  const qreal dpr = p->device()->devicePixelRatio();
  QFont font = opt.font;

  if (it.kind == ItemKind::Header) {
    if (idx.column() == 0) {
      QFont hf = font;
      hf.setBold(true);
      hf.setPointSizeF(hf.pointSizeF() * 1.08);
      p->setFont(hf);
      p->setPen(t.text);
      const QRect r = opt.rect.adjusted(10, 8, -10, -2);
      const QString title = it.name;
      p->drawText(r, Qt::AlignLeft | Qt::AlignVCenter, title);
      const int tw = QFontMetrics(hf).horizontalAdvance(title) + 14;
      p->setPen(t.border);
      p->drawLine(r.left() + tw, r.center().y(), view_->viewport()->width() - 12, r.center().y());
    }
    p->restore();
    return;
  }

  const bool selected = opt.state & QStyle::State_Selected;
  const qreal hov = fader_ ? fader_->alpha(idx) : 0.0;
  const bool cut = idx.data(Qt::UserRole + 2).toBool();
  const bool details = mode_ == ViewMode::Details;
  QRectF row = QRectF(opt.rect);
  if (details) {
    // The fill spans the whole row: first column draws the left cap, last the right, all draw the middle.
    const auto* tv = qobject_cast<const QTreeView*>(view_);
    const int lastCol = m->columnCount() - 1;
    const QRectF full(0, row.top() + 1, view_->viewport()->width(), row.height() - 2);
    QRectF fill = row.adjusted(0, 1, 0, -1);
    if (idx.column() == 0) fill.setLeft(6);
    if (idx.column() == lastCol) fill.setRight(full.right() - 6);
    const bool leftCap = idx.column() == 0, rightCap = idx.column() == lastCol;
    auto drawFill = [&](const QColor& c) {
      p->setPen(Qt::NoPen);
      p->setBrush(c);
      QPainterPath path;
      const QRectF big = fill.adjusted(leftCap ? 0 : -8, 0, rightCap ? 0 : 8, 0);
      path.addRoundedRect(big, 6, 6);
      p->save();
      p->setClipRect(fill);
      p->drawPath(path);
      p->restore();
    };
    (void)tv;
    if (selected) {
      QColor c = t.selection;
      c.setAlphaF(selAlpha(idx));
      drawFill(c);
    } else if (hov > 0.01) {
      QColor h = t.hover;
      h.setAlphaF(h.alphaF() * hov);
      drawFill(h);
    }
  } else {
    const QRectF cell = row.adjusted(2, 2, -2, -2);
    p->setPen(Qt::NoPen);
    if (selected) {
      QColor c = t.selection;
      c.setAlphaF(selAlpha(idx));
      p->setBrush(c);
      p->drawRoundedRect(cell, 7, 7);
    } else if (hov > 0.01) {
      QColor h = t.hover;
      h.setAlphaF(h.alphaF() * hov);
      p->setBrush(h);
      p->drawRoundedRect(cell, 7, 7);
    }
  }
  if (selected && view_->hasFocus() && !details) {
    p->setPen(QPen(t.accent, 1.2));
    p->setBrush(Qt::NoBrush);
    p->drawRoundedRect(row.adjusted(2.5, 2.5, -2.5, -2.5), 7, 7);
  }
  p->setOpacity(cut ? 0.45 : 1.0);

  const QString text = idx.data(Qt::DisplayRole).toString();
  const bool nameCol = idx.column() == 0;
  if (details || mode_ == ViewMode::List) {
    QRectF tr = row.adjusted(8, 0, -8, 0);
    if (nameCol) {
      const int px = 20;
      const QPixmap pm = m->iconFor(it, px, dpr);
      p->drawPixmap(QPointF(row.left() + 10, row.center().y() - px / 2.0), pm);
      tr.setLeft(row.left() + 38);
    }
    const bool numeric = idx.data(Qt::TextAlignmentRole).toInt() & Qt::AlignRight;
    p->setPen(nameCol ? t.text : t.muted);
    p->setFont(font);
    const QString el = QFontMetrics(font).elidedText(text, Qt::ElideRight, static_cast<int>(tr.width()));
    p->drawText(tr, (numeric ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter, el);
  } else if (mode_ == ViewMode::Tiles) {
    const int px = 48;
    p->drawPixmap(QPointF(row.left() + 10, row.center().y() - px / 2.0), m->iconFor(it, px, dpr));
    const qreal x = row.left() + 66, w = row.width() - 74;
    p->setFont(font);
    p->setPen(t.text);
    QRectF l1(x, row.top() + 9, w, 20);
    p->drawText(l1, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(font).elidedText(text, Qt::ElideRight, static_cast<int>(w)));
    QFont sf = font;
    sf.setPointSizeF(sf.pointSizeF() * 0.88);
    p->setFont(sf);
    p->setPen(t.muted);
    QString l2 = it.type;
    if (it.kind == ItemKind::Drive && it.total > 0) {
      l2 = sizeText(it.free) + " free of " + sizeText(it.total);
      const QRectF bar(x, row.top() + 33, w - 6, 5);
      p->setPen(Qt::NoPen);
      p->setBrush(t.border);
      p->drawRoundedRect(bar, 2.5, 2.5);
      const double u = static_cast<double>(it.total - it.free) / static_cast<double>(it.total);
      p->setBrush(u > 0.9 ? t.danger : t.accent);
      p->drawRoundedRect(QRectF(bar.left(), bar.top(), std::max(5.0, bar.width() * u), 5), 2.5, 2.5);
      p->setPen(t.muted);
      p->drawText(QRectF(x, row.top() + 40, w, 16), Qt::AlignLeft | Qt::AlignVCenter, l2);
    } else {
      if (it.size >= 0 && !it.isDir()) l2 += "  ·  " + sizeText(it.size);
      p->drawText(QRectF(x, row.top() + 30, w, 18), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(sf).elidedText(l2, Qt::ElideRight, static_cast<int>(w)));
    }
  } else {  // Icons
    const int px = iconPx_;
    const QPixmap pm = m->iconFor(it, px, dpr);
    p->drawPixmap(QPointF(row.center().x() - px / 2.0, row.top() + 8), pm);
    p->setFont(font);
    p->setPen(t.text);
    const int w = static_cast<int>(row.width()) - 14;
    const QStringList lines = wrapLines(text, font, w, it.kind == ItemKind::Drive ? 1 : 2);
    qreal y = row.top() + px + 14;
    const int lh = QFontMetrics(font).height();
    for (const QString& s : lines) {
      p->drawText(QRectF(row.left() + 7, y, w, lh), Qt::AlignHCenter | Qt::AlignVCenter, s);
      y += lh;
    }
    if (it.kind == ItemKind::Drive && it.total > 0) {
      const QRectF bar(row.left() + 14, y + 4, row.width() - 28, 5);
      p->setPen(Qt::NoPen);
      p->setBrush(t.border);
      p->drawRoundedRect(bar, 2.5, 2.5);
      const double u = static_cast<double>(it.total - it.free) / static_cast<double>(it.total);
      p->setBrush(u > 0.9 ? t.danger : t.accent);
      p->drawRoundedRect(QRectF(bar.left(), bar.top(), std::max(5.0, bar.width() * u), 5), 2.5, 2.5);
    }
  }
  p->restore();
}

// ---------------------------------------------------------------- views
static bool wheelZoom(QWheelEvent* e, int& steps) {
  if (!(e->modifiers() & Qt::ControlModifier)) return false;
  const int d = e->angleDelta().y();
  if (d == 0) return true;
  steps = d > 0 ? 1 : -1;
  return true;
}

void FileTree::wheelEvent(QWheelEvent* e) {
  int s = 0;
  if (wheelZoom(e, s)) {
    if (s) emit zoomRequested(s);
    e->accept();
    return;
  }
  QTreeView::wheelEvent(e);
}
void FileTree::contextMenuEvent(QContextMenuEvent* e) {
  if (!indexAt(e->pos()).isValid()) emit backgroundContext(e->globalPos());
  else QTreeView::contextMenuEvent(e);
}
void FileTree::mousePressEvent(QMouseEvent* e) {
  if (!indexAt(e->pos()).isValid()) {
    clearSelection();
    setCurrentIndex({});
    emit emptyClicked();
    if (e->button() != Qt::LeftButton) return;
  }
  QTreeView::mousePressEvent(e);
}
void FileList::wheelEvent(QWheelEvent* e) {
  int s = 0;
  if (wheelZoom(e, s)) {
    if (s) emit zoomRequested(s);
    e->accept();
    return;
  }
  QListView::wheelEvent(e);
}
void FileList::contextMenuEvent(QContextMenuEvent* e) {
  if (!indexAt(e->pos()).isValid()) emit backgroundContext(e->globalPos());
  else QListView::contextMenuEvent(e);
}
void FileList::mousePressEvent(QMouseEvent* e) {
  if (!indexAt(e->pos()).isValid()) {
    emit emptyClicked();
    if (e->button() != Qt::LeftButton) {
      clearSelection();
      return;
    }
  }
  QListView::mousePressEvent(e);
}

}  // namespace screw::explorer_app
