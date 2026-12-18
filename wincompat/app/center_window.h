#pragma once
#include <QWidget>
#include "win_core.h"

class QTabWidget;
class QListWidget;
class QTableWidget;
class QPlainTextEdit;
class QLabel;
class QComboBox;
class QCheckBox;
class QSpinBox;
class QLineEdit;
class QProgressBar;
class QPushButton;
namespace screw::settings { class AdminClient; }

namespace screw::wincompat::ui {

/// The Windows Compatibility Center: runtime status, prefixes and their settings, installed Windows applications, run history and logs.
class CenterWindow : public QWidget {
  Q_OBJECT
 public:
  CenterWindow();

 private:
  QWidget* buildOverview();
  QWidget* buildPrefixes();
  QWidget* buildApps();
  QWidget* buildHistory();
  void refreshAll();
  void refreshOverview();
  void refreshPrefixList();
  void showPrefix();
  void refreshApps();
  void refreshHistory();
  QString current() const;
  void busy(bool on, const QString& text = {});
  void done(bool ok, const QString& msg);
  void adminRun(const QString& op, const QString& id, const QString& confirmText);
  void launchIn(const QString& prefix, const QStringList& args, const QString& target, const QString& label, const QString& program = {});

  PrefixStore store_;
  Runtime rt_;
  QTabWidget* tabs_ = nullptr;
  QLabel* status_ = nullptr;
  QProgressBar* bar_ = nullptr;
  QLabel* overview_ = nullptr;
  QWidget* overviewButtons_ = nullptr;
  QListWidget* prefixList_ = nullptr;
  QWidget* prefixDetail_ = nullptr;
  QLabel* prefixInfo_ = nullptr;
  QComboBox* winVer_ = nullptr;
  QCheckBox* vdesk_ = nullptr;
  QLineEdit* vdeskSize_ = nullptr;
  QSpinBox* dpi_ = nullptr;
  QComboBox* renderer_ = nullptr;
  QComboBox* audio_ = nullptr;
  QCheckBox* zdrive_ = nullptr;
  QComboBox* deps_ = nullptr;
  QPushButton* depsBtn_ = nullptr;
  QTableWidget* apps_ = nullptr;
  QTableWidget* history_ = nullptr;
  QPlainTextEdit* logView_ = nullptr;
  QPlainTextEdit* adminLog_ = nullptr;
  settings::AdminClient* admin_ = nullptr;
  bool busy_ = false;
};

}  // namespace screw::wincompat::ui
