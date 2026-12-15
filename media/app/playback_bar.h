#pragma once
#include <QFrame>
#include <QLabel>
#include <QSlider>
#include <QToolButton>

#include "env.h"

namespace screw::media_ui {

/// Slider that jumps to the clicked position and reports drags.
class SeekSlider : public QSlider {
  Q_OBJECT
 public:
  explicit SeekSlider(QWidget* parent = nullptr) : QSlider(Qt::Horizontal, parent) { setCursor(Qt::PointingHandCursor); }
  bool dragging() const { return dragging_; }

 signals:
  void seekRequested(int value);  ///< on release / click

 protected:
  void mousePressEvent(QMouseEvent* e) override;
  void mouseMoveEvent(QMouseEvent* e) override;
  void mouseReleaseEvent(QMouseEvent* e) override;

 private:
  bool dragging_ = false;
  int valueAt(int x) const;
};

/// Bottom bar: now playing, transport, seek, speed, volume, queue and the "more" menu (tracks, subtitles, aspect, mini player...).
class PlaybackBar : public QFrame {
  Q_OBJECT
 public:
  explicit PlaybackBar(Env& e, QWidget* parent = nullptr);
  void applyTheme();
  void setFullscreen(bool fs);

 signals:
  void openNowPlaying();
  void toggleQueue();
  void toggleFullscreen();
  void toggleMini();
  void loadSubtitle();
  void aspectChosen(int mode);  ///< 0 fit, 1 fill, 2 stretch
  void interacted();            ///< any use of a control (keeps the fullscreen bar visible)

 protected:
  bool eventFilter(QObject* o, QEvent* e) override;

 private:
  Env& env_;
  QLabel *art_, *title_, *artist_, *cur_, *total_, *speedLabel_;
  QToolButton *shuffle_, *prev_, *play_, *next_, *repeat_, *heart_, *speed_, *mute_, *queue_, *more_, *full_;
  SeekSlider* seek_;
  QSlider* vol_;
  int aspect_ = 0;
  void refreshAll();
  void refreshState();
  void refreshItem();
  void buildMoreMenu(QMenu* m);
  void buildSpeedMenu(QMenu* m);
};

}  // namespace screw::media_ui
