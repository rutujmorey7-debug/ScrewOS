#pragma once

#include <QFrame>
#include <QString>
#include <QStringList>

#include "screw/ai/conversation.h"
#include "ai_service.h"

class QComboBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QDoubleSpinBox;
class QTextBrowser;
class QTimer;
class QToolButton;

namespace screw::shell {

class ShellContext;

/// The SCREW AI side panel: conversations, streaming chat with code blocks, file attachments, model
/// loading/download, AI settings and a history of what the AI machinery actually did. It sits on the
/// left or right edge of the desktop and can be resized by dragging its inner edge.
class AiPanel : public QFrame {
  Q_OBJECT
 public:
  enum class Side { Left, Right };

  AiPanel(ShellContext& context, AiService& service, QWidget* parent = nullptr);

  int panelWidth() const noexcept { return width_; }
  void setPanelWidth(int w);
  Side side() const noexcept { return side_; }
  void setSide(Side s);

  /// Adds a text file to the next message (as data, size-limited). Returns an error text, or empty on success.
  QString attachFile(const QString& path);
  const ai::Conversation& conversation() const noexcept { return conv_; }
  /// Plain-text view of the transcript (for tests and "copy conversation").
  QString transcriptText() const;
  QString statusText() const;
  void focusInput();
  /// Sends `text` as if typed (used by the smoke test and for "ask AI" integrations).
  void submit(const QString& text);

  static constexpr int kMinWidth = 300;
  static constexpr int kMaxWidth = 720;
  static constexpr qint64 kMaxAttachmentBytes = 12 * 1024;

 signals:
  void closeRequested();
  void layoutPreferenceChanged();  ///< Width or side changed: the shell must re-lay out.

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override;
  void resizeEvent(QResizeEvent*) override;

 private:
  void buildUi();
  void restyle();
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
  void positionGrip();
  QString currentModelPath() const;
  const ai::ModelSpec* currentCatalogSpec() const;

  ShellContext& ctx_;
  AiService& svc_;
  ai::Conversation conv_;
  std::vector<ai::ModelSpec> catalog_;
  QString catalogError_;
  QString pendingUser_;       // shown while the reply streams
  QString streaming_;         // reply text so far
  QString lastSummary_;
  QString loadedDescription_;
  bool dirty_ = false;
  bool turnActive_ = false;
  struct Attachment {
    QString name;
    QString text;
  };
  std::vector<Attachment> attachments_;
  int width_ = 380;
  Side side_ = Side::Right;
  bool dragging_ = false;

  QWidget* grip_ = nullptr;
  QToolButton* chatMode_ = nullptr;
  QToolButton* taskMode_ = nullptr;
  QToolButton* dockBtn_ = nullptr;
  QToolButton* closeBtn_ = nullptr;
  QComboBox* chats_ = nullptr;
  QComboBox* modelBox_ = nullptr;
  QPushButton* loadBtn_ = nullptr;
  QPushButton* downloadBtn_ = nullptr;
  QPushButton* openModelBtn_ = nullptr;
  QProgressBar* progress_ = nullptr;
  QLabel* modelStatus_ = nullptr;
  QTextBrowser* transcript_ = nullptr;
  QLabel* attachLabel_ = nullptr;
  QPlainTextEdit* input_ = nullptr;
  QPushButton* sendBtn_ = nullptr;
  QPushButton* attachBtn_ = nullptr;
  QLabel* statusLine_ = nullptr;
  QToolButton* activityToggle_ = nullptr;
  QListWidget* activity_ = nullptr;
  QToolButton* settingsToggle_ = nullptr;
  QWidget* settingsBox_ = nullptr;
  QSpinBox* ctxSpin_ = nullptr;
  QSpinBox* threadSpin_ = nullptr;
  QSpinBox* maxTokSpin_ = nullptr;
  QDoubleSpinBox* tempSpin_ = nullptr;
  QPlainTextEdit* systemEdit_ = nullptr;
  QTimer* renderTimer_ = nullptr;
};

}  // namespace screw::shell
