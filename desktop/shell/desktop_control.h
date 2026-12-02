#pragma once

#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <vector>

namespace screw::shell {

class AiCursor;

struct DeskApp {
  QString id, name;
};
struct DeskWindow {
  quint32 id = 0;
  QString appId, title, state;
};

/// What the shell offers the AI. Deliberately tiny: this is the whole surface the AI can reach on the desktop.
class DesktopHost {
 public:
  virtual ~DesktopHost() = default;
  virtual std::vector<DeskApp> apps() const = 0;
  virtual std::vector<DeskWindow> windows() const = 0;
  virtual quint32 openApp(const QString& appId, const QString& argument) = 0;  ///< 0 on failure.
  virtual bool focusWindow(quint32 id) = 0;
  virtual bool closeWindow(quint32 id) = 0;  ///< May be refused by the app (unsaved work).
  virtual QWidget* contentOf(quint32 id) = 0;
};

/// The controlled interface through which the AI operates SCREW OS windows (the daemon has already authorized and
/// audited the call; this is the second, local check). It never synthesizes raw mouse or keyboard events: it can
///   - list apps and windows,
///   - open an app (an optional folder argument only for the file explorer, and only an existing directory),
///   - focus or close a window,
///   - click a push button / check box whose text matches EXACTLY, only in Notepad and Calculator,
///   - insert text into the Notepad editor (at most 4096 characters, no control characters).
/// Terminal, Task Manager, Explorer, Settings and every other app cannot be clicked or typed into, so the AI cannot
/// reach a shell, kill processes or change files except through the audited ToolHost tools. The user can pause or
/// stop it at any time; while paused or stopped every action is refused.
class DesktopControl : public QObject {
  Q_OBJECT
 public:
  enum class State { Idle, Running, Paused, Stopped };
  struct Outcome {
    bool ok = false;
    QString text;
  };

  explicit DesktopControl(DesktopHost& host, QObject* parent = nullptr) : QObject(parent), host_(host) {}
  void setCursor(AiCursor* c) { cursor_ = c; }

  State state() const noexcept { return state_; }
  /// A chat request that may use the desktop starts / ends. Actions outside a request are refused.
  void beginRequest();
  void endRequest();
  void pause();
  void resume();
  void stop();

  Outcome perform(const QString& tool, const QMap<QString, QString>& args);
  const QStringList& actionLog() const noexcept { return log_; }
  /// For confirmation dialogs: "title (app)" of a window, or empty if unknown.
  QString describeWindow(quint32 id) const;

  static constexpr int kMaxTypeChars = 4096;
  static bool controllableApp(const QString& appId);

 signals:
  void stateChanged(State s);
  void actionLogged(const QString& line);

 private:
  Outcome refuse(const QString& tool, const QString& why);
  Outcome done(const QString& tool, const QString& what, const QString& text);
  bool parseWindow(const QMap<QString, QString>& args, quint32* id) const;
  void setState(State s);

  DesktopHost& host_;
  AiCursor* cursor_ = nullptr;
  State state_ = State::Idle;
  QStringList log_;
};

}  // namespace screw::shell
