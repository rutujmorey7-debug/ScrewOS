#include "now_playing.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QTimer>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QResizeEvent>
#include <QVBoxLayout>

namespace screw::media_ui {

VideoView::VideoView(Env& e, QWidget* parent) : QWidget(parent), env_(e) {
  setStyleSheet("background: black;");
  setAutoFillBackground(true);
  video_ = new QVideoWidget(this);
  video_->setAspectRatioMode(Qt::KeepAspectRatio);
  video_->setMouseTracking(true);
  video_->installEventFilter(this);
  setMouseTracking(true);
  sub_ = new QLabel(this);
  sub_->setObjectName("subtitle");
  sub_->setAlignment(Qt::AlignCenter);
  sub_->setWordWrap(true);
  sub_->setAttribute(Qt::WA_TransparentForMouseEvents);
  sub_->hide();
  e.player->media()->setVideoOutput(video_);
  e.player->attachSink(video_->videoSink());
  connect(e.player, &Player::subtitleTextChanged, this, [this](const QString& t) {
    sub_->setText(t);
    sub_->setVisible(!t.isEmpty());
    placeSubtitle();
    sub_->raise();
  });
}

void VideoView::rebindOutput() {
  env_.player->media()->setVideoOutput(nullptr);
  video_->hide();
  video_->setGeometry(rect());
  video_->show();
  env_.player->media()->setVideoOutput(video_);
  // A paused video does not repaint by itself: re-seek to the same spot so the current frame is delivered again.
  if (env_.player->media()->playbackState() != QMediaPlayer::PlayingState) env_.player->media()->setPosition(env_.player->media()->position());
  video_->update();
  update();
}

void VideoView::setAspect(int mode) {
  aspect_ = mode;
  video_->setAspectRatioMode(mode == 1 ? Qt::KeepAspectRatioByExpanding : mode == 2 ? Qt::IgnoreAspectRatio : Qt::KeepAspectRatio);
}

void VideoView::setSubtitleFontScale(double s) {
  scale_ = s;
  placeSubtitle();
}

bool VideoView::eventFilter(QObject* o, QEvent* ev) {
  if (o == video_) {
    switch (ev->type()) {
      case QEvent::MouseButtonRelease:
        if (static_cast<QMouseEvent*>(ev)->button() == Qt::LeftButton) emit clicked();
        return false;
      case QEvent::MouseButtonDblClick:
        emit doubleClicked();
        return true;
      case QEvent::MouseMove:
        emit mouseMoved();
        return false;
      default:
        break;
    }
  }
  return QWidget::eventFilter(o, ev);
}

void VideoView::resizeEvent(QResizeEvent* e) {
  QWidget::resizeEvent(e);
  video_->setGeometry(rect());
  placeSubtitle();
}

void VideoView::placeSubtitle() {
  QFont f = sub_->font();
  f.setPixelSize(std::clamp(static_cast<int>(height() * 0.045 * scale_), 14, 44));
  sub_->setFont(f);
  sub_->setStyleSheet(QString("QLabel#subtitle { font-size: %1px; }").arg(f.pixelSize()));
  const int w = std::max(100, static_cast<int>(width() * 0.8));
  sub_->setFixedWidth(w);
  sub_->adjustSize();
  sub_->move((width() - sub_->width()) / 2, height() - sub_->height() - std::max(24, height() / 14));
}

// ---------------------------------------------------------------- now playing page

NowPlayingPage::NowPlayingPage(Env& e, QWidget* parent) : Page(e, parent) {
  auto* root = new QHBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  stack_ = new QStackedWidget;
  // 0: audio / nothing, 1: video
  auto* audio = new QWidget;
  audio->setObjectName("page");
  auto* al = new QVBoxLayout(audio);
  al->setAlignment(Qt::AlignCenter);
  cover_ = new QLabel;
  cover_->setAlignment(Qt::AlignCenter);
  title_ = heading("", 24);
  title_->setAlignment(Qt::AlignCenter);
  title_->setWordWrap(true);
  sub_ = muted("");
  sub_->setAlignment(Qt::AlignCenter);
  emptyHint_ = muted("");
  emptyHint_->setAlignment(Qt::AlignCenter);
  al->addStretch(1);
  al->addWidget(cover_, 0, Qt::AlignHCenter);
  al->addSpacing(14);
  al->addWidget(title_);
  al->addWidget(sub_);
  al->addWidget(emptyHint_);
  al->addStretch(1);
  stack_->addWidget(audio);

  videoSlot_ = new QWidget;
  auto* vl = new QVBoxLayout(videoSlot_);
  vl->setContentsMargins(0, 0, 0, 0);
  video_ = new VideoView(e);
  vl->addWidget(video_);
  stack_->addWidget(videoSlot_);
  root->addWidget(stack_, 1);

  queuePanel_ = new QWidget;
  queuePanel_->setObjectName("page");
  queuePanel_->setFixedWidth(340);
  auto* ql = new QVBoxLayout(queuePanel_);
  ql->setContentsMargins(12, 12, 12, 12);
  auto* hr = new QHBoxLayout;
  hr->addWidget(heading("Queue", 16));
  hr->addStretch(1);
  auto* clear = new QPushButton("Clear");
  hr->addWidget(clear);
  ql->addLayout(hr);
  list_ = new QListWidget;
  list_->setObjectName("plain");
  list_->setDragDropMode(QAbstractItemView::InternalMove);
  list_->setDefaultDropAction(Qt::MoveAction);
  list_->setContextMenuPolicy(Qt::CustomContextMenu);
  list_->setSelectionMode(QAbstractItemView::SingleSelection);
  ql->addWidget(list_, 1);
  ql->addWidget(muted("Drag to reorder. Right-click for more."));
  root->addWidget(queuePanel_);

  connect(clear, &QPushButton::clicked, this, [this] {
    env.player->clearQueue();
    env.toast("Queue cleared. The current track keeps playing.", false);
  });
  connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) { env.player->playIndex(list_->row(it)); });
  connect(list_->model(), &QAbstractItemModel::rowsMoved, this, [this](const QModelIndex&, int start, int, const QModelIndex&, int row) {
    if (rebuilding_) return;
    const int to = row > start ? row - 1 : row;
    QTimer::singleShot(0, this, [this, start, to] { env.player->moveInQueue(start, to); });
  });
  connect(list_, &QWidget::customContextMenuRequested, this, [this](const QPoint& pt) {
    QListWidgetItem* it = list_->itemAt(pt);
    if (!it) return;
    const int row = list_->row(it);
    QMenu m(this);
    m.addAction("Play", [this, row] { env.player->playIndex(row); });
    m.addAction("Move up", [this, row] { env.player->moveInQueue(row, row - 1); })->setEnabled(row > 0);
    m.addAction("Move down", [this, row] { env.player->moveInQueue(row, row + 1); })->setEnabled(row + 1 < list_->count());
    m.addAction("Remove from queue", [this, row] { env.player->removeFromQueue(row); });
    m.exec(list_->viewport()->mapToGlobal(pt));
  });
  connect(e.player, &Player::queueChanged, this, [this] { rebuildQueue(); });
  connect(e.player, &Player::itemChanged, this, [this] {
    updateArt();
    rebuildQueue();
  });
  queuePanel_->hide();
  updateArt();
}

void NowPlayingPage::showQueue(bool on) {
  queuePanel_->setVisible(on);
  if (on) rebuildQueue();
}

void NowPlayingPage::refresh() {
  updateArt();
  rebuildQueue();
}

void NowPlayingPage::resizeEvent(QResizeEvent* e) {
  Page::resizeEvent(e);
  updateArt();
}

void NowPlayingPage::updateArt() {
  Player* pl = env.player;
  const bool has = pl->hasMedia();
  const media::MediaItem it = pl->currentItem();
  stack_->setCurrentIndex(has && it.kind == media::Kind::Video ? 1 : 0);
  const int side = std::clamp(std::min(width() - (queuePanel_->isVisible() ? 340 : 0), height()) * 55 / 100, 160, 420);
  const qreal dpr = devicePixelRatioF();
  if (has && it.kind == media::Kind::Audio) cover_->setPixmap(CoverCache::instance().cover(it.album.isEmpty() ? it.path : it.artist + "|" + it.album, it.path, it.title, side, dpr));
  else cover_->setPixmap(CoverCache::placeholder("none", {}, side, dpr, false));
  title_->setText(has ? it.title : "Nothing playing");
  QStringList s;
  if (!it.artist.isEmpty()) s << it.artist;
  if (!it.album.isEmpty()) s << it.album;
  sub_->setText(has ? s.join("  -  ") : QString());
  emptyHint_->setText(has ? QString() : "Choose something from Music or Videos, or open a file (Ctrl+O).");
}

void NowPlayingPage::rebuildQueue() {
  if (!queuePanel_->isVisible()) return;
  rebuilding_ = true;
  list_->clear();
  const auto& q = env.player->queue();
  for (int i = 0; i < q.size(); ++i) {
    media::MediaItem m;
    const QString p = q.items()[i];
    const bool ok = env.lib->lookup(p, &m);
    auto* it = new QListWidgetItem(QString("%1%2%3").arg(ok ? m.title : QFileInfo(p).fileName(), ok && !m.artist.isEmpty() ? "  -  " + m.artist : QString(), ok && m.durationMs > 0 ? "   " + media::formatTime(m.durationMs) : QString()));
    it->setToolTip(p);
    if (i == q.current()) {
      QFont f = it->font();
      f.setBold(true);
      it->setFont(f);
      it->setForeground(accent());
    }
    list_->addItem(it);
  }
  if (q.current() >= 0) list_->scrollToItem(list_->item(q.current()));
  rebuilding_ = false;
}

}  // namespace screw::media_ui
