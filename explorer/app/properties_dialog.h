#pragma once

#include <QDialog>
#include <QStringList>
#include <atomic>
#include <memory>

#include "explorer_theme.h"

class QCheckBox;
class QLabel;
class QPushButton;

namespace screw::explorer_app {

/// Properties of one or more files/folders: General (type, location, size - folder sizes are measured in the background -, dates),
/// Details (all facts) and Security (the real permission bits, editable by the owner; applied with chmod).
class PropertiesDialog : public QDialog {
  Q_OBJECT
 public:
  PropertiesDialog(const QStringList& paths, const ExplorerTheme& theme, QWidget* parent = nullptr);
  ~PropertiesDialog() override;
  /// Test hooks.
  QString sizeText() const;
  bool permissionEditable() const { return editable_; }
  void setPermissionBit(int bit, bool on);  ///< bit 0..8 in rwxrwxrwx order
  bool applyPermissions(QString* error = nullptr);
  unsigned permissionBits() const;
  bool waitForSize(int timeoutMs);

 private:
  QStringList paths_;
  QLabel* size_ = nullptr;
  QLabel* contains_ = nullptr;
  QCheckBox* bits_[9] = {};
  QLabel* permNote_ = nullptr;
  QPushButton* apply_ = nullptr;
  bool editable_ = false;
  bool sizeDone_ = false;
  unsigned original_ = 0;
  std::shared_ptr<std::atomic<bool>> cancel_;
};

}  // namespace screw::explorer_app
