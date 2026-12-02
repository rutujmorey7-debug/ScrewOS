#pragma once

#include <QString>
#include <QWidget>

#include "ai_service.h"
#include "app_registry.h"
#include "screw/ai/conversation.h"

class QComboBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QDoubleSpinBox;
class QTabWidget;
class QTextBrowser;
class QTimer;

namespace screw::shell {

class ShellContext;

/// SCREW AI as an ordinary application window: Chat, Task and Settings tabs, a conversation list,
/// model controls and a statistics line. All state lives in the shared AiService, so closing the
/// window does not unload the model or lose a conversation (replies are saved by the service).
class AiWindow : public QWidget, public ClosableApp {
  Q_OBJECT
 public:
  AiWindow(ShellContext& context, AiService& service);
  ~AiWindow() override;

  bool canClose() override;
  /// Adds a text file to the next message (as data, size-limited). Returns an error text, or empty on success.
  QString attachFile(const QString& path);
  const ai::Conversation& conversation() const noexcept { return conv_; }
  QString transcriptText() const;
  QString statusText() const;
  /// Sends `text` as if typed (smoke test).
  void submit(const QString& text);
  void cancelGeneration();

  static constexpr qint64 kMaxAttachmentBytes = 12 * 1024;

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  void buildUi();
  QWidget* buildChatTab();
  QWidget* buildTaskTab();
  class AgentPanel* agent_ = nullptr;
  QWidget* buildSettingsTab();
  void refreshModels();
  void refreshConversations(const QString& select = {});
  void refreshState();
  void renderTranscript();
  void sendOrStop();
  void newChat();
  void deleteChat();
  void loadChat(const QString& id);
  void onTurnFinished(const ai::Conversation& c, bool ok, const QString& summary);
  void addActivity(const QString& line);
  QString currentModelPath() const;
  const ai::ModelSpec* currentCatalogSpec() const;

  struct Attachment {
    QString name;
    QString text;
  };
  ShellContext& ctx_;
  AiService& svc_;
  ai::Conversation conv_;
  std::vector<ai::ModelSpec> catalog_;
  QString catalogError_;
  QString pendingUser_;
  QString streaming_;
  QString lastSummary_;
  QString loadedDescription_;
  bool dirty_ = false;
  bool turnActive_ = false;
  std::vector<Attachment> attachments_;

  QTabWidget* tabs_ = nullptr;
  QComboBox* modelBox_ = nullptr;
  QPushButton* loadBtn_ = nullptr;
  QPushButton* unloadBtn_ = nullptr;
  QPushButton* ggufBtn_ = nullptr;
  QPushButton* downloadBtn_ = nullptr;
  QProgressBar* progress_ = nullptr;
  QLabel* modelStatus_ = nullptr;
  QListWidget* chatList_ = nullptr;
  QPushButton* newBtn_ = nullptr;
  QPushButton* delBtn_ = nullptr;
  QTextBrowser* transcript_ = nullptr;
  QLabel* attachLabel_ = nullptr;
  QPlainTextEdit* input_ = nullptr;
  QPushButton* sendBtn_ = nullptr;
  QPushButton* stopBtn_ = nullptr;
  QPushButton* attachBtn_ = nullptr;
  QLabel* statusLine_ = nullptr;
  QListWidget* activity_ = nullptr;
  QSpinBox* ctxSpin_ = nullptr;
  QSpinBox* threadSpin_ = nullptr;
  QSpinBox* maxTokSpin_ = nullptr;
  QDoubleSpinBox* tempSpin_ = nullptr;
  QPlainTextEdit* systemEdit_ = nullptr;
  QTimer* renderTimer_ = nullptr;
};

QWidget* createAiWindow(ShellContext& ctx);
/// Test hooks.
void aiWindowSubmitForTest(QWidget* w, const QString& text);
QString aiWindowTranscriptForTest(QWidget* w);
QString aiWindowStatusForTest(QWidget* w);
QString aiWindowAttachForTest(QWidget* w, const QString& path);
void aiWindowCancelForTest(QWidget* w);
std::size_t aiWindowMessageCountForTest(QWidget* w);

}  // namespace screw::shell
