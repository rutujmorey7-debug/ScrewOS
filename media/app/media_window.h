#pragma once
#include <QJsonObject>
#include <QLocalServer>
#include <QWidget>

#include <functional>
#include <memory>

#include "env.h"

class QLabel;
class QListWidget;
class QStackedWidget;
class QTimer;

namespace screw::media_ui {

class PlaybackBar;
class NowPlayingPage;
class HomePage;
class MusicPage;
class VideosPage;
class PlaylistsPage;
class SettingsPage;
class VideoView;

/// SCREW Media Player. Hosted by the desktop shell (org.screwos.mediaplayer) or run standalone by `screw-media`.
class MediaWindow : public QWidget {
  Q_OBJECT
 public:
  /// `libraryFile` defaults to ~/.local/share/screw/media/library.json.
  explicit MediaWindow(const QString& libraryFile = QString(), QWidget* parent = nullptr);
  ~MediaWindow() override;

  void setSystemDark(bool dark);
  /// How "now playing" and errors reach the desktop when the window is in the background (shell notification or D-Bus).
  void setNotifier(std::function<void(const QString& title, const QString& body)> n) { notifier_ = std::move(n); }
  /// Opens files and/or folders: plays them (folders are expanded). Reports files it cannot use.
  void openPaths(const QStringList& paths);
  void handleCommand(const QJsonObject& cmd);
  /// Starts the single-instance control socket (used for xdg-open hand-over and media-key commands).
  bool listenForCommands();

  Player* player() { return player_; }
  media::Library* library() { return lib_; }
  Env& env() { return env_; }
  void showPage(const QString& id);
  QString currentPage() const { return current_; }
  Page* page(const QString& id) const { return pages_.value(id); }
  bool isFullscreenVideo() const { return fsHost_ != nullptr; }
  bool isMini() const { return mini_ != nullptr; }
  void enterFullscreen();
  void exitFullscreen();
  void toggleMini();
  VideoView* videoView() const;
  PlaybackBar* bar() const { return bar_; }

 protected:
  void closeEvent(QCloseEvent* e) override;
  void resizeEvent(QResizeEvent* e) override;
  bool eventFilter(QObject* o, QEvent* e) override;

 private:
  std::unique_ptr<media::Library> libOwner_;
  media::Library* lib_;
  Player* player_;
  Thumbnailer* thumbs_;
  Env env_;
  bool systemDark_ = false;
  std::function<void(const QString&, const QString&)> notifier_;
  QListWidget* nav_;
  QStackedWidget* stack_;
  QLabel* toast_;
  QTimer *toastTimer_, *hideTimer_;
  QWidget* right_;
  PlaybackBar* bar_;
  NowPlayingPage* now_;
  QMap<QString, Page*> pages_;
  QStringList navIds_;
  QString current_, prev_;
  QWidget *fsHost_ = nullptr, *mini_ = nullptr;
  QLocalServer server_;
  void build();
  void applyTheme();
  void go(const QString& id);
  void toast(const QString& msg, bool error);
  void installShortcuts(QWidget* target);
  void chooseSubtitle();
  void notify(const QString& title, const QString& body);
  void addFilesDialog();
  void addFolderDialog();
  void openFilesDialog();
  void closeFullscreenHost();
  void showBarTemporarily();
};

/// Sends a command to an already running player. Returns false if none is listening.
bool sendToRunningPlayer(const QJsonObject& cmd);

}  // namespace screw::media_ui
