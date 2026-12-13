#include "settings_components.h"

#include <app_icons.h>

#include <QHBoxLayout>
#include <QStyle>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace screw::settings {

// ---- SettingsToggle -----------------------------------------------------------------------------

SettingsToggle::SettingsToggle(QWidget* parent, bool animate) : QAbstractButton(parent), animate_(animate) {
  setCheckable(true);
  setCursor(Qt::PointingHandCursor);
  setFocusPolicy(Qt::StrongFocus);
  setFixedSize(44, 24);
  anim_.setDuration(120);
  anim_.setStartValue(0.0);
  anim_.setEndValue(1.0);
  connect(&anim_, &QVariantAnimation::valueChanged, this, [this] { update(); });
}

void SettingsToggle::nextCheckState() {
  QAbstractButton::nextCheckState();
  if (animate_) {
    anim_.setDirection(isChecked() ? QAbstractAnimation::Forward : QAbstractAnimation::Backward);
    anim_.start();
  }
}

void SettingsToggle::setCheckedSilently(bool on) {
  QSignalBlocker b(this);
  setChecked(on);
  anim_.stop();
  anim_.setCurrentTime(on ? anim_.duration() : 0);
  update();
}

void SettingsToggle::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  const qreal t = anim_.state() == QAbstractAnimation::Running ? anim_.currentValue().toReal() : (isChecked() ? 1.0 : 0.0);
  const QColor accent = palette().highlight().color();
  const QColor off(120, 128, 145);
  QColor track(static_cast<int>(off.red() + (accent.red() - off.red()) * t), static_cast<int>(off.green() + (accent.green() - off.green()) * t),
               static_cast<int>(off.blue() + (accent.blue() - off.blue()) * t));
  if (!isEnabled()) track.setAlpha(100);
  p.setPen(Qt::NoPen);
  p.setBrush(track);
  p.drawRoundedRect(rect().adjusted(1, 2, -1, -2), 10, 10);
  p.setBrush(Qt::white);
  const qreal x = 4 + t * (width() - 8 - 16);
  p.drawEllipse(QPointF(x + 8, height() / 2.0), 8, 8);
  if (hasFocus()) {
    p.setPen(QPen(accent, 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(rect().adjusted(0, 1, -1, -2), 11, 11);
  }
}

// ---- SettingsDropdown / SettingsSlider ---------------------------------------------------------

void SettingsDropdown::paintEvent(QPaintEvent* e) {
  QComboBox::paintEvent(e);
  QPainter p(this);  // the style sheet removes the native arrow; draw a chevron so it still looks like a drop-down
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(QPen(palette().color(QPalette::Text), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  const int cx = width() - 16, cy = height() / 2;
  p.drawPolyline(QPolygon({QPoint(cx - 4, cy - 2), QPoint(cx, cy + 2), QPoint(cx + 4, cy - 2)}));
}

void SettingsDropdown::setValueSilently(const QString& value) {
  QSignalBlocker b(this);
  const int i = findData(value);
  if (i >= 0) setCurrentIndex(i);
}

SettingsSlider::SettingsSlider(int min, int max, QString suffix, QWidget* parent) : QWidget(parent), suffix_(std::move(suffix)) {
  auto* l = new QHBoxLayout(this);
  l->setContentsMargins(0, 0, 0, 0);
  slider_ = new QSlider(Qt::Horizontal, this);
  slider_->setRange(min, max);
  slider_->setMinimumWidth(160);
  label_ = new QLabel(this);
  label_->setFixedWidth(56);
  label_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  l->addWidget(slider_);
  l->addWidget(label_);
  label_->setText(QString::number(slider_->value()) + suffix_);
  connect(slider_, &QSlider::valueChanged, this, [this](int v) {
    label_->setText(QString::number(v) + suffix_);
    emit valueChanged(v);
  });
}

void SettingsSlider::setValueSilently(int v) {
  QSignalBlocker b(slider_);
  slider_->setValue(v);
  label_->setText(QString::number(slider_->value()) + suffix_);
}

// ---- SettingsCard ----------------------------------------------------------------------------

SettingsCard::SettingsCard(const QString& title, const QString& description, QWidget* control, QWidget* parent) : QFrame(parent) {
  setObjectName("settingsCard");
  setProperty("hover", false);
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(16, 12, 16, 12);
  outer->setSpacing(8);
  top_ = new QHBoxLayout();
  top_->setSpacing(12);
  auto* text = new QVBoxLayout();
  text->setSpacing(2);
  title_ = new QLabel(title, this);
  title_->setWordWrap(true);
  desc_ = new QLabel(description, this);
  desc_->setObjectName("muted");
  desc_->setWordWrap(true);
  desc_->setVisible(!description.isEmpty());
  text->addWidget(title_);
  text->addWidget(desc_);
  top_->addLayout(text, 1);
  outer->addLayout(top_);
  if (control != nullptr) setControl(control);
}

void SettingsCard::setLogo(const QString& key, int px) {
  const QPixmap pm = appicons::pixmap(key, px, devicePixelRatioF());
  if (pm.isNull()) return;
  auto* l = new QLabel(this);
  l->setPixmap(pm);
  l->setFixedSize(px, px);
  l->setObjectName("appLogo");
  l->setStyleSheet("background: transparent;");
  top_->insertWidget(0, l, 0, Qt::AlignVCenter);
}

void SettingsCard::setControl(QWidget* control) {
  control->setParent(this);
  top_->addWidget(control, 0, Qt::AlignRight | Qt::AlignVCenter);
}

void SettingsCard::setDescription(const QString& text) {
  desc_->setText(text);
  desc_->setVisible(!text.isEmpty());
}

void SettingsCard::addAdvanced(QWidget* w) {
  if (advanced_ == nullptr) {
    advanced_ = new QWidget(this);
    advancedLayout_ = new QVBoxLayout(advanced_);
    advancedLayout_->setContentsMargins(0, 4, 0, 0);
    advancedLayout_->setSpacing(8);
    advanced_->hide();
    qobject_cast<QVBoxLayout*>(layout())->addWidget(advanced_);
    arrow_ = new QPushButton("v", this);
    arrow_->setObjectName("nav");
    arrow_->setFixedWidth(34);
    arrow_->setToolTip("Advanced options");
    top_->addWidget(arrow_, 0, Qt::AlignRight | Qt::AlignVCenter);
    connect(arrow_, &QAbstractButton::clicked, this, [this] { setExpanded(!expanded_); });
  }
  advancedLayout_->addWidget(w);
}

void SettingsCard::setExpanded(bool on) {
  if (advanced_ == nullptr) return;
  expanded_ = on;
  advanced_->setVisible(on);
  arrow_->setText(on ? "^" : "v");
}

void SettingsCard::setHover(bool on) {
  setProperty("hover", on);
  style()->unpolish(this);
  style()->polish(this);
}

void SettingsCard::setHighlighted(bool on) {
  setHover(on);
  if (on) QTimer::singleShot(1500, this, [this] { setHover(false); });
}

// ---- DeviceInformationCard / UsageBar ----------------------------------------------------------

DeviceInformationCard::DeviceInformationCard(const QString& title, QWidget* parent) : QFrame(parent) {
  setObjectName("settingsCard");
  layout_ = new QVBoxLayout(this);
  layout_->setContentsMargins(16, 12, 16, 12);
  layout_->setSpacing(6);
  auto* t = new QLabel(title, this);
  t->setObjectName("sectionTitle");
  layout_->addWidget(t);
}

void DeviceInformationCard::addRow(const QString& key, const QString& value) {
  auto* row = new QHBoxLayout();
  auto* k = new QLabel(key, this);
  k->setObjectName("muted");
  k->setFixedWidth(150);
  auto* v = new QLabel(value, this);
  v->setObjectName("infoValue");
  v->setProperty("infoKey", key);
  v->setWordWrap(true);
  v->setTextInteractionFlags(Qt::TextSelectableByMouse);
  row->addWidget(k);
  row->addWidget(v, 1);
  layout_->addLayout(row);
  ++rows_;
}

QString DeviceInformationCard::valueOf(const QString& key) const {
  for (auto* l : findChildren<QLabel*>("infoValue")) {
    if (l->property("infoKey").toString() == key) return l->text();
  }
  return {};
}

void DeviceInformationCard::setValue(const QString& key, const QString& value) {
  for (auto* l : findChildren<QLabel*>("infoValue")) {
    if (l->property("infoKey").toString() == key) l->setText(value);
  }
}

UsageBar::UsageBar(const QString& name, const QString& caption, int percent, QWidget* parent) : QWidget(parent) {
  auto* l = new QVBoxLayout(this);
  l->setContentsMargins(0, 4, 0, 4);
  l->setSpacing(4);
  auto* head = new QHBoxLayout();
  head->addWidget(new QLabel(name, this));
  head->addStretch(1);
  auto* c = new QLabel(caption, this);
  c->setObjectName("muted");
  head->addWidget(c);
  l->addLayout(head);
  auto* bar = new QProgressBar(this);
  bar->setRange(0, 100);
  bar->setValue(qBound(0, percent, 100));
  bar->setTextVisible(false);
  l->addWidget(bar);
}

// ---- SettingsDialog ---------------------------------------------------------------------------

std::function<bool(const QString&, const QString&)> SettingsDialog::autoAnswer;

bool SettingsDialog::confirm(QWidget* parent, const QString& title, const QString& text, const QString& confirmLabel, bool destructive, int timeoutSeconds) {
  if (autoAnswer) return autoAnswer(title, text);
  QMessageBox box(destructive ? QMessageBox::Warning : QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
  auto* yes = box.addButton(confirmLabel, destructive ? QMessageBox::DestructiveRole : QMessageBox::AcceptRole);
  box.addButton("Cancel", QMessageBox::RejectRole);
  box.setDefaultButton(qobject_cast<QPushButton*>(box.buttons().last()));
  QTimer timer;
  int left = timeoutSeconds;
  if (timeoutSeconds > 0) {
    const QString base = text;
    auto label = [&] { box.setText(base + QString("\n\nReverting automatically in %1 s.").arg(left)); };
    label();
    QObject::connect(&timer, &QTimer::timeout, &box, [&] {
      if (--left <= 0) box.reject();
      else label();
    });
    timer.start(1000);
  }
  box.exec();
  return box.clickedButton() == yes;
}

std::function<bool(const QString&, QString*)> SettingsDialog::autoPassword;

bool SettingsDialog::askPassword(QWidget* parent, const QString& title, const QString& text, QString* password) {
  if (autoPassword) return autoPassword(title, password);
  bool ok = false;
  const QString v = QInputDialog::getText(parent, title, text, QLineEdit::Password, QString(), &ok);
  if (ok && password) *password = v;
  return ok;
}

void SettingsDialog::error(QWidget* parent, const QString& title, const QString& text) {
  if (autoAnswer) {
    autoAnswer(title, text);
    return;
  }
  QMessageBox::critical(parent, title, text);
}

// ---- SettingsPage -------------------------------------------------------------------------------

SettingsPage::SettingsPage(const QString& title, const QString& description, QWidget* parent) : QScrollArea(parent), title_(title) {
  setWidgetResizable(true);
  setFrameShape(QFrame::NoFrame);
  viewport()->setAutoFillBackground(false);
  setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  auto* host = new QWidget();
  host->setObjectName("pageHost");
  host->setAutoFillBackground(false);
  setWidget(host);
  body_ = new QVBoxLayout(host);
  body_->setContentsMargins(32, 24, 32, 32);
  body_->setSpacing(8);
  auto* t = new QLabel(title, host);
  t->setObjectName("pageTitle");
  body_->addWidget(t);
  if (!description.isEmpty()) {
    auto* d = new QLabel(description, host);
    d->setObjectName("muted");
    d->setWordWrap(true);
    body_->addWidget(d);
  }
  body_->addSpacing(8);
  body_->addStretch(1);  // short pages keep their content at the top instead of spreading it out
}

void SettingsPage::addSection(const QString& text) {
  body_->insertSpacing(body_->count() - 1, 8);
  auto* l = new QLabel(text, widget());
  l->setObjectName("sectionTitle");
  body_->insertWidget(body_->count() - 1, l);
}

void SettingsPage::addCard(QWidget* card) {
  body_->insertWidget(body_->count() - 1, card);
}

SettingsCard* SettingsPage::addSetting(const QString& title, const QString& description, QWidget* control) {
  auto* c = new SettingsCard(title, description, control, widget());
  body_->insertWidget(body_->count() - 1, c);
  return c;
}

SettingsCard* SettingsPage::cardTitled(const QString& title) const {
  for (auto* c : widget()->findChildren<SettingsCard*>()) {
    if (c->title() == title) return c;
  }
  return nullptr;
}

}  // namespace screw::settings
