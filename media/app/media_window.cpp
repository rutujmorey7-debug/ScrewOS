#include "media_window.h"

#include <QCloseEvent>
#include <QDirIterator>
#include <QFileInfo>
#include <QStandardPaths>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidget>
#include <QLocalSocket>
#include <QAudioDevice>
#include <QMediaDevices>
#include <QMouseEvent>
#include <QPushButton>
#include <QShortcut>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <unistd.h>

#include "now_playing.h"
#include "pages.h"
#include "playback_bar.h"

namespace screw::media_ui {

using media::Kind;
using media::Repeat;

namespace {
QString serverName() { return QString("screw-media-%1").arg(static_cast<qulonglong>(::getuid())); }

QString mediaFilter() {
  QStringList g;
  for (const QString& e : media::audioExtensions() + media::videoExtensions()) g << "*." + e;
  return "Media files (" + g.join(' ') + ");;All files (*)";
}
}  // namespace

bool sendToRunningPlayer(const QJsonObject& cmd) {
  QLocalSocket s;
  s.connectToServer(serverName());
  if (!s.waitForConnected(400)) return false;
  s.write(QJsonDocument(cmd).toJson(QJsonDocument::Compact) + "\n");
  s.flush();
  s.waitForBytesWritten(800);
  s.disconnectFromServer();
  return true;
}

MediaWindow::MediaWindow(const QString& libraryFile, QWidget* parent) : QWidget(parent) {
  setObjectName("mediaRoot");
  setWindowTitle("SCREW Media Player");
  setAttribute(Qt::WA_StyledBackground, true);
  libOwner_ = std::make_unique<media::Library>(libraryFile.isEmpty() ? media::Library::defaultFile() : libraryFile);
  lib_ = libOwner_.get();
  QString err;
  const bool loaded = lib_->load(&err);
  player_ = new Player(lib_, this);
  thumbs_ = new Thumbnailer(this);
  env_.lib = lib_;
  env_.player = player_;
  env_.thumbs = thumbs_;
  env_.toast = [this](const QString& m, bool e) { toast(m, e); };
  env_.addFiles = [this] { addFilesDialog(); };
  env_.addFolder = [this] { addFolderDialog(); };
  env_.openFiles = [this] { openFilesDialog(); };
  env_.showPage = [this](const QString& id) { showPage(id); };
  build();
  const QByteArray dev = lib_->setting("audioDevice", QString()).toString().toUtf8();
  if (!dev.isEmpty())
    for (const QAudioDevice& d : QMediaDevices::audioOutputs())
      if (d.id() == dev) player_->setAudioDevice(d);
  if (!loaded && !err.isEmpty()) QTimer::singleShot(300, this, [this, err] { toast(err, true); });
  // Pick up files added to or removed from the watched folders since the last run (never touches the files).
  if (!lib_->roots().isEmpty()) QTimer::singleShot(400, this, [this] { lib_->rescan(); });

  connect(player_, &Player::errorMessage, this, [this](const QString& m) {
    toast(m, true);
    if (!isActiveWindow()) notify("Playback problem", m);
  });
  connect(player_, &Player::resumed, this, [this](qint64 ms) { toast("Resumed from " + media::formatTime(ms) + ".", false); });
  connect(player_, &Player::trackStarted, this, [this](const media::MediaItem& it) {
    setWindowTitle(it.title + " - SCREW Media Player");
    if (!isActiveWindow() && lib_->setting("notify", true).toBool()) notify("Now playing", it.artist.isEmpty() ? it.title : it.title + " - " + it.artist);
  });
  connect(player_, &Player::itemChanged, this, [this] {
    if (player_->isVideo()) showPage("now");
    else if (current_ == "now" && !player_->hasMedia()) showPage(prev_.isEmpty() ? "home" : prev_);
  });
  connect(lib_, &media::Library::scanFinished, this, [this](int added, int removed) {
    toast(added + removed == 0 ? "Library is up to date." : QString("Library updated: %1 added, %2 removed.").arg(added).arg(removed), false);
  });
}

MediaWindow::~MediaWindow() {
  closeFullscreenHost();
  delete mini_;
  mini_ = nullptr;
  player_->savePositionNow();
  lib_->save();
}

VideoView* MediaWindow::videoView() const { return now_->videoView(); }

void MediaWindow::build() {
  auto* root = new QHBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);
  nav_ = new QListWidget;
  nav_->setObjectName("nav");
  nav_->setFixedWidth(200);
  nav_->setFocusPolicy(Qt::NoFocus);
  root->addWidget(nav_);

  right_ = new QWidget;
  auto* rl = new QVBoxLayout(right_);
  rl->setContentsMargins(0, 0, 0, 0);
  rl->setSpacing(0);
  stack_ = new QStackedWidget;
  rl->addWidget(stack_, 1);
  bar_ = new PlaybackBar(env_);
  rl->addWidget(bar_);
  root->addWidget(right_, 1);

  auto add = [this](const QString& id, Page* p) {
    pages_[id] = p;
    stack_->addWidget(p);
  };
  add("home", new HomePage(env_));
  add("music", new MusicPage(env_));
  add("videos", new VideosPage(env_));
  add("playlists", new PlaylistsPage(env_));
  add("settings", new SettingsPage(env_, [this] { applyTheme(); }));
  now_ = new NowPlayingPage(env_);
  add("now", now_);

  const struct { const char* id; const char* label; Glyph g; } items[] = {{"home", "Home", Glyph::Home}, {"music", "Music", Glyph::Note}, {"videos", "Videos", Glyph::Film}, {"playlists", "Playlists", Glyph::Playlist}, {"settings", "Settings", Glyph::Gear}};
  for (const auto& i : items) {
    nav_->addItem(i.label);
    navIds_ << i.id;
  }
  connect(nav_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row >= 0 && row < navIds_.size() && navIds_[row] != current_) go(navIds_[row]);
  });
  connect(bar_, &PlaybackBar::openNowPlaying, this, [this] { current_ == "now" ? go(prev_.isEmpty() ? "home" : prev_) : go("now"); });
  connect(bar_, &PlaybackBar::toggleQueue, this, [this] {
    if (current_ != "now") go("now");
    now_->showQueue(!now_->queueVisible());
  });
  connect(bar_, &PlaybackBar::toggleFullscreen, this, [this] { fsHost_ ? exitFullscreen() : enterFullscreen(); });
  connect(bar_, &PlaybackBar::toggleMini, this, [this] { toggleMini(); });
  connect(bar_, &PlaybackBar::loadSubtitle, this, [this] { chooseSubtitle(); });
  connect(bar_, &PlaybackBar::aspectChosen, this, [this](int m) { now_->videoView()->setAspect(m); });
  connect(bar_, &PlaybackBar::interacted, this, [this] { showBarTemporarily(); });
  connect(now_->videoView(), &VideoView::clicked, this, [this] { player_->toggle(); });
  connect(now_->videoView(), &VideoView::doubleClicked, this, [this] { fsHost_ ? exitFullscreen() : enterFullscreen(); });
  connect(now_->videoView(), &VideoView::mouseMoved, this, [this] { showBarTemporarily(); });

  toast_ = new QLabel(this);
  toast_->setObjectName("toast");
  toast_->setWordWrap(true);
  toast_->hide();
  toastTimer_ = new QTimer(this);
  toastTimer_->setSingleShot(true);
  connect(toastTimer_, &QTimer::timeout, toast_, &QLabel::hide);
  hideTimer_ = new QTimer(this);
  hideTimer_->setSingleShot(true);
  hideTimer_->setInterval(3000);
  connect(hideTimer_, &QTimer::timeout, this, [this] {
    if (fsHost_ && player_->isPlaying()) {
      bar_->hide();
      fsHost_->setCursor(Qt::BlankCursor);
    }
  });
  installShortcuts(this);
  applyTheme();
  go("home");
}

void MediaWindow::installShortcuts(QWidget* t) {
  auto sc = [t](const QKeySequence& k, std::function<void()> f) {
    auto* s = new QShortcut(k, t);
    s->setContext(Qt::WidgetWithChildrenShortcut);
    QObject::connect(s, &QShortcut::activated, t, std::move(f));
  };
  Player* p = player_;
  sc(Qt::Key_Space, [p] { p->toggle(); });
  sc(Qt::Key_MediaTogglePlayPause, [p] { p->toggle(); });
  sc(Qt::Key_MediaPlay, [p] { p->play(); });
  sc(Qt::Key_MediaPause, [p] { p->pause(); });
  sc(Qt::Key_MediaStop, [p] { p->stop(); });
  sc(Qt::Key_MediaNext, [p] { p->next(); });
  sc(Qt::Key_MediaPrevious, [p] { p->previous(); });
  sc(Qt::Key_N, [p] { p->next(); });
  sc(Qt::Key_P, [p] { p->previous(); });
  sc(Qt::Key_Left, [p] { p->seekBy(-5000); });
  sc(Qt::Key_Right, [p] { p->seekBy(5000); });
  sc(Qt::SHIFT | Qt::Key_Left, [p] { p->seekBy(-30000); });
  sc(Qt::SHIFT | Qt::Key_Right, [p] { p->seekBy(30000); });
  sc(Qt::Key_Up, [p] { p->setVolume(p->volume() + 0.05); });
  sc(Qt::Key_Down, [p] { p->setVolume(p->volume() - 0.05); });
  sc(Qt::Key_M, [p] { p->setMuted(!p->muted()); });
  sc(Qt::Key_S, [p] { p->setShuffle(!p->shuffle()); });
  sc(Qt::Key_R, [p] { p->setRepeat(p->repeat() == Repeat::Off ? Repeat::All : p->repeat() == Repeat::All ? Repeat::One : Repeat::Off); });
  sc(Qt::Key_BracketLeft, [p] { p->setRate(std::max(0.25, p->rate() - 0.25)); });
  sc(Qt::Key_BracketRight, [p] { p->setRate(std::min(4.0, p->rate() + 0.25)); });
  sc(Qt::Key_F, [this] { fsHost_ ? exitFullscreen() : enterFullscreen(); });
  sc(Qt::Key_F11, [this] { fsHost_ ? exitFullscreen() : enterFullscreen(); });
  sc(Qt::Key_Escape, [this] {
    if (fsHost_) exitFullscreen();
  });
  sc(Qt::CTRL | Qt::Key_O, [this] { openFilesDialog(); });
  sc(Qt::CTRL | Qt::SHIFT | Qt::Key_O, [this] { addFolderDialog(); });
  sc(Qt::CTRL | Qt::Key_Q, [this] {
    if (current_ != "now") go("now");
    now_->showQueue(!now_->queueVisible());
  });
  sc(Qt::CTRL | Qt::Key_F, [this] {
    if (auto* m = qobject_cast<MusicPage*>(pages_["music"]); m && current_ == "music") m->focusSearch();
    else if (auto* v = qobject_cast<VideosPage*>(pages_["videos"]); v && current_ == "videos") v->focusSearch();
    else go("music");
  });
  const QStringList ids{"home", "music", "videos", "playlists", "settings"};
  for (int i = 0; i < ids.size(); ++i) sc(Qt::CTRL | static_cast<Qt::Key>(Qt::Key_1 + i), [this, id = ids[i]] { go(id); });
}

void MediaWindow::setSystemDark(bool dark) {
  systemDark_ = dark;
  applyTheme();
}

void MediaWindow::applyTheme() {
  const QString t = lib_->setting("theme", "system").toString();
  env_.dark = t == "dark" || (t == "system" && systemDark_);
  const QString css = screw::media_ui::styleSheet(env_.dark);
  setStyleSheet(css);
  if (fsHost_) fsHost_->setStyleSheet(css);
  if (mini_) mini_->setStyleSheet(css);
  bar_->applyTheme();
  if (auto* p = pages_.value(current_)) p->refresh();
}

void MediaWindow::go(const QString& id) {
  Page* p = pages_.value(id);
  if (!p) return;
  if (id != "now") prev_ = id;
  current_ = id;
  stack_->setCurrentWidget(p);
  const int row = static_cast<int>(navIds_.indexOf(id));
  QSignalBlocker b(nav_);
  nav_->setCurrentRow(row);
  p->onShown();
}

void MediaWindow::showPage(const QString& id) { go(id); }

void MediaWindow::toast(const QString& msg, bool error) {
  toast_->setStyleSheet(error ? "QLabel#toast { background: #b3261e; }" : "");
  toast_->setText(msg);
  toast_->setFixedWidth(std::min(520, width() - 40));
  toast_->adjustSize();
  toast_->move(width() - toast_->width() - 20, height() - toast_->height() - bar_->height() - 20);
  toast_->raise();
  toast_->show();
  toastTimer_->start(error ? 8000 : 4000);
}

void MediaWindow::resizeEvent(QResizeEvent* e) {
  QWidget::resizeEvent(e);
  if (toast_ && toast_->isVisible()) toast_->move(width() - toast_->width() - 20, height() - toast_->height() - bar_->height() - 20);
}

void MediaWindow::notify(const QString& title, const QString& body) {
  if (notifier_) notifier_(title, body);
}

// ---------------------------------------------------------------- opening things

void MediaWindow::addFilesDialog() {
  const QStringList f = QFileDialog::getOpenFileNames(this, "Add files to the library", QDir::homePath(), mediaFilter());
  if (f.isEmpty()) return;
  const int n = lib_->addFiles(f, true);
  toast(n > 0 ? QString("Added %1 file(s) to the library.").arg(n) : "Those files are already in the library (or are not media files).", n == 0);
}

void MediaWindow::addFolderDialog() {
  const QString d = QFileDialog::getExistingDirectory(this, "Add a folder to the library", QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
  if (d.isEmpty()) return;
  QString err;
  if (!lib_->addFolder(d, &err)) return toast(err, true);
  toast("Scanning " + QDir(d).dirName() + "...", false);
}

void MediaWindow::openFilesDialog() {
  const QStringList f = QFileDialog::getOpenFileNames(this, "Open", QDir::homePath(), mediaFilter());
  if (!f.isEmpty()) openPaths(f);
}

void MediaWindow::openPaths(const QStringList& in) {
  QStringList files;
  QStringList bad;
  for (const QString& p : in) {
    const QFileInfo fi(p);
    if (fi.isDir()) {
      QStringList found;
      QDirIterator it(fi.absoluteFilePath(), QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
      while (it.hasNext()) {
        const QString f = it.next();
        if (media::isMediaFile(f)) found << f;
      }
      found.sort(Qt::CaseInsensitive);
      files += found;
      if (found.isEmpty()) bad << fi.fileName() + " (no media files inside)";
    } else if (!fi.exists()) {
      bad << fi.fileName() + " (not found)";
    } else if (!media::isMediaFile(fi.absoluteFilePath())) {
      bad << fi.fileName() + " (not a media file this player knows)";
    } else if (!fi.isReadable()) {
      bad << fi.fileName() + " (permission denied)";
    } else {
      files << fi.absoluteFilePath();
    }
  }
  if (!bad.isEmpty()) toast("Cannot open: " + bad.join(", "), true);
  if (files.isEmpty()) return;
  lib_->addFiles(files, false);  // known for recents/metadata, but not added to the library
  player_->playPaths(files, 0);
}

void MediaWindow::chooseSubtitle() {
  const QString f = QFileDialog::getOpenFileName(this, "Choose a subtitle file", player_->hasMedia() ? QFileInfo(player_->currentPath()).absolutePath() : QDir::homePath(), "Subtitles (*.srt *.vtt)");
  if (f.isEmpty()) return;
  QString err;
  if (!player_->loadSubtitleFile(f, &err)) toast(err, true);
  else toast("Subtitles loaded: " + QFileInfo(f).fileName(), false);
}

// ---------------------------------------------------------------- control socket

bool MediaWindow::listenForCommands() {
  if (server_.isListening()) return true;
  server_.setSocketOptions(QLocalServer::UserAccessOption);
  if (!server_.listen(serverName())) {
    QLocalServer::removeServer(serverName());  // stale socket of a crashed instance (a live one was already tried by the caller)
    if (!server_.listen(serverName())) return false;
  }
  connect(&server_, &QLocalServer::newConnection, this, [this] {
    while (QLocalSocket* s = server_.nextPendingConnection()) {
      connect(s, &QLocalSocket::readyRead, this, [this, s] {
        while (s->canReadLine()) {
          const QJsonDocument d = QJsonDocument::fromJson(s->readLine());
          if (d.isObject()) handleCommand(d.object());
        }
      });
      connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
    }
  });
  return true;
}

void MediaWindow::handleCommand(const QJsonObject& c) {
  const QString cmd = c["cmd"].toString();
  QStringList files;
  for (const QJsonValue& v : c["files"].toArray()) files << v.toString();
  if (!files.isEmpty()) openPaths(files);
  if (cmd == "toggle") player_->toggle();
  else if (cmd == "play") player_->play();
  else if (cmd == "pause") player_->pause();
  else if (cmd == "stop") player_->stop();
  else if (cmd == "next") player_->next();
  else if (cmd == "previous") player_->previous();
  if (cmd == "raise" || !files.isEmpty()) {
    show();
    raise();
    activateWindow();
  }
}

// ---------------------------------------------------------------- fullscreen & mini player

void MediaWindow::showBarTemporarily() {
  if (!fsHost_) return;
  bar_->show();
  fsHost_->unsetCursor();
  hideTimer_->start();
}

void MediaWindow::enterFullscreen() {
  if (fsHost_ || mini_ || !player_->isVideo()) {
    if (!player_->isVideo()) toast("Fullscreen is for videos.", false);
    return;
  }
  auto* host = new QWidget(nullptr, Qt::Window);
  host->setObjectName("mediaRoot");
  host->setWindowTitle("SCREW Media Player");
  host->setStyleSheet(screw::media_ui::styleSheet(env_.dark));
  host->setMouseTracking(true);
  auto* l = new QVBoxLayout(host);
  l->setContentsMargins(0, 0, 0, 0);
  l->setSpacing(0);
  VideoView* vv = now_->videoView();
  vv->setParent(host);
  l->addWidget(vv, 1);
  bar_->setParent(host);
  l->addWidget(bar_);
  bar_->setFullscreen(true);
  installShortcuts(host);
  fsHost_ = host;
  host->showFullScreen();
  vv->show();
  bar_->show();
  hideTimer_->start();
  host->installEventFilter(this);
}

void MediaWindow::closeFullscreenHost() {
  if (!fsHost_) return;
  hideTimer_->stop();
  VideoView* vv = now_->videoView();
  vv->setParent(now_->videoSlot());
  now_->videoSlot()->layout()->addWidget(vv);
  vv->show();
  QTimer::singleShot(0, vv, [vv] { vv->rebindOutput(); });
  bar_->setParent(right_);
  right_->layout()->addWidget(bar_);
  bar_->setFullscreen(false);
  bar_->show();
  QWidget* h = fsHost_;
  fsHost_ = nullptr;
  h->hide();
  h->deleteLater();
}

void MediaWindow::exitFullscreen() {
  closeFullscreenHost();
  raise();
  activateWindow();
}

void MediaWindow::toggleMini() {
  if (mini_) {
    VideoView* vv = now_->videoView();
    vv->setParent(now_->videoSlot());
    now_->videoSlot()->layout()->addWidget(vv);
    vv->show();
    QTimer::singleShot(0, vv, [vv] { vv->rebindOutput(); });
    QWidget* m = mini_;
    mini_ = nullptr;
    m->hide();
    m->deleteLater();
    raise();
    return;
  }
  if (fsHost_ || !player_->isVideo()) {
    toast("The mini player is for videos.", false);
    return;
  }
  auto* m = new QWidget(nullptr, Qt::Window | Qt::WindowStaysOnTopHint);
  m->setWindowTitle("Mini player - SCREW Media Player");
  m->setStyleSheet(screw::media_ui::styleSheet(env_.dark));
  m->resize(400, 225);
  auto* l = new QVBoxLayout(m);
  l->setContentsMargins(0, 0, 0, 0);
  VideoView* vv = now_->videoView();
  vv->setParent(m);
  l->addWidget(vv);
  installShortcuts(m);
  mini_ = m;
  m->show();
  vv->show();
  connect(vv, &VideoView::doubleClicked, m, [this] {
    if (mini_) toggleMini();
  });
  toast("Mini player open. Double-click it to put the video back. (Always-on-top depends on the window manager.)", false);
}

bool MediaWindow::eventFilter(QObject* o, QEvent* e) {
  if (o == fsHost_ && e->type() == QEvent::MouseMove) showBarTemporarily();
  return QWidget::eventFilter(o, e);
}

void MediaWindow::closeEvent(QCloseEvent* e) {
  closeFullscreenHost();
  if (mini_) toggleMini();
  player_->savePositionNow();
  lib_->save();
  QWidget::closeEvent(e);
}

}  // namespace screw::media_ui
