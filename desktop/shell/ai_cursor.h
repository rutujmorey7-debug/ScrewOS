#pragma once

#include <QPoint>
#include <QPushButton>
#include <QWidget>

class QLabel;
class QVariantAnimation;

namespace screw::shell {

/// The AI's pointer: a bright arrow with an "AI" tag, drawn on a transparent overlay above all windows. It is purely
/// visual (it never receives or generates input); DesktopControl moves it to whatever it is about to act on so the
/// user can see what the AI is doing. Not drawn at all while no AI request is active.
class AiCursor : public QWidget {
  Q_OBJECT
 public:
  explicit AiCursor(QWidget* parent);
  void setActive(bool on);
  bool isActive() const noexcept { return active_; }
  void moveToGlobal(const QPoint& globalPos);
  QPoint position() const noexcept { return pos_; }  ///< In overlay (parent) coordinates.
  void setAnimated(bool on) { animated_ = on; }
  void fitToParent();

 protected:
  void paintEvent(QPaintEvent*) override;

 private:
  bool active_ = false;
  bool animated_ = true;
  QPoint pos_{40, 40};
  QVariantAnimation* anim_ = nullptr;
};

/// Always-visible strip while the AI operates the desktop: says so, and offers Pause/Resume and Stop.
class AiControlBar : public QWidget {
  Q_OBJECT
 public:
  explicit AiControlBar(QWidget* parent);
  void setRunning(bool running, bool paused);
  QPushButton* pauseButton() const noexcept { return pause_; }
  QPushButton* stopButton() const noexcept { return stop_; }

 signals:
  void pauseToggled();
  void stopRequested();

 private:
  QLabel* label_;
  QPushButton* pause_;
  QPushButton* stop_;
};

}  // namespace screw::shell
