#include "ai_cursor.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>

namespace screw::shell {

AiCursor::AiCursor(QWidget* parent) : QWidget(parent) {
  setAttribute(Qt::WA_TransparentForMouseEvents);
  setAttribute(Qt::WA_NoSystemBackground);
  setFocusPolicy(Qt::NoFocus);
  anim_ = new QVariantAnimation(this);
  anim_->setDuration(160);
  connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
    pos_ = v.toPoint();
    update();
  });
  hide();
}

void AiCursor::fitToParent() {
  if (parentWidget() != nullptr) setGeometry(parentWidget()->rect());
}

void AiCursor::setActive(bool on) {
  active_ = on;
  if (on) {
    fitToParent();
    show();
    raise();
  } else {
    anim_->stop();
    hide();
  }
}

void AiCursor::moveToGlobal(const QPoint& g) {
  fitToParent();
  const QPoint target = mapFromGlobal(g);
  anim_->stop();
  if (animated_ && active_ && isVisible()) {
    anim_->setStartValue(pos_);
    anim_->setEndValue(target);
    anim_->start();  // a short move (160 ms) so the user can follow it; no timers run while idle
  } else {
    pos_ = target;
    update();
  }
  raise();
}

void AiCursor::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  // Orange arrow with a dark outline and a tag: unlike the white system pointer, so the two are never confused.
  QPainterPath arrow;
  arrow.moveTo(pos_);
  arrow.lineTo(pos_ + QPoint(0, 18));
  arrow.lineTo(pos_ + QPoint(5, 14));
  arrow.lineTo(pos_ + QPoint(9, 22));
  arrow.lineTo(pos_ + QPoint(12, 21));
  arrow.lineTo(pos_ + QPoint(8, 13));
  arrow.lineTo(pos_ + QPoint(14, 13));
  arrow.closeSubpath();
  p.setPen(QPen(QColor("#202020"), 1.5));
  p.setBrush(QColor("#FF7A00"));
  p.drawPath(arrow);
  const QRect tag(pos_ + QPoint(16, 16), QSize(24, 14));
  p.setBrush(QColor("#FF7A00"));
  p.drawRect(tag);
  p.setPen(Qt::white);
  QFont f = font();
  f.setBold(true);
  f.setPixelSize(10);
  p.setFont(f);
  p.drawText(tag, Qt::AlignCenter, "AI");
}

AiControlBar::AiControlBar(QWidget* parent) : QWidget(parent) {
  setObjectName("aiControlBar");
  setAutoFillBackground(true);
  auto* l = new QHBoxLayout(this);
  l->setContentsMargins(6, 3, 6, 3);
  label_ = new QLabel("SCREW AI is operating the desktop", this);
  pause_ = new QPushButton("Pause", this);
  stop_ = new QPushButton("Stop", this);
  l->addWidget(label_);
  l->addWidget(pause_);
  l->addWidget(stop_);
  connect(pause_, &QPushButton::clicked, this, &AiControlBar::pauseToggled);
  connect(stop_, &QPushButton::clicked, this, &AiControlBar::stopRequested);
  QPalette pal = palette();
  pal.setColor(QPalette::Window, QColor("#FFE9CC"));
  pal.setColor(QPalette::WindowText, Qt::black);
  setPalette(pal);
  hide();
}

void AiControlBar::setRunning(bool running, bool paused) {
  setVisible(running);
  label_->setText(paused ? "SCREW AI is paused (Ctrl+Alt+Esc stops it)" : "SCREW AI is operating the desktop (Ctrl+Alt+Esc stops it)");
  pause_->setText(paused ? "Resume" : "Pause");
  adjustSize();
  if (running) raise();
}

}  // namespace screw::shell
