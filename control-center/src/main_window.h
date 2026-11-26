#pragma once

#include <QWidget>

#include <string>

#include "screw/core/config.h"

class QGridLayout;
class QLabel;
class QProgressBar;
class QTimer;

namespace screw::controlcenter {

/// SCREW Control Center 0.1.0 main window.
///
/// This release contains only the "System" overview page. It shows live data
/// read from the running operating system through SCREW Core (no placeholder
/// values: anything the OS cannot report is shown as "unavailable").
/// Settings pages (appearance, display, network, ...) arrive in Phase 7.
class MainWindow : public QWidget {
  Q_OBJECT

 public:
  /// `configPath` is where animation settings are saved (empty disables saving).
  explicit MainWindow(const screw::core::Config& config, std::string configPath = {}, QWidget* parent = nullptr);

  /// Re-reads system information and updates every label. Called every 2 s.
  void refresh();

 private:
  screw::core::Config config_;
  std::string configPath_;
  QLabel* addCard(QGridLayout* grid, int row, int column, const QString& title);

  QLabel* hostValue_ = nullptr;
  QLabel* osValue_ = nullptr;
  QLabel* kernelValue_ = nullptr;
  QLabel* cpuValue_ = nullptr;
  QLabel* memoryValue_ = nullptr;
  QLabel* uptimeValue_ = nullptr;
  QProgressBar* memoryBar_ = nullptr;
  QLabel* notesLabel_ = nullptr;
  QTimer* timer_ = nullptr;
};

}  // namespace screw::controlcenter
