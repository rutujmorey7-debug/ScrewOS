#pragma once

#include <QAbstractButton>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QScrollArea>
#include <QSlider>
#include <QVariantAnimation>
#include <functional>

class QVBoxLayout;
class QHBoxLayout;
class QProgressBar;

namespace screw::settings {

/// An on/off switch with a short slide animation (instant when `animate` is false). Emits QAbstractButton::toggled.
class SettingsToggle : public QAbstractButton {
  Q_OBJECT
 public:
  explicit SettingsToggle(QWidget* parent = nullptr, bool animate = true);
  QSize sizeHint() const override { return {44, 24}; }
  void setCheckedSilently(bool on);  ///< Updates the switch without emitting toggled.

 protected:
  void paintEvent(QPaintEvent*) override;
  void nextCheckState() override;

 private:
  QVariantAnimation anim_;
  bool animate_;
};

/// A drop-down list of (label, value) choices.
class SettingsDropdown : public QComboBox {
  Q_OBJECT
 public:
  explicit SettingsDropdown(QWidget* parent = nullptr) : QComboBox(parent) {}
  void addChoice(const QString& label, const QString& value) { addItem(label, value); }
  QString value() const { return currentData().toString(); }

 protected:
  void paintEvent(QPaintEvent*) override;

 public:
  void setValueSilently(const QString& value);  ///< Selects the choice with this value without emitting.
};

/// A slider with a value label on its right ("45 %").
class SettingsSlider : public QWidget {
  Q_OBJECT
 public:
  SettingsSlider(int min, int max, QString suffix = {}, QWidget* parent = nullptr);
  QSlider* slider() const noexcept { return slider_; }
  int value() const { return slider_->value(); }
  void setValueSilently(int v);

 signals:
  void valueChanged(int value);

 private:
  QSlider* slider_;
  QLabel* label_;
  QString suffix_;
};

/// One setting row: title and description on the left, a control on the right. Rounded, highlights on hover.
/// A card can hold an expandable "Advanced" area (`addAdvanced`).
class SettingsCard : public QFrame {
  Q_OBJECT
 public:
  explicit SettingsCard(const QString& title, const QString& description = {}, QWidget* control = nullptr, QWidget* parent = nullptr);
  void setControl(QWidget* control);
  void setDescription(const QString& text);
  /// Shows the bundled SCREW OS logo (or a desktop-entry Icon= name) left of the title; no-op when no logo ships for the key.
  void setLogo(const QString& key, int px = 32);
  QString title() const { return title_->text(); }
  /// Adds a widget to the collapsible area and shows the expand arrow.
  void addAdvanced(QWidget* w);
  bool expanded() const noexcept { return expanded_; }
  void setExpanded(bool on);
  void setHighlighted(bool on);  ///< Brief emphasis, used when arriving from search.

 protected:
  void enterEvent(QEnterEvent*) override { setHover(true); }
  void leaveEvent(QEvent*) override { setHover(false); }

 private:
  void setHover(bool on);
  QLabel* title_;
  QLabel* desc_;
  QHBoxLayout* top_;
  QVBoxLayout* advancedLayout_ = nullptr;
  QWidget* advanced_ = nullptr;
  QAbstractButton* arrow_ = nullptr;
  bool expanded_ = false;
};

/// Read-only key/value rows (hardware and system information). Values come from the system, never from fixed text.
class DeviceInformationCard : public QFrame {
  Q_OBJECT
 public:
  explicit DeviceInformationCard(const QString& title, QWidget* parent = nullptr);
  void addRow(const QString& key, const QString& value);
  QString valueOf(const QString& key) const;
  int rowCount() const noexcept { return rows_; }
  void setValue(const QString& key, const QString& value);

 private:
  QVBoxLayout* layout_;
  int rows_ = 0;
};

/// A usage bar with caption ("120 GB used of 500 GB").
class UsageBar : public QWidget {
  Q_OBJECT
 public:
  UsageBar(const QString& name, const QString& caption, int percent, QWidget* parent = nullptr);
};

/// Confirmation before destructive operations. Tests can install an automatic answer.
class SettingsDialog {
 public:
  static bool confirm(QWidget* parent, const QString& title, const QString& text, const QString& confirmLabel = "Continue", bool destructive = false, int timeoutSeconds = 0);
  ///< With `timeoutSeconds` > 0 the dialog answers "no" by itself (used where keeping a bad change could lock the user out).
  static void error(QWidget* parent, const QString& title, const QString& text);
  static std::function<bool(const QString& title, const QString& text)> autoAnswer;  ///< Tests only.
  /// Asks for a secret (Wi-Fi password). Returns false when cancelled. Tests install `autoPassword`.
  static bool askPassword(QWidget* parent, const QString& title, const QString& text, QString* password);
  static std::function<bool(const QString& title, QString* password)> autoPassword;  ///< Tests only.
};

/// A scrollable page: title, description, then sections and cards.
class SettingsPage : public QScrollArea {
  Q_OBJECT
 public:
  SettingsPage(const QString& title, const QString& description, QWidget* parent = nullptr);
  void addSection(const QString& text);
  void addCard(QWidget* card);
  SettingsCard* addSetting(const QString& title, const QString& description, QWidget* control = nullptr);
  QVBoxLayout* body() const noexcept { return body_; }
  SettingsCard* cardTitled(const QString& title) const;  ///< For search arrival.
  virtual void refresh() {}                              ///< Re-reads system state; called when the page is shown.
  QString pageTitle() const { return title_; }

 private:
  QString title_;
  QVBoxLayout* body_;
};

}  // namespace screw::settings
