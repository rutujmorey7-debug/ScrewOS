#pragma once
// The playback engine of SCREW Media Player: QMediaPlayer (GStreamer backend) + queue + resume/recents bookkeeping + subtitles.
#include <QAudioDevice>
#include <QAudioOutput>
#include <QMediaPlayer>
#include <QObject>
#include <QTimer>
#include <QVideoSink>

#include "library.h"
#include "play_queue.h"
#include "subtitles.h"

namespace screw::media_ui {

class Player : public QObject {
  Q_OBJECT
 public:
  explicit Player(media::Library* lib, QObject* parent = nullptr);
  ~Player() override;

  QMediaPlayer* media() { return &player_; }
  QAudioOutput* audio() { return &audio_; }
  media::PlayQueue& queue() { return queue_; }
  media::Library* library() { return lib_; }

  // ---- what is loaded
  QString currentPath() const { return queue_.currentPath().isEmpty() ? loadedPath_ : queue_.currentPath(); }
  bool hasMedia() const { return !loadedPath_.isEmpty(); }
  media::MediaItem currentItem() const { return item_; }
  bool isVideo() const { return item_.kind == media::Kind::Video; }
  QMediaPlayer::PlaybackState state() const { return player_.playbackState(); }
  bool isPlaying() const { return state() == QMediaPlayer::PlayingState; }
  qint64 position() const { return player_.position(); }
  qint64 duration() const { return player_.duration() > 0 ? player_.duration() : item_.durationMs; }

  // ---- transport
  /// Replaces the queue with `paths` and starts playing entry `start`.
  void playPaths(const QStringList& paths, int start = 0);
  void playIndex(int index);
  void enqueue(const QStringList& paths);
  void playNextAfterCurrent(const QStringList& paths);
  void play();
  void pause();
  void toggle();
  void stop();
  void next();
  void previous();  ///< restarts the current entry when more than 3 s in, else goes to the previous one
  void removeFromQueue(int index);
  void moveInQueue(int from, int to);
  void clearQueue();
  void seekTo(qint64 ms);
  void seekBy(qint64 deltaMs);

  // ---- settings
  double volume() const { return audio_.volume(); }
  void setVolume(double v);
  bool muted() const { return audio_.isMuted(); }
  void setMuted(bool m);
  double rate() const { return player_.playbackRate(); }
  void setRate(double r);
  bool shuffle() const { return queue_.shuffle(); }
  void setShuffle(bool on);
  media::Repeat repeat() const { return queue_.repeat(); }
  void setRepeat(media::Repeat r);
  void setAudioDevice(const QAudioDevice& d) { audio_.setDevice(d); }

  // ---- tracks and subtitles
  QStringList audioTrackNames() const;
  int activeAudioTrack() const { return player_.activeAudioTrack(); }
  void setAudioTrack(int i) { player_.setActiveAudioTrack(i); }
  QStringList embeddedSubtitleNames() const;
  int activeEmbeddedSubtitle() const { return player_.activeSubtitleTrack(); }
  void setEmbeddedSubtitle(int i);
  bool loadSubtitleFile(const QString& path, QString* error);
  void clearSubtitles();
  QString externalSubtitle() const { return subPath_; }
  void setSubtitleDelay(qint64 ms);
  qint64 subtitleDelay() const { return subDelay_; }
  /// Embedded subtitle text arrives through the video sink of whatever widget shows the picture.
  void attachSink(QVideoSink* sink);
  QString currentSubtitleText() const { return subText_; }

  void savePositionNow();

 signals:
  void itemChanged();                          ///< a different file was loaded
  void stateChanged();                         ///< play/pause/stop
  void positionChanged(qint64 ms);
  void durationChanged(qint64 ms);
  void queueChanged();
  void settingsChanged();                      ///< volume, mute, speed, shuffle, repeat
  void tracksChanged();                        ///< audio / subtitle track lists
  void subtitleTextChanged(const QString& t);
  void errorMessage(const QString& text);      ///< user-presentable playback error
  void resumed(qint64 ms);
  void trackStarted(const screw::media::MediaItem& item);

 private:
  media::Library* lib_;
  QMediaPlayer player_;
  QAudioOutput audio_;
  media::PlayQueue queue_;
  media::MediaItem item_;
  QString loadedPath_;
  qint64 pendingResume_ = 0;
  bool announced_ = false;
  int failures_ = 0;
  media::Subtitles subs_;
  QString subPath_, subText_, embeddedText_;
  qint64 subDelay_ = 0;
  QTimer saveTimer_;
  void loadCurrent(bool autoplay);
  void onStatus(QMediaPlayer::MediaStatus s);
  void onError(QMediaPlayer::Error e, const QString& text);
  void updateSubtitle(qint64 pos);
  void setSubText(const QString& t);
  void fail(const QString& why);
};

}  // namespace screw::media_ui
