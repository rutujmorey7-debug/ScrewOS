#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <thread>
#include <vector>

#include "screw/ai/conversation.h"
#include "screw/ai/engine.h"
#include "screw/ai/model_manager.h"

namespace screw::shell {

class ThemeManager;

/// Owns the inference engine, the model files and the saved conversations for the desktop.
/// Loading, downloading and generating run on one worker thread at a time, so the UI never blocks;
/// results come back as queued signals. Everything the user sees (state, speed, errors) is what the
/// engine really reported.
class AiService : public QObject {
  Q_OBJECT
 public:
  enum class State { NoBackend, Unloaded, Loading, Ready, Generating, Downloading };
  Q_ENUM(State)

  explicit AiService(ThemeManager& themes, QObject* parent = nullptr);
  ~AiService() override;

  State state() const noexcept { return state_; }
  bool backendAvailable() const noexcept;
  bool busy() const noexcept { return state_ == State::Loading || state_ == State::Generating || state_ == State::Downloading; }

  ai::ConversationStore& conversations() { return store_; }
  const ai::ModelManager& models() const { return models_; }
  /// Model catalogue (~/.config/screw/ai/models.json); empty with `*error` set when it is missing or invalid.
  std::vector<ai::ModelSpec> catalog(QString* error) const;
  /// .gguf files found in the model directory.
  QStringList installedModelFiles() const;
  QString loadedModelPath() const { return loadedPath_; }
  ai::ModelDetails details() const { return details_; }

  // Persisted settings (keys ai.*).
  int contextSize() const;
  int threads() const;
  int maxTokens() const;
  double temperature() const;
  QString systemPrompt() const;
  QString lastModel() const;
  bool setContextSize(int tokens);
  bool setThreads(int n);
  bool setMaxTokens(int n);
  bool setTemperature(double t);
  bool setSystemPrompt(const QString& text);
  static QString defaultSystemPrompt();

  void loadModel(const QString& path);
  void unloadModel();
  void downloadModel(const ai::ModelSpec& spec);
  /// Runs one chat turn on a copy of `conversation`. Streams `piece`, then emits `turnFinished`.
  void send(const ai::Conversation& conversation, const QString& userText);
  /// Stops whatever is running (generation, download); loading cannot be interrupted midway.
  void cancel();

 signals:
  void stateChanged(screw::shell::AiService::State state);
  void activity(const QString& line);  ///< One line for the activity history.
  void piece(const QString& text);
  void turnFinished(const screw::ai::Conversation& conversation, bool ok, const QString& summary);
  void modelLoaded(const QString& description);
  void downloadProgress(quint64 done, quint64 total);
  void downloadFinished(bool ok, const QString& message);
  void failed(const QString& message);

 private:
  void setState(State s);
  void join();
  template <class F>
  void post(F&& f);

  ThemeManager& themes_;
  ai::ModelManager models_;
  ai::ConversationStore store_;
  std::unique_ptr<ai::InferenceEngine> engine_;
  std::thread worker_;
  std::atomic<bool> cancel_{false};
  State state_ = State::Unloaded;
  QString loadedPath_;
  ai::ModelDetails details_;
};

}  // namespace screw::shell
Q_DECLARE_METATYPE(screw::ai::Conversation)
