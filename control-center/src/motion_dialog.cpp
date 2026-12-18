#include "motion_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "screw/motion/dock_math.h"
#include "screw/motion/spring.h"
#include "screw/motion/tween.h"

namespace screw::controlcenter {

namespace sm = screw::motion;

/// Draws one window-like card moved by the real spring/tween code, plus a small dock row
/// magnified by the real dock layout, so the user sees what the settings do.
class MotionPreview : public QWidget {
 public:
  explicit MotionPreview(QWidget* parent) : QWidget(parent) {
    setMinimumSize(420, 150);
    setMouseTracking(true);
    timer_.setInterval(8);
    connect(&timer_, &QTimer::timeout, this, [this] { tick(); });
  }

  void setSettings(const sm::MotionSettings& s) {
    settings_ = s;
    spring_.setParams(s.windowSpring());
    update();
  }

  void play() {
    atRight_ = !atRight_;
    const double target = atRight_ ? 1.0 : 0.0;
    const double ms = settings_.effectiveDurationMs(380.0);
    if (ms <= 0.0 || !settings_.windowMotion()) {
      spring_.snapTo(target);
      fade_ = sm::Tween(1.0, 1.0, 0.0);
      update();
      return;
    }
    spring_.setTarget(target);
    if (!settings_.allowsSpatialMotion()) {  // reduced motion: short fade instead of travel
      spring_.snapTo(target);
      fade_ = sm::Tween(0.0, 1.0, ms, sm::Easing::EaseOutCubic);
    } else {
      fade_ = sm::Tween(0.4, 1.0, ms, settings_.entranceEasing());
    }
    clock_.restart();
    timer_.start();
  }

 protected:
  void mouseMoveEvent(QMouseEvent* e) override {
    pointer_ = e->position().x();
    hover_ = e->position().y() > height() - 64;
    update();
  }
  void leaveEvent(QEvent*) override {
    hover_ = false;
    update();
  }
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), QColor("#14191C"));
    const double travel = width() - 140.0;
    const double x = 20.0 + travel * spring_.position();
    p.setOpacity(std::min(1.0, std::max(0.0, fade_.value())));
    p.setBrush(QColor("#FF6A38"));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(QRectF(x, 16, 100, 56), 12, 12);
    p.setOpacity(1.0);

    sm::DockMagnification m;
    m.baseSize = 28;
    m.spacing = 6;
    m.radius = 70;
    const int count = 7;
    const bool magnify = hover_ && settings_.dockMagnificationActive();
    const double rowWidth = count * (m.baseSize + m.spacing);
    const double left = (width() - rowWidth) / 2.0;
    const auto items = sm::layoutDock(count, m, magnify, pointer_ - left);
    for (const auto& it : items) {
      p.setBrush(QColor("#8DDAE5"));
      p.drawRoundedRect(QRectF(left + it.x, height() - 12 - it.size, it.size, it.size), 7, 7);
    }
  }

 private:
  void tick() {
    const double dt = clock_.restart() / 1000.0;
    spring_.step(dt);
    fade_.advance(dt * 1000.0);
    update();
    if (spring_.settled() && fade_.finished()) {
      spring_.snapTo(spring_.target());
      timer_.stop();
    }
  }

  sm::MotionSettings settings_;
  sm::Spring spring_{0.0};
  sm::Tween fade_{1.0, 1.0, 0.0};
  QTimer timer_;
  QElapsedTimer clock_;
  bool atRight_ = false;
  bool hover_ = false;
  double pointer_ = 0.0;
};

MotionDialog::MotionDialog(const screw::core::Config& config, std::string configPath, QWidget* parent)
    : QDialog(parent), config_(config), configPath_(std::move(configPath)) {
  setWindowTitle("Animation settings");
  auto* layout = new QVBoxLayout(this);
  auto* form = new QFormLayout;
  enabled_ = new QCheckBox("Enable animations");
  speed_ = new QDoubleSpinBox;
  speed_->setRange(sm::MotionSettings::kMinSpeed, sm::MotionSettings::kMaxSpeed);
  speed_->setSingleStep(0.25);
  speed_->setSuffix("×");
  reduced_ = new QCheckBox("Reduce motion (no travel, bounce or magnification; short fades only)");
  style_ = new QComboBox;
  style_->addItems({"subtle", "balanced", "expressive"});
  windows_ = new QCheckBox("Window animations");
  dockMagnify_ = new QCheckBox("Dock magnification");
  dockBounce_ = new QCheckBox("Dock bounce (not in Subtle style)");
  dockHide_ = new QCheckBox("Animate dock hide/show");
  form->addRow(enabled_);
  form->addRow("Speed", speed_);
  form->addRow("Motion style", style_);
  form->addRow(reduced_);
  form->addRow(windows_);
  form->addRow(dockMagnify_);
  form->addRow(dockBounce_);
  form->addRow(dockHide_);
  layout->addLayout(form);

  preview_ = new MotionPreview(this);
  layout->addWidget(new QLabel("Preview (hover the dock row; press Play to move the card):"));
  layout->addWidget(preview_);
  auto* play = new QPushButton("Play");
  layout->addWidget(play);
  connect(play, &QPushButton::clicked, this, [this] { preview_->play(); });

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
  layout->addWidget(buttons);
  const bool canSave = !configPath_.empty();
  buttons->button(QDialogButtonBox::Apply)->setEnabled(canSave);
  buttons->button(QDialogButtonBox::Ok)->setEnabled(canSave);
  if (!canSave) layout->addWidget(new QLabel("No configuration file path: changes cannot be saved."));
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] {
    const QString err = save();
    if (!err.isEmpty()) QMessageBox::warning(this, "Animation settings", err);
  });
  connect(buttons, &QDialogButtonBox::accepted, this, [this] {
    const QString err = save();
    if (err.isEmpty()) accept();
    else QMessageBox::warning(this, "Animation settings", err);
  });

  for (auto* box : {enabled_, reduced_, windows_, dockMagnify_, dockBounce_, dockHide_}) {
    connect(box, &QCheckBox::toggled, this, [this] { settingsChanged(); });
  }
  connect(speed_, &QDoubleSpinBox::valueChanged, this, [this] { settingsChanged(); });
  connect(style_, &QComboBox::currentIndexChanged, this, [this] { settingsChanged(); });

  std::string warnings;
  setSettings(sm::MotionSettings::fromConfig(config_, &warnings));
  if (!warnings.empty()) layout->insertWidget(0, new QLabel(QString::fromStdString("Ignored invalid values:\n" + warnings)));
}

sm::MotionSettings MotionDialog::settings() const {
  sm::MotionSettings s;
  s.enabled = enabled_->isChecked();
  s.speed = speed_->value();
  s.reducedMotion = reduced_->isChecked();
  sm::parseMotionStyle(style_->currentText().toStdString(), s.style);
  s.windowAnimations = windows_->isChecked();
  s.dockMagnification = dockMagnify_->isChecked();
  s.dockBounce = dockBounce_->isChecked();
  s.dockAutoHideAnimation = dockHide_->isChecked();
  return s;
}

void MotionDialog::setSettings(const sm::MotionSettings& s) {
  enabled_->setChecked(s.enabled);
  speed_->setValue(s.speed);
  reduced_->setChecked(s.reducedMotion);
  style_->setCurrentText(sm::toString(s.style));
  windows_->setChecked(s.windowAnimations);
  dockMagnify_->setChecked(s.dockMagnification);
  dockBounce_->setChecked(s.dockBounce);
  dockHide_->setChecked(s.dockAutoHideAnimation);
  settingsChanged();
}

void MotionDialog::settingsChanged() {
  const sm::MotionSettings s = settings();
  preview_->setSettings(s);
  // Controls that cannot have an effect under the current choice are disabled, not left lying.
  const bool on = s.enabled;
  speed_->setEnabled(on && !s.reducedMotion);
  reduced_->setEnabled(on);
  style_->setEnabled(on && !s.reducedMotion);
  windows_->setEnabled(on);
  dockMagnify_->setEnabled(on && !s.reducedMotion);
  dockBounce_->setEnabled(on && !s.reducedMotion && s.style != sm::MotionStyle::Subtle);
  dockHide_->setEnabled(on);
}

QString MotionDialog::save() {
  if (configPath_.empty()) return "No configuration file path is set.";
  screw::core::Config merged = config_;  // keep every other key the user has
  if (const auto st = settings().saveTo(merged); !st.isOk()) return QString::fromStdString(st.message());
  if (const auto st = merged.saveToFile(configPath_); !st.isOk()) return QString::fromStdString(st.message());
  config_ = merged;
  return {};
}

}  // namespace screw::controlcenter
