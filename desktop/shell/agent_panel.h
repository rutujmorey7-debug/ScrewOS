#pragma once

#include <QDialog>
#include <QPointer>
#include <QVariantMap>
#include <QWidget>

#include "aid_connection.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTextBrowser;

namespace screw::shell {

class DesktopControl;

/// "Do you allow this?" for one tool call. Shows the tool, why the question is being asked, every argument and what
/// will be affected. Closing the dialog (Esc) denies.
class ConfirmDialog : public QDialog {
  Q_OBJECT
 public:
  enum class Answer { Pending, Approve, Deny, CancelRequest };
  ConfirmDialog(const QString& tool, const QString& why, const QVariantMap& args, const QStringList& argv, const QString& affected,
                bool desktopTool, QWidget* parent);
  Answer answer() const noexcept { return answer_; }
  bool approveAllDesktop() const;
  QString detailsText() const;
  void approve() { choose(Answer::Approve); }
  void deny() { choose(Answer::Deny); }
  void cancelRequest() { choose(Answer::CancelRequest); }

 signals:
  void answered(ConfirmDialog::Answer a);

 protected:
  void closeEvent(QCloseEvent*) override;

 private:
  void choose(Answer a);
  Answer answer_ = Answer::Pending;
  QCheckBox* all_ = nullptr;
  QPlainTextEdit* details_ = nullptr;
};

/// The "Task" tab of SCREW AI: a client of the screw-aid service. It never runs tools itself and never decides
/// permissions; it shows what the service reports, asks the user when the service asks, and performs desktop actions
/// only through DesktopControl.
class AgentPanel : public QWidget {
  Q_OBJECT
 public:
  explicit AgentPanel(DesktopControl* control, QWidget* parent = nullptr);
  ~AgentPanel() override;

  AidConnection& connection() noexcept { return conn_; }
  void reconnect();
  void submit(const QString& text);
  QString logText() const;
  QString statusText() const;
  ConfirmDialog* pendingConfirm() const { return confirm_ && confirm_->answer() == ConfirmDialog::Answer::Pending ? confirm_.data() : nullptr; }
  void setSocketPath(const QString& p) { socketPath_ = p; }
  void setDesktopEnabled(bool on);
  /// The mode the user wants; the service may lower it to its configured maximum.
  void setWantedMode(const QString& m);
  /// Test/automation hooks for the session controls.
  void newSession();
  void clearSession();

 protected:
  bool eventFilter(QObject* o, QEvent* e) override;

 private:
  void buildUi();
  void appendLine(const QString& html);
  void setBusy(bool busy);
  void onConfirmRequested(qint64 id, const QString& tool, const QString& why, const QVariantMap& args, const QStringList& argv);
  void onDesktopRequested(qint64 id, const QString& tool, const QVariantMap& args);
  void onRpc(const QString& op, const QString& json);
  void showHistory();
  void refreshState();

  DesktopControl* control_;
  AidConnection conn_;
  QString socketPath_;
  QString wantedMode_ = "read-only";
  bool approveAllDesktop_ = false;
  QPointer<ConfirmDialog> confirm_;
  QPointer<QDialog> history_;

  QLabel* status_ = nullptr;
  QPushButton* reconnect_ = nullptr;
  QComboBox* mode_ = nullptr;
  QCheckBox* desktop_ = nullptr;
  QPushButton* pause_ = nullptr;
  QPushButton* stopDesktop_ = nullptr;
  QTextBrowser* log_ = nullptr;
  QPlainTextEdit* input_ = nullptr;
  QPushButton* send_ = nullptr;
  QPushButton* cancel_ = nullptr;
  QPushButton* new_ = nullptr;
  QPushButton* clear_ = nullptr;
  QPushButton* history_btn_ = nullptr;
};

}  // namespace screw::shell
