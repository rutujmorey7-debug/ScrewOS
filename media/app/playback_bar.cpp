#include "playback_bar.h"

#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QFileInfo>
#include <QStyle>
#include <QVBoxLayout>

namespace screw::media_ui {

using media::Repeat;

int SeekSlider::valueAt(int x) const {
  const int w = std::max(1, width() - 12);
  return QStyle::sliderValueFromPosition(minimum(), maximum(), std::clamp(x - 6, 0, w), w);
}

void SeekSlider::mousePressEvent(QMouseEvent* e) {
  if (e->button() != Qt::LeftButton || maximum() <= 0) return;
  dragging_ = true;
  setValue(valueAt(static_cast<int>(e->position().x())));
  e->accept();
}

void SeekSlider::mouseMoveEvent(QMouseEvent* e) {
  if (!dragging_) return;
  setValue(valueAt(static_cast<int>(e->position().x())));
  e->accept();
}

void SeekSlider::mouseReleaseEvent(QMouseEvent* e) {
  if (!dragging_) return;
  dragging_ = false;
  setValue(valueAt(static_cast<int>(e->position().x())));
  emit seekRequested(value());
  e->accept();
}

static QToolButton* tool(const QString& tip, QWidget* parent) {
  auto* b = new QToolButton(parent);
  b->setToolTip(tip);
  b->setAutoRaise(true);
  b->setCursor(Qt::PointingHandCursor);
  b->setFocusPolicy(Qt::NoFocus);
  return b;
}

PlaybackBar::PlaybackBar(Env& e, QWidget* parent) : QFrame(parent), env_(e) {
  setObjectName("bar");
  setFixedHeight(92);
  auto* root = new QHBoxLayout(this);
  root->setContentsMargins(16, 8, 16, 8);
  root->setSpacing(12);

  // left: art + title
  auto* left = new QWidget;
  left->setFixedWidth(300);
  auto* ll = new QHBoxLayout(left);
  ll->setContentsMargins(0, 0, 0, 0);
  art_ = new QLabel;
  art_->setFixedSize(60, 60);
  art_->setCursor(Qt::PointingHandCursor);
  art_->installEventFilter(this);
  ll->addWidget(art_);
  auto* tl = new QVBoxLayout;
  tl->setSpacing(2);
  title_ = new QLabel("Nothing playing");
  title_->setStyleSheet("font-weight: 600; font-size: 14px;");
  artist_ = new QLabel;
  artist_->setObjectName("muted");
  tl->addStretch(1);
  tl->addWidget(title_);
  tl->addWidget(artist_);
  tl->addStretch(1);
  ll->addLayout(tl, 1);
  heart_ = tool("Favourite", this);
  ll->addWidget(heart_);
  root->addWidget(left);

  // center
  auto* center = new QVBoxLayout;
  center->setSpacing(2);
  auto* row = new QHBoxLayout;
  row->setSpacing(6);
  row->addStretch(1);
  shuffle_ = tool("Shuffle (S)", this);
  shuffle_->setCheckable(true);
  prev_ = tool("Previous (P)", this);
  play_ = tool("Play / Pause (Space)", this);
  play_->setObjectName("play");
  next_ = tool("Next (N)", this);
  repeat_ = tool("Repeat (R)", this);
  for (auto* b : {shuffle_, prev_, play_, next_, repeat_}) row->addWidget(b);
  row->addStretch(1);
  center->addLayout(row);
  auto* sr = new QHBoxLayout;
  cur_ = new QLabel("0:00");
  cur_->setFixedWidth(52);
  cur_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  total_ = new QLabel("0:00");
  total_->setFixedWidth(52);
  seek_ = new SeekSlider;
  seek_->setRange(0, 0);
  sr->addWidget(cur_);
  sr->addWidget(seek_, 1);
  sr->addWidget(total_);
  center->addLayout(sr);
  root->addLayout(center, 1);

  // right
  auto* right = new QWidget;
  right->setFixedWidth(330);
  auto* rl = new QHBoxLayout(right);
  rl->setContentsMargins(0, 0, 0, 0);
  rl->setSpacing(4);
  rl->addStretch(1);
  speed_ = tool("Playback speed", this);
  speed_->setPopupMode(QToolButton::InstantPopup);
  speed_->setText("1.0x");
  speed_->setToolButtonStyle(Qt::ToolButtonTextOnly);
  speed_->setMinimumWidth(46);
  auto* sm = new QMenu(speed_);
  speed_->setMenu(sm);
  connect(sm, &QMenu::aboutToShow, this, [this, sm] { buildSpeedMenu(sm); });
  mute_ = tool("Mute (M)", this);
  vol_ = new QSlider(Qt::Horizontal);
  vol_->setRange(0, 100);
  vol_->setFixedWidth(90);
  queue_ = tool("Queue", this);
  queue_->setCheckable(true);
  full_ = tool("Fullscreen (F)", this);
  more_ = tool("More: audio track, subtitles, aspect ratio, mini player", this);
  more_->setPopupMode(QToolButton::InstantPopup);
  auto* mm = new QMenu(more_);
  more_->setMenu(mm);
  connect(mm, &QMenu::aboutToShow, this, [this, mm] { buildMoreMenu(mm); });
  for (QWidget* w : std::initializer_list<QWidget*>{speed_, mute_, vol_, queue_, full_, more_}) rl->addWidget(w);
  root->addWidget(right);

  auto* fx = new QGraphicsDropShadowEffect(this);
  fx->setBlurRadius(24);
  fx->setOffset(0, -2);
  fx->setColor(QColor(0, 0, 0, 60));
  setGraphicsEffect(fx);

  Player* pl = env_.player;
  connect(play_, &QToolButton::clicked, this, [this, pl] { pl->toggle(); emit interacted(); });
  connect(prev_, &QToolButton::clicked, this, [this, pl] { pl->previous(); emit interacted(); });
  connect(next_, &QToolButton::clicked, this, [this, pl] { pl->next(); emit interacted(); });
  connect(shuffle_, &QToolButton::clicked, this, [this, pl] { pl->setShuffle(!pl->shuffle()); emit interacted(); });
  connect(repeat_, &QToolButton::clicked, this, [this, pl] {
    pl->setRepeat(pl->repeat() == Repeat::Off ? Repeat::All : pl->repeat() == Repeat::All ? Repeat::One : Repeat::Off);
    emit interacted();
  });
  connect(heart_, &QToolButton::clicked, this, [this, pl] {
    if (!pl->hasMedia()) return;
    env_.lib->setFavourite(pl->currentPath(), !env_.lib->isFavourite(pl->currentPath()));
  });
  connect(mute_, &QToolButton::clicked, this, [this, pl] { pl->setMuted(!pl->muted()); emit interacted(); });
  connect(vol_, &QSlider::valueChanged, this, [this, pl](int v) {
    if (!vol_->isSliderDown() && std::abs(pl->volume() * 100.0 - v) < 0.5) return;
    pl->setVolume(v / 100.0);
    if (v > 0 && pl->muted()) pl->setMuted(false);
    emit interacted();
  });
  connect(queue_, &QToolButton::clicked, this, [this] { emit toggleQueue(); });
  connect(full_, &QToolButton::clicked, this, [this] { emit toggleFullscreen(); });
  connect(seek_, &SeekSlider::seekRequested, this, [this, pl](int v) { pl->seekTo(v); emit interacted(); });
  connect(seek_, &QSlider::valueChanged, this, [this](int v) {
    if (seek_->dragging()) cur_->setText(media::formatTime(v));
  });
  connect(pl, &Player::positionChanged, this, [this](qint64 p) {
    if (seek_->dragging()) return;
    QSignalBlocker b(seek_);
    seek_->setValue(static_cast<int>(p));
    cur_->setText(media::formatTime(p));
  });
  connect(pl, &Player::durationChanged, this, [this](qint64 d) {
    seek_->setRange(0, static_cast<int>(std::max<qint64>(0, d)));
    total_->setText(d > 0 ? media::formatTime(d) : "0:00");
  });
  connect(pl, &Player::itemChanged, this, [this] { refreshItem(); });
  connect(pl, &Player::stateChanged, this, [this] { refreshState(); });
  connect(pl, &Player::settingsChanged, this, [this] { refreshState(); });
  connect(env_.lib, &media::Library::changed, this, [this] { refreshItem(); });
  applyTheme();
  refreshAll();
}

bool PlaybackBar::eventFilter(QObject* o, QEvent* e) {
  if (o == art_ && e->type() == QEvent::MouseButtonRelease) {
    emit openNowPlaying();
    return true;
  }
  return QFrame::eventFilter(o, e);
}

void PlaybackBar::applyTheme() {
  const QColor ic = env_.icon();
  prev_->setIcon(glyphIcon(Glyph::Prev, ic, 20));
  next_->setIcon(glyphIcon(Glyph::Next, ic, 20));
  shuffle_->setIcon(glyphIcon(Glyph::Shuffle, ic, 20));
  queue_->setIcon(glyphIcon(Glyph::Queue, ic, 20));
  more_->setIcon(glyphIcon(Glyph::More, ic, 20));
  prev_->setIconSize(QSize(20, 20));
  for (auto* b : {next_, shuffle_, queue_, more_, repeat_, mute_, full_, heart_, play_}) b->setIconSize(QSize(20, 20));
  play_->setIconSize(QSize(22, 22));
  refreshState();
  refreshItem();
}

void PlaybackBar::setFullscreen(bool fs) { full_->setIcon(glyphIcon(fs ? Glyph::ExitFullscreen : Glyph::Fullscreen, env_.icon(), 20)); }

void PlaybackBar::refreshAll() {
  refreshState();
  refreshItem();
}

void PlaybackBar::refreshState() {
  Player* pl = env_.player;
  const QColor ic = env_.icon();
  play_->setIcon(glyphIcon(pl->isPlaying() ? Glyph::Pause : Glyph::Play, Qt::white, 22));
  shuffle_->setChecked(pl->shuffle());
  shuffle_->setIcon(glyphIcon(Glyph::Shuffle, pl->shuffle() ? accent() : ic, 20));
  repeat_->setIcon(glyphIcon(pl->repeat() == Repeat::One ? Glyph::RepeatOne : Glyph::Repeat, pl->repeat() == Repeat::Off ? ic : accent(), 20));
  repeat_->setToolTip(pl->repeat() == Repeat::Off ? "Repeat: off (R)" : pl->repeat() == Repeat::All ? "Repeat: all (R)" : "Repeat: this track (R)");
  const double v = pl->muted() ? 0 : pl->volume();
  mute_->setIcon(glyphIcon(v <= 0 ? Glyph::Mute : v < 0.5 ? Glyph::VolumeLow : Glyph::Volume, ic, 20));
  QSignalBlocker b(vol_);
  vol_->setValue(static_cast<int>(std::lround(pl->volume() * 100.0)));
  speed_->setText(QString::number(pl->rate(), 'g', 3) + "x");
  full_->setIcon(glyphIcon(Glyph::Fullscreen, ic, 20));
  const bool has = pl->hasMedia();
  for (auto* x : {prev_, next_, play_, heart_}) x->setEnabled(has || pl->queue().size() > 0);
  seek_->setEnabled(has);
}

void PlaybackBar::refreshItem() {
  Player* pl = env_.player;
  const bool has = pl->hasMedia();
  const media::MediaItem it = pl->currentItem();
  title_->setText(has ? QFontMetrics(title_->font()).elidedText(it.title, Qt::ElideRight, 190) : "Nothing playing");
  title_->setToolTip(has ? it.title : QString());
  artist_->setText(has ? QFontMetrics(artist_->font()).elidedText(it.kind == media::Kind::Video ? "Video" : (it.artist.isEmpty() ? "Unknown artist" : it.artist), Qt::ElideRight, 190) : "Open a song or video to start");
  const qreal dpr = devicePixelRatioF();
  if (has && it.kind == media::Kind::Video) art_->setPixmap(env_.thumbs->get(it.path, 60, dpr).isNull() ? CoverCache::placeholder(it.path, it.title, 60, dpr, false) : env_.thumbs->get(it.path, 60, dpr));
  else if (has) art_->setPixmap(CoverCache::instance().cover(it.album.isEmpty() ? it.path : it.artist + "|" + it.album, it.path, it.title, 60, dpr));
  else art_->setPixmap(CoverCache::placeholder("none", {}, 60, dpr, false));
  const bool fav = has && env_.lib->isFavourite(it.path);
  heart_->setIcon(glyphIcon(fav ? Glyph::HeartFilled : Glyph::Heart, fav ? accent() : env_.icon(), 20));
  seek_->setRange(0, static_cast<int>(std::max<qint64>(0, pl->duration())));
  total_->setText(pl->duration() > 0 ? media::formatTime(pl->duration()) : "0:00");
  refreshState();
}

void PlaybackBar::buildSpeedMenu(QMenu* m) {
  m->clear();
  const double cur = env_.player->rate();
  for (double r : {0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0}) {
    QAction* a = m->addAction(QString::number(r, 'g', 3) + "x" + (r == 1.0 ? "  (normal)" : ""), [this, r] {
      env_.player->setRate(r);
      emit interacted();
    });
    a->setCheckable(true);
    a->setChecked(std::abs(cur - r) < 0.001);
  }
}

void PlaybackBar::buildMoreMenu(QMenu* m) {
  m->clear();
  Player* pl = env_.player;
  const QColor ic = env_.icon();
  const bool video = pl->isVideo();
  QMenu* au = m->addMenu(glyphIcon(Glyph::Audio, ic, 16), "Audio track");
  const QStringList atr = pl->audioTrackNames();
  if (atr.size() < 2) {
    au->addAction(atr.isEmpty() ? "No audio tracks" : atr.first())->setEnabled(false);
  } else {
    for (int i = 0; i < atr.size(); ++i) {
      QAction* a = au->addAction(atr[i], [this, pl, i] { pl->setAudioTrack(i); emit interacted(); });
      a->setCheckable(true);
      a->setChecked(pl->activeAudioTrack() == i);
    }
  }
  au->setEnabled(pl->hasMedia());
  QMenu* su = m->addMenu(glyphIcon(Glyph::Subtitle, ic, 16), "Subtitles");
  su->setEnabled(video);
  QAction* off = su->addAction("Off", [this, pl] { pl->clearSubtitles(); emit interacted(); });
  off->setCheckable(true);
  off->setChecked(pl->externalSubtitle().isEmpty() && pl->activeEmbeddedSubtitle() < 0);
  const QStringList sub = pl->embeddedSubtitleNames();
  for (int i = 0; i < sub.size(); ++i) {
    QAction* a = su->addAction(sub[i], [this, pl, i] { pl->setEmbeddedSubtitle(i); emit interacted(); });
    a->setCheckable(true);
    a->setChecked(pl->activeEmbeddedSubtitle() == i);
  }
  if (!pl->externalSubtitle().isEmpty()) {
    QAction* a = su->addAction("File: " + QFileInfo(pl->externalSubtitle()).fileName());
    a->setCheckable(true);
    a->setChecked(true);
  }
  su->addSeparator();
  su->addAction("Load subtitle file (.srt, .vtt)...", this, [this] { emit loadSubtitle(); });
  QAction* ea = su->addAction("Subtitles earlier (-0.5 s)", [this, pl] { pl->setSubtitleDelay(pl->subtitleDelay() - 500); emit interacted(); });
  QAction* la = su->addAction("Subtitles later (+0.5 s)", [this, pl] { pl->setSubtitleDelay(pl->subtitleDelay() + 500); emit interacted(); });
  ea->setEnabled(!pl->externalSubtitle().isEmpty());
  la->setEnabled(!pl->externalSubtitle().isEmpty());
  QMenu* as = m->addMenu("Aspect ratio");
  as->setEnabled(video);
  const QStringList names{"Fit (keep proportions)", "Fill (crop edges)", "Stretch"};
  for (int i = 0; i < 3; ++i) {
    QAction* a = as->addAction(names[i], [this, i] {
      aspect_ = i;
      emit aspectChosen(i);
      emit interacted();
    });
    a->setCheckable(true);
    a->setChecked(aspect_ == i);
  }
  m->addSeparator();
  QAction* mini = m->addAction(glyphIcon(Glyph::Mini, ic, 16), "Mini player (floating window)", this, [this] { emit toggleMini(); });
  mini->setEnabled(video);
  m->addAction(glyphIcon(Glyph::Fullscreen, ic, 16), "Fullscreen", this, [this] { emit toggleFullscreen(); })->setEnabled(video);
}

}  // namespace screw::media_ui
