#include "player.h"

#include <QFileInfo>
#include <QMediaMetaData>
#include <QUrl>

namespace screw::media_ui {

using media::Kind;
using media::Repeat;

Player::Player(media::Library* lib, QObject* parent) : QObject(parent), lib_(lib) {
  player_.setAudioOutput(&audio_);
  audio_.setVolume(static_cast<float>(std::clamp(lib_->setting("volume", 0.8).toDouble(), 0.0, 1.0)));
  audio_.setMuted(lib_->setting("muted", false).toBool());
  queue_.setRepeat(static_cast<Repeat>(std::clamp(lib_->setting("repeat", 0).toInt(), 0, 2)));
  queue_.setShuffle(lib_->setting("shuffle", false).toBool());

  connect(&player_, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState s) {
    if (s == QMediaPlayer::PlayingState && !announced_ && hasMedia()) {
      announced_ = true;
      lib_->noteRecent(loadedPath_);
      emit trackStarted(item_);
    }
    if (s != QMediaPlayer::PlayingState) savePositionNow();
    emit stateChanged();
  });
  connect(&player_, &QMediaPlayer::positionChanged, this, [this](qint64 p) {
    updateSubtitle(p);
    emit positionChanged(p);
  });
  connect(&player_, &QMediaPlayer::durationChanged, this, [this](qint64 d) {
    if (d > 0 && hasMedia()) {
      item_.durationMs = d;
      lib_->setDuration(loadedPath_, d);
    }
    emit durationChanged(d);
  });
  connect(&player_, &QMediaPlayer::mediaStatusChanged, this, &Player::onStatus);
  connect(&player_, &QMediaPlayer::errorOccurred, this, &Player::onError);
  connect(&player_, &QMediaPlayer::tracksChanged, this, &Player::tracksChanged);
  connect(&player_, &QMediaPlayer::playbackRateChanged, this, [this] { emit settingsChanged(); });
  connect(&audio_, &QAudioOutput::volumeChanged, this, [this](float) { emit settingsChanged(); });
  connect(&audio_, &QAudioOutput::mutedChanged, this, [this](bool) { emit settingsChanged(); });
  saveTimer_.setInterval(5000);
  connect(&saveTimer_, &QTimer::timeout, this, [this] {
    if (isPlaying()) savePositionNow();
  });
  saveTimer_.start();
}

Player::~Player() {
  savePositionNow();
  player_.stop();
}

// ---------------------------------------------------------------- queue / transport

void Player::playPaths(const QStringList& paths, int start) {
  if (paths.isEmpty()) return;
  queue_.setItems(paths, std::clamp(start, 0, static_cast<int>(paths.size()) - 1));
  failures_ = 0;
  emit queueChanged();
  loadCurrent(true);
}

void Player::playIndex(int index) {
  if (!queue_.setCurrent(index)) return;
  failures_ = 0;
  emit queueChanged();
  loadCurrent(true);
}

void Player::enqueue(const QStringList& paths) {
  const bool wasEmpty = queue_.size() == 0;
  queue_.append(paths);
  emit queueChanged();
  if (wasEmpty && !paths.isEmpty()) {
    queue_.setCurrent(0);
    loadCurrent(false);
  }
}

void Player::playNextAfterCurrent(const QStringList& paths) {
  if (queue_.size() == 0) {
    playPaths(paths, 0);
    return;
  }
  queue_.insertNext(paths);
  emit queueChanged();
}

void Player::loadCurrent(bool autoplay) {
  savePositionNow();
  const QString path = queue_.currentPath();
  if (path.isEmpty()) return;
  if (!QFileInfo::exists(path)) {
    fail(QString("\"%1\" no longer exists on disk.").arg(QFileInfo(path).fileName()));
    return;
  }
  media::MediaItem it;
  if (!lib_->lookup(path, &it)) {
    fail(QString("\"%1\" cannot be read (permission denied?).").arg(QFileInfo(path).fileName()));
    return;
  }
  loadedPath_ = path;
  item_ = it;
  announced_ = false;
  clearSubtitles();
  pendingResume_ = 0;
  if (lib_->setting("resume", true).toBool() && (it.kind == Kind::Video || it.durationMs > 10 * 60 * 1000)) pendingResume_ = lib_->position(path);
  player_.setSource(QUrl::fromLocalFile(path));
  emit itemChanged();
  const QString sub = it.kind == Kind::Video ? media::Subtitles::findFor(path) : QString();
  if (!sub.isEmpty()) {
    QString err;
    loadSubtitleFile(sub, &err);
  }
  if (autoplay) player_.play();
}

void Player::onStatus(QMediaPlayer::MediaStatus s) {
  switch (s) {
    case QMediaPlayer::LoadedMedia:
    case QMediaPlayer::BufferedMedia:
      failures_ = 0;
      if (pendingResume_ > 0) {
        const qint64 p = pendingResume_;
        pendingResume_ = 0;
        player_.setPosition(p);
        emit resumed(p);
      }
      break;
    case QMediaPlayer::EndOfMedia: {
      lib_->savePosition(loadedPath_, duration(), duration());  // finished: forget the resume point
      const int n = queue_.advance(true);
      if (n >= 0) {
        emit queueChanged();
        loadCurrent(true);
      } else {
        player_.setPosition(0);
        emit stateChanged();
      }
      break;
    }
    case QMediaPlayer::InvalidMedia:
      break;  // errorOccurred carries the reason
    default:
      break;
  }
}

void Player::onError(QMediaPlayer::Error e, const QString& text) {
  if (e == QMediaPlayer::NoError) return;
  QString why = text.trimmed();
  if (e == QMediaPlayer::FormatError) why = "This format or codec is not supported on this system" + (why.isEmpty() ? QString() : " (" + why + ")") + ".";
  else if (e == QMediaPlayer::ResourceError) why = "The file could not be opened" + (why.isEmpty() ? QString() : " (" + why + ")") + ".";
  else if (why.isEmpty()) why = "Playback failed.";
  fail(QString("Cannot play \"%1\": %2").arg(QFileInfo(loadedPath_.isEmpty() ? queue_.currentPath() : loadedPath_).fileName(), why));
}

void Player::fail(const QString& why) {
  emit errorMessage(why);
  ++failures_;
  // Keep going through the queue, but stop once every entry in a row has failed (no endless loop on a broken album).
  if (failures_ < queue_.size() && queue_.nextIndex(false) >= 0) {
    QTimer::singleShot(400, this, [this] {
      const int n = queue_.advance(false);
      if (n >= 0) {
        emit queueChanged();
        loadCurrent(true);
      }
    });
  } else {
    player_.stop();
    emit stateChanged();
  }
}

void Player::play() {
  if (!hasMedia()) {
    if (queue_.size() > 0) {
      if (queue_.current() < 0) queue_.setCurrent(0);
      loadCurrent(true);
    }
    return;
  }
  if (player_.mediaStatus() == QMediaPlayer::EndOfMedia) player_.setPosition(0);
  player_.play();
}

void Player::pause() { player_.pause(); }

void Player::toggle() {
  if (isPlaying()) pause();
  else play();
}

void Player::stop() {
  savePositionNow();
  player_.stop();
  player_.setPosition(0);
}

void Player::next() {
  const int n = queue_.advance(false);
  if (n < 0) {
    if (queue_.size() > 0 && queue_.repeat() == Repeat::Off) stop();
    return;
  }
  emit queueChanged();
  loadCurrent(true);
}

void Player::previous() {
  if (position() > 3000 || queue_.previousIndex() < 0) {
    seekTo(0);
    return;
  }
  if (queue_.retreat() >= 0) {
    emit queueChanged();
    loadCurrent(true);
  }
}

void Player::removeFromQueue(int index) {
  queue_.removeAt(index);
  emit queueChanged();
}

void Player::moveInQueue(int from, int to) {
  queue_.move(from, to);
  emit queueChanged();
}

void Player::clearQueue() {
  queue_.clear();
  emit queueChanged();
}

void Player::seekTo(qint64 ms) {
  if (!hasMedia()) return;
  const qint64 d = duration();
  player_.setPosition(std::clamp<qint64>(ms, 0, d > 0 ? d : ms));
}

void Player::seekBy(qint64 delta) { seekTo(position() + delta); }

void Player::savePositionNow() {
  if (!hasMedia()) return;
  if (item_.kind == Kind::Video || item_.durationMs > 10 * 60 * 1000) lib_->savePosition(loadedPath_, position(), duration());
}

// ---------------------------------------------------------------- settings

void Player::setVolume(double v) {
  audio_.setVolume(static_cast<float>(std::clamp(v, 0.0, 1.0)));
  lib_->setSetting("volume", audio_.volume());
}

void Player::setMuted(bool m) {
  audio_.setMuted(m);
  lib_->setSetting("muted", m);
}

void Player::setRate(double r) { player_.setPlaybackRate(std::clamp(r, 0.25, 4.0)); }

void Player::setShuffle(bool on) {
  queue_.setShuffle(on);
  lib_->setSetting("shuffle", on);
  emit settingsChanged();
}

void Player::setRepeat(Repeat r) {
  queue_.setRepeat(r);
  lib_->setSetting("repeat", static_cast<int>(r));
  emit settingsChanged();
}

// ---------------------------------------------------------------- tracks & subtitles

static QString trackName(const QMediaMetaData& m, int index, const char* what) {
  const QString lang = m.stringValue(QMediaMetaData::Language);
  const QString title = m.stringValue(QMediaMetaData::Title);
  QString s = QString("%1 %2").arg(what).arg(index + 1);
  if (!title.isEmpty()) s += " - " + title;
  if (!lang.isEmpty()) s += " (" + lang + ")";
  return s;
}

QStringList Player::audioTrackNames() const {
  QStringList out;
  const auto t = player_.audioTracks();
  for (int i = 0; i < t.size(); ++i) out << trackName(t[i], i, "Track");
  return out;
}

QStringList Player::embeddedSubtitleNames() const {
  QStringList out;
  const auto t = player_.subtitleTracks();
  for (int i = 0; i < t.size(); ++i) out << trackName(t[i], i, "Subtitle");
  return out;
}

void Player::setEmbeddedSubtitle(int i) {
  if (i >= 0) {  // choosing an embedded track replaces an external file
    subs_.clear();
    subPath_.clear();
  }
  player_.setActiveSubtitleTrack(i);
  if (i < 0) {
    embeddedText_.clear();
    setSubText(QString());
  }
  emit tracksChanged();
}

bool Player::loadSubtitleFile(const QString& path, QString* error) {
  media::Subtitles s;
  if (!s.load(path, error)) return false;
  subs_ = s;
  subPath_ = path;
  player_.setActiveSubtitleTrack(-1);
  embeddedText_.clear();
  updateSubtitle(position());
  emit tracksChanged();
  return true;
}

void Player::clearSubtitles() {
  subs_.clear();
  subPath_.clear();
  embeddedText_.clear();
  subDelay_ = 0;
  setSubText(QString());
  if (player_.activeSubtitleTrack() >= 0) player_.setActiveSubtitleTrack(-1);
  emit tracksChanged();
}

void Player::setSubtitleDelay(qint64 ms) {
  subDelay_ = ms;
  updateSubtitle(position());
}

void Player::attachSink(QVideoSink* sink) {
  if (!sink) return;
  connect(sink, &QVideoSink::subtitleTextChanged, this, [this](const QString& t) {
    embeddedText_ = t;
    if (subs_.isEmpty()) setSubText(t);
  });
}

void Player::updateSubtitle(qint64 pos) {
  if (!subs_.isEmpty()) setSubText(subs_.textAt(pos, subDelay_));
}

void Player::setSubText(const QString& t) {
  if (t == subText_) return;
  subText_ = t;
  emit subtitleTextChanged(t);
}

}  // namespace screw::media_ui
