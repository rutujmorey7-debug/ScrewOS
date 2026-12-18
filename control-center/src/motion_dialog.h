#pragma once

#include <QDialog>

#include <string>

#include "screw/core/config.h"
#include "screw/motion/motion_settings.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;

namespace screw::controlcenter {

class MotionPreview;

/// Animation settings: edits screw::motion::MotionSettings, shows a live preview driven by the
/// same engine the shell will use, and saves to the user's configuration file on Apply/OK.
class MotionDialog : public QDialog {
  Q_OBJECT
 public:
  /// `configPath` empty = changes apply to the preview only and cannot be saved (Apply disabled).
  MotionDialog(const screw::core::Config& config, std::string configPath, QWidget* parent = nullptr);

  screw::motion::MotionSettings settings() const;
  /// Applies `s` to the controls (also used by tests).
  void setSettings(const screw::motion::MotionSettings& s);
  /// Writes the settings into the configuration file, merging with other keys. Returns an empty
  /// string on success or an error message.
  QString save();

 private:
  void settingsChanged();

  screw::core::Config config_;
  std::string configPath_;
  QCheckBox* enabled_;
  QDoubleSpinBox* speed_;
  QCheckBox* reduced_;
  QComboBox* style_;
  QCheckBox* windows_;
  QCheckBox* dockMagnify_;
  QCheckBox* dockBounce_;
  QCheckBox* dockHide_;
  MotionPreview* preview_;
};

}  // namespace screw::controlcenter
