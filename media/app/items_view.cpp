#include "items_view.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QUrl>

namespace screw::media_ui {

using media::Kind;
using media::MediaItem;

// ---------------------------------------------------------------- shared context menu

void showItemMenu(Env& env, QWidget* parent, const QPoint& pos, const QStringList& paths, const QList<QAction*>& extra) {
  if (paths.isEmpty()) return;
  QMenu menu(parent);
  const QColor ic = env.icon();
  for (QAction* a : extra) menu.addAction(a);
  if (!extra.isEmpty()) menu.addSeparator();
  menu.addAction(glyphIcon(Glyph::Play, ic, 16), "Play", [&env, paths] { env.player->playPaths(paths, 0); });
  menu.addAction("Play next", [&env, paths] { env.player->playNextAfterCurrent(paths); });
  menu.addAction(glyphIcon(Glyph::Queue, ic, 16), "Add to queue", [&env, paths] {
    env.player->enqueue(paths);
    env.toast(QString("Added %1 item(s) to the queue.").arg(paths.size()), false);
  });
  QMenu* pl = menu.addMenu(glyphIcon(Glyph::Playlist, ic, 16), "Add to playlist");
  for (const media::Playlist& p : env.lib->playlists()) {
    pl->addAction(p.name, [&env, paths, id = p.id, name = p.name] {
      const int n = env.lib->addToPlaylist(id, paths);
      env.toast(n > 0 ? QString("Added %1 item(s) to \"%2\".").arg(n).arg(name) : QString("Already in \"%1\".").arg(name), false);
    });
  }
  if (!env.lib->playlists().isEmpty()) pl->addSeparator();
  pl->addAction(glyphIcon(Glyph::Add, ic, 16), "New playlist...", [&env, parent, paths] {
    bool ok = false;
    const QString name = QInputDialog::getText(parent, "New playlist", "Name:", QLineEdit::Normal, {}, &ok);
    if (!ok) return;
    QString err;
    const QString id = env.lib->createPlaylist(name, &err);
    if (id.isEmpty()) {
      env.toast(err, true);
      return;
    }
    env.lib->addToPlaylist(id, paths);
    env.toast(QString("Created \"%1\".").arg(name.trimmed()), false);
  });
  if (paths.size() == 1) {
    const bool fav = env.lib->isFavourite(paths.first());
    menu.addAction(glyphIcon(fav ? Glyph::HeartFilled : Glyph::Heart, ic, 16), fav ? "Remove from favourites" : "Add to favourites", [&env, p = paths.first(), fav] {
      MediaItem m;
      env.lib->lookup(p, &m);
      env.lib->setFavourite(p, !fav);
    });
  }
  menu.addSeparator();
  menu.addAction("Show in file manager", [paths] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(paths.first()).absolutePath())); });
  bool anyLib = false;
  for (const QString& p : paths) anyLib = anyLib || env.lib->contains(p);
  if (anyLib) {
    menu.addAction(glyphIcon(Glyph::Trash, ic, 16), "Remove from library (keeps the file)", [&env, paths] {
      for (const QString& p : paths) env.lib->removeEntry(p);
      env.toast("Removed from the library. The files were not deleted.", false);
    });
  }
  menu.exec(pos);
}

// ---------------------------------------------------------------- cards

void CardModel::setCards(const QList<Card>& c) {
  beginResetModel();
  cards_ = c;
  endResetModel();
}

QVariant CardModel::data(const QModelIndex& idx, int role) const {
  if (!idx.isValid() || idx.row() >= cards_.size()) return {};
  const Card& c = cards_[idx.row()];
  if (role == Qt::DisplayRole) return c.title;
  if (role == Qt::ToolTipRole) return c.title + (c.subtitle.isEmpty() ? QString() : "\n" + c.subtitle);
  if (role == Qt::UserRole) return QVariant::fromValue(c);
  return {};
}

QPixmap CardModel::art(int row, int width, qreal dpr) const {
  const Card& c = cards_[row];
  if (c.video) {
    QPixmap pm = env_.thumbs->get(c.filePath, width, dpr);
    return pm.isNull() ? CoverCache::placeholder(c.key, c.title, width, dpr, true) : pm;
  }
  return CoverCache::instance().cover(c.key, c.filePath, c.title, width, dpr);
}

namespace {
class CardDelegate : public QStyledItemDelegate {
 public:
  CardDelegate(CardModel* m, Env& e, int w, QObject* parent) : QStyledItemDelegate(parent), model_(m), env_(e), w_(w) {}
  QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& idx) const override {
    const bool video = model_->card(idx.row()).video;
    return QSize(w_ + 16, (video ? w_ * 9 / 16 : w_) + 62);
  }
  void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
    const Card& c = model_->card(idx.row());
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    const QRect r = opt.rect.adjusted(4, 4, -4, -4);
    const bool hov = opt.state & QStyle::State_MouseOver, sel = opt.state & QStyle::State_Selected;
    const QColor hoverBg = env_.dark ? QColor("#2f3137") : QColor("#e9ecf2");
    if (hov || sel) {
      p->setPen(Qt::NoPen);
      p->setBrush(hoverBg);
      p->drawRoundedRect(r, 12, 12);
    }
    const qreal dpr = p->device()->devicePixelRatioF();
    const int artH = c.video ? w_ * 9 / 16 : w_;
    const QRect art(r.left() + 6, r.top() + 6, w_, artH);
    p->drawPixmap(art.topLeft(), model_->art(idx.row(), w_, dpr));
    if (c.video && c.progress > 0) {
      const QRect bar(art.left() + 8, art.bottom() - 10, art.width() - 16, 4);
      p->setPen(Qt::NoPen);
      p->setBrush(QColor(255, 255, 255, 90));
      p->drawRoundedRect(bar, 2, 2);
      p->setBrush(accent());
      p->drawRoundedRect(QRect(bar.left(), bar.top(), static_cast<int>(bar.width() * std::min(1.0, c.progress)), bar.height()), 2, 2);
    }
    if (hov) {  // play affordance
      p->setBrush(QColor(0, 0, 0, 120));
      p->setPen(Qt::NoPen);
      p->drawEllipse(art.center(), 22, 22);
      const QPixmap pl = glyphIcon(Glyph::Play, Qt::white, 24).pixmap(QSize(24, 24));
      p->drawPixmap(art.center().x() - 12, art.center().y() - 12, pl);
    }
    QFont f = opt.font;
    f.setBold(true);
    p->setFont(f);
    p->setPen(env_.dark ? QColor("#f2f3f5") : QColor("#1c1e22"));
    const QRect tr(art.left(), art.bottom() + 8, w_, 18);
    p->drawText(tr, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f).elidedText(c.title, Qt::ElideRight, w_));
    f.setBold(false);
    f.setPixelSize(12);
    p->setFont(f);
    p->setPen(env_.dark ? QColor("#a4a8b0") : QColor("#5d636d"));
    p->drawText(QRect(art.left(), tr.bottom() + 1, w_, 16), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f).elidedText(c.subtitle, Qt::ElideRight, w_));
    p->restore();
  }

 private:
  CardModel* model_;
  Env& env_;
  int w_;
};
}  // namespace

CardGrid::CardGrid(Env& e, int cardWidth, QWidget* parent) : QListView(parent), env_(e), model_(new CardModel(e, this)), cardW_(cardWidth) {
  setObjectName("grid");
  setModel(model_);
  setItemDelegate(new CardDelegate(model_, e, cardWidth, this));
  setViewMode(QListView::IconMode);
  setResizeMode(QListView::Adjust);
  setMovement(QListView::Static);
  setUniformItemSizes(false);
  setSpacing(4);
  setMouseTracking(true);
  setEditTriggers(NoEditTriggers);
  setSelectionMode(SingleSelection);
  setVerticalScrollMode(ScrollPerPixel);
  setFrameShape(QFrame::NoFrame);
  setContextMenuPolicy(Qt::CustomContextMenu);
  connect(this, &QListView::activated, this, [this](const QModelIndex& i) { emit activated(model_->card(i.row())); });
  connect(this, &QListView::clicked, this, [this](const QModelIndex& i) { emit activated(model_->card(i.row())); });
  connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint& pt) {
    const QModelIndex i = indexAt(pt);
    if (i.isValid()) emit contextRequested(model_->card(i.row()), viewport()->mapToGlobal(pt));
  });
  connect(e.thumbs, &Thumbnailer::ready, this, [this] { viewport()->update(); });
}

void CardGrid::setCards(const QList<Card>& c) {
  model_->setCards(c);
  if (rows_ > 0) fitRows(rows_);
}

void CardGrid::fitRows(int rows) {
  rows_ = rows;
  if (model_->rowCount() == 0) {
    setFixedHeight(0);
    return;
  }
  const bool video = model_->card(0).video;
  const int itemH = (video ? cardW_ * 9 / 16 : cardW_) + 62 + 4;
  setFixedHeight(itemH * rows + 8);
  setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

void CardGrid::resizeEvent(QResizeEvent* e) {
  QListView::resizeEvent(e);
  if (rows_ > 0) {  // single-row sections: show only what fits
    const int perRow = std::max(1, (viewport()->width()) / (cardW_ + 16 + 8));
    const int hide = std::max(0, model_->rowCount() - perRow * rows_);
    for (int i = 0; i < model_->rowCount(); ++i) setRowHidden(i, i >= model_->rowCount() - hide);
  }
}

// ---------------------------------------------------------------- songs table

SongTable::SongTable(Env& e, QWidget* parent) : QTableWidget(0, 5, parent), env_(e) {
  setHorizontalHeaderLabels({"", "Title", "Artist", "Album", "Time"});
  setSelectionBehavior(SelectRows);
  setSelectionMode(ExtendedSelection);
  setEditTriggers(NoEditTriggers);
  setShowGrid(false);
  verticalHeader()->setVisible(false);
  verticalHeader()->setDefaultSectionSize(36);
  horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
  horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
  horizontalHeader()->setSectionResizeMode(3, QHeaderView::Interactive);
  horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
  horizontalHeader()->setHighlightSections(false);
  setColumnWidth(0, 40);
  setColumnWidth(2, 200);
  setColumnWidth(3, 200);
  setColumnWidth(4, 70);
  setContextMenuPolicy(Qt::CustomContextMenu);
  connect(this, &QTableWidget::cellDoubleClicked, this, [this](int row, int) { emit playRequested(row); });
  connect(this, &QTableWidget::cellClicked, this, [this](int row, int col) {
    if (col != 0) return;
    const QString p = pathAt(row);
    env_.lib->setFavourite(p, !env_.lib->isFavourite(p));
  });
  connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint& pt) {
    const QModelIndex i = indexAt(pt);
    if (i.isValid() && !selectionModel()->isRowSelected(i.row(), {})) selectRow(i.row());
    emit contextRequested(viewport()->mapToGlobal(pt));
  });
}

QString SongTable::pathAt(int row) const { return item(row, 1) ? item(row, 1)->data(Qt::UserRole).toString() : QString(); }

QStringList SongTable::paths() const {
  QStringList out;
  for (int r = 0; r < rowCount(); ++r) out << pathAt(r);
  return out;
}

QStringList SongTable::selectedPaths() const {
  QStringList out;
  QSet<int> rows;
  for (const QModelIndex& i : selectionModel()->selectedRows()) rows.insert(i.row());
  QList<int> sorted(rows.begin(), rows.end());
  std::sort(sorted.begin(), sorted.end());
  for (int r : sorted) out << pathAt(r);
  return out;
}

void SongTable::setItems(const QList<MediaItem>& items, bool showHeart) {
  setUpdatesEnabled(false);
  clearContents();
  setRowCount(static_cast<int>(items.size()));
  setColumnHidden(0, !showHeart);
  const QColor ic = env_.icon();
  for (int r = 0; r < items.size(); ++r) {
    const MediaItem& m = items[r];
    auto* heart = new QTableWidgetItem;
    heart->setIcon(glyphIcon(env_.lib->isFavourite(m.path) ? Glyph::HeartFilled : Glyph::Heart, env_.lib->isFavourite(m.path) ? accent() : ic, 16));
    setItem(r, 0, heart);
    auto* t = new QTableWidgetItem(m.title);
    t->setData(Qt::UserRole, m.path);
    t->setToolTip(m.path);
    setItem(r, 1, t);
    setItem(r, 2, new QTableWidgetItem(m.artist));
    setItem(r, 3, new QTableWidgetItem(m.album));
    auto* d = new QTableWidgetItem(m.durationMs > 0 ? media::formatTime(m.durationMs) : QString("-"));
    d->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    setItem(r, 4, d);
  }
  setUpdatesEnabled(true);
  markPlaying(playing_);
}

void SongTable::markPlaying(const QString& path) {
  playing_ = path;
  for (int r = 0; r < rowCount(); ++r) {
    QTableWidgetItem* t = item(r, 1);
    if (!t) continue;
    QFont f = t->font();
    f.setBold(!path.isEmpty() && pathAt(r) == path);
    t->setFont(f);
    t->setForeground(f.bold() ? QBrush(accent()) : QBrush());
  }
}

}  // namespace screw::media_ui
