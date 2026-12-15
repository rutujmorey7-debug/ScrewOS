#pragma once
#include <QLabel>
#include <QListWidget>
#include <QStackedWidget>
#include <QVideoWidget>

#include "env.h"

namespace screw::media_ui {

/// The picture: QVideoWidget plus a subtitle overlay. Click toggles play, double-click toggles fullscreen.
class VideoView : public QWidget {
  Q_OBJECT
 public:
  explicit VideoView(Env& e, QWidget* parent = nullptr);
  QVideoWidget* video() { return video_; }
  /// Re-creates the video surface after the view was moved between top-level windows (Wayland needs this).
  void rebindOutput();
  void setAspect(int mode);  ///< 0 fit, 1 fill, 2 stretch
  int aspect() const { return aspect_; }
  void setSubtitleFontScale(double s);

 signals:
  void clicked();
  void doubleClicked();
  void mouseMoved();

 protected:
  bool eventFilter(QObject* o, QEvent* e) override;
  void resizeEvent(QResizeEvent* e) override;

 private:
  Env& env_;
  QVideoWidget* video_;
  QLabel* sub_;
  int aspect_ = 0;
  double scale_ = 1.0;
  void placeSubtitle();
};

/// "Now playing": cover art (music) or the video, with the queue on the right.
class NowPlayingPage : public Page {
  Q_OBJECT
 public:
  explicit NowPlayingPage(Env& e, QWidget* parent = nullptr);
  VideoView* videoView() { return video_; }
  QWidget* videoSlot() { return videoSlot_; }
  void showQueue(bool on);
  bool queueVisible() const { return queuePanel_->isVisible(); }
  void refresh() override;

 private:
  VideoView* video_;
  QWidget* videoSlot_;
  QStackedWidget* stack_;
  QLabel *cover_, *title_, *sub_, *emptyHint_;
  QWidget* queuePanel_;
  QListWidget* list_;
  bool rebuilding_ = false;
  void rebuildQueue();
  void updateArt();
  void resizeEvent(QResizeEvent* e) override;
};

}  // namespace screw::media_ui
