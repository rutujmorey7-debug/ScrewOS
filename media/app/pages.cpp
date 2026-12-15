#include "pages.h"

#include <QCheckBox>
#include <QRandomGenerator>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QAudioDevice>
#include <QMediaDevices>
#include <QMediaFormat>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include "app_icons.h"
#include "mime_defaults.h"

namespace screw::media_ui {

using media::Kind;
using media::MediaItem;

namespace {

QString albumKey(const MediaItem& m) { return m.album.isEmpty() ? QFileInfo(m.path).absolutePath() : m.artist + "|" + m.album; }

bool matches(const MediaItem& m, const QString& q) {
  if (q.isEmpty()) return true;
  return m.title.contains(q, Qt::CaseInsensitive) || m.artist.contains(q, Qt::CaseInsensitive) || m.album.contains(q, Qt::CaseInsensitive) || QFileInfo(m.path).fileName().contains(q, Qt::CaseInsensitive);
}

void sortItems(QList<MediaItem>& v, int mode) {
  auto ci = [](const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive); };
  std::stable_sort(v.begin(), v.end(), [&](const MediaItem& a, const MediaItem& b) {
    switch (mode) {
      case 1: return ci(a.artist, b.artist) != 0 ? ci(a.artist, b.artist) < 0 : ci(a.title, b.title) < 0;
      case 2: return ci(a.album, b.album) != 0 ? ci(a.album, b.album) < 0 : (a.track != b.track ? a.track < b.track : ci(a.title, b.title) < 0);
      case 3: return a.durationMs > b.durationMs;
      case 4: return a.addedMs > b.addedMs;
      default: return ci(a.title, b.title) < 0;
    }
  });
}

QScrollArea* scrollOf(QWidget* inner) {
  auto* sa = new QScrollArea;
  sa->setWidgetResizable(true);
  sa->setFrameShape(QFrame::NoFrame);
  sa->setWidget(inner);
  return sa;
}

Card cardFor(Env& env, const MediaItem& m, bool withProgress) {
  Card c;
  c.video = m.kind == Kind::Video;
  c.title = m.title;
  c.filePath = m.path;
  c.paths = {m.path};
  c.key = c.video ? m.path : (m.album.isEmpty() ? m.path : albumKey(m));
  QStringList s;
  if (c.video) {
    if (m.durationMs > 0) s << media::formatTime(m.durationMs);
  } else {
    if (!m.artist.isEmpty()) s << m.artist;
  }
  c.subtitle = s.join("  -  ");
  if (withProgress && c.video) {
    const qint64 pos = env.lib->position(m.path);
    if (pos > 0 && m.durationMs > 0) c.progress = static_cast<double>(pos) / static_cast<double>(m.durationMs);
  }
  return c;
}

QWidget* addButtons(Env& e) {
  auto* w = new QWidget;
  auto* l = new QHBoxLayout(w);
  l->setContentsMargins(0, 0, 0, 0);
  auto* f = new QPushButton("Add folder");
  f->setObjectName("primary");
  auto* a = new QPushButton("Add files");
  auto* o = new QPushButton("Open a file");
  QObject::connect(f, &QPushButton::clicked, w, [&e] { e.addFolder(); });
  QObject::connect(a, &QPushButton::clicked, w, [&e] { e.addFiles(); });
  QObject::connect(o, &QPushButton::clicked, w, [&e] { e.openFiles(); });
  l->addWidget(f);
  l->addWidget(a);
  l->addWidget(o);
  return w;
}

}  // namespace

// ---------------------------------------------------------------- Home

HomePage::HomePage(Env& e, QWidget* parent) : Page(e, parent) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  auto* inner = new QWidget;
  inner->setObjectName("page");
  col_ = new QVBoxLayout(inner);
  col_->setContentsMargins(28, 22, 28, 28);
  outer->addWidget(scrollOf(inner));
  connect(e.lib, &media::Library::changed, this, [this] {
    if (isVisible()) refresh();
  });
}

void HomePage::refresh() {
  if (body_) body_->deleteLater();
  body_ = new QWidget;
  auto* v = new QVBoxLayout(body_);
  v->setContentsMargins(0, 0, 0, 0);
  v->setSpacing(6);
  col_->addWidget(body_);
  v->addWidget(heading("Home", 24));

  const QStringList resume = env.lib->resumable(Kind::Video);
  const QStringList recents = env.lib->recents();
  const QStringList favs = env.lib->favourites();
  if (env.lib->itemCount() == 0 && recents.isEmpty()) {
    v->addWidget(emptyState("Your library is empty", "Add the folders that hold your music and videos, or open a single file to play it right away. Your files are never copied, moved or deleted.", addButtons(env)));
    return;
  }
  auto row = [&](const QString& title, const QStringList& paths, bool progress, int cardW) {
    QList<Card> cards;
    QStringList valid;
    for (const QString& p : paths) {
      MediaItem m;
      if (!QFileInfo::exists(p) || !env.lib->lookup(p, &m)) continue;
      cards << cardFor(env, m, progress);
      valid << p;
      if (cards.size() >= 12) break;
    }
    if (cards.isEmpty()) return;
    v->addSpacing(10);
    v->addWidget(heading(title, 16));
    auto* g = new CardGrid(env, cardW);
    g->setCards(cards);
    g->fitRows(1);
    connect(g, &CardGrid::activated, this, [this, valid](const Card& c) {
      env.player->playPaths(valid, static_cast<int>(valid.indexOf(c.filePath)));
      if (media::kindForPath(c.filePath) == Kind::Video) env.showPage("now");
    });
    connect(g, &CardGrid::contextRequested, this, [this](const Card& c, const QPoint& pos) { showItemMenu(env, this, pos, c.paths); });
    v->addWidget(g);
  };
  if (!resume.isEmpty()) row("Continue watching", resume, true, 220);
  row("Recently played", recents, true, 150);
  row("Favourites", favs, false, 150);
  v->addSpacing(14);
  v->addWidget(heading("Your library", 16));
  const int songs = static_cast<int>(env.lib->libraryItems(Kind::Audio).size()), vids = static_cast<int>(env.lib->libraryItems(Kind::Video).size());
  v->addWidget(muted(QString("%1 song(s), %2 video(s), %3 playlist(s) from %4 watched folder(s).").arg(songs).arg(vids).arg(env.lib->playlists().size()).arg(env.lib->roots().size())));
  v->addSpacing(6);
  v->addWidget(addButtons(env), 0, Qt::AlignLeft);
  v->addStretch(1);
}

// ---------------------------------------------------------------- Music

MusicPage::MusicPage(Env& e, QWidget* parent) : Page(e, parent) {
  auto* v = new QVBoxLayout(this);
  v->setContentsMargins(28, 22, 28, 12);
  auto* top = new QHBoxLayout;
  top->addWidget(heading("Music", 24));
  count_ = muted("");
  top->addWidget(count_);
  top->addStretch(1);
  search_ = new QLineEdit;
  search_->setPlaceholderText("Search music (Ctrl+F)");
  search_->setClearButtonEnabled(true);
  search_->setFixedWidth(260);
  sort_ = new QComboBox;
  sort_->addItems({"Title", "Artist", "Album", "Longest first", "Recently added"});
  top->addWidget(search_);
  top->addWidget(sort_);
  v->addLayout(top);
  auto* r2 = new QHBoxLayout;
  songsBtn_ = new QPushButton("Songs");
  albumsBtn_ = new QPushButton("Albums");
  for (auto* b : {songsBtn_, albumsBtn_}) {
    b->setObjectName("chip");
    b->setCheckable(true);
  }
  songsBtn_->setChecked(true);
  clearAlbum_ = new QPushButton;
  clearAlbum_->setObjectName("chip");
  clearAlbum_->hide();
  r2->addWidget(songsBtn_);
  r2->addWidget(albumsBtn_);
  r2->addWidget(clearAlbum_);
  r2->addStretch(1);
  r2->addWidget(addButtons(e));
  v->addLayout(r2);
  stack_ = new QStackedWidget;
  table_ = new SongTable(e);
  albums_ = new CardGrid(e, 170);
  stack_->addWidget(table_);
  stack_->addWidget(albums_);
  stack_->addWidget(emptyState("No music yet", "Add a folder to build your library. Supported: MP3, FLAC, WAV, AAC/M4A, OGG/Opus and more (whatever your system's decoders handle).", addButtons(e)));
  v->addWidget(stack_, 1);

  connect(search_, &QLineEdit::textChanged, this, [this] { refresh(); });
  connect(sort_, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
  connect(songsBtn_, &QPushButton::clicked, this, [this] {
    albumsView_ = false;
    albumFilter_.clear();
    refresh();
  });
  connect(albumsBtn_, &QPushButton::clicked, this, [this] {
    albumsView_ = true;
    albumFilter_.clear();
    refresh();
  });
  connect(clearAlbum_, &QPushButton::clicked, this, [this] {
    albumFilter_.clear();
    refresh();
  });
  connect(table_, &SongTable::playRequested, this, [this](int row) { env.player->playPaths(table_->paths(), row); });
  connect(table_, &SongTable::contextRequested, this, [this](const QPoint& pos) { showItemMenu(env, this, pos, table_->selectedPaths()); });
  connect(albums_, &CardGrid::activated, this, [this](const Card& c) {
    albumFilter_ = c.key;
    albumName_ = c.title;
    albumsView_ = false;
    refresh();
  });
  connect(albums_, &CardGrid::contextRequested, this, [this](const Card& c, const QPoint& pos) { showItemMenu(env, this, pos, c.paths); });
  connect(env.lib, &media::Library::changed, this, [this] {
    if (isVisible()) refresh();
  });
  connect(env.player, &Player::itemChanged, this, [this] { table_->markPlaying(env.player->currentPath()); });
}

void MusicPage::refresh() {
  QList<MediaItem> all = env.lib->libraryItems(Kind::Audio);
  if (all.isEmpty()) {
    stack_->setCurrentIndex(2);
    count_->setText({});
    return;
  }
  const QString q = search_->text().trimmed();
  QList<MediaItem> v;
  for (const MediaItem& m : all)
    if (matches(m, q) && (albumFilter_.isEmpty() || albumKey(m) == albumFilter_)) v << m;
  sortItems(v, albumFilter_.isEmpty() ? sort_->currentIndex() : 2);
  songsBtn_->setChecked(!albumsView_);
  albumsBtn_->setChecked(albumsView_);
  clearAlbum_->setVisible(!albumFilter_.isEmpty());
  if (!albumFilter_.isEmpty()) clearAlbum_->setText("Album: " + albumName_ + "   x");
  if (albumsView_) {
    QMap<QString, QList<MediaItem>> groups;
    for (const MediaItem& m : v) groups[albumKey(m)] << m;
    QList<Card> cards;
    for (auto it = groups.begin(); it != groups.end(); ++it) {
      QList<MediaItem> tr = it.value();
      sortItems(tr, 2);
      Card c;
      c.key = it.key();
      c.filePath = tr.first().path;
      c.title = tr.first().album.isEmpty() ? "Unknown album" : tr.first().album;
      QSet<QString> artists;
      for (const MediaItem& m : tr) artists.insert(m.artist);
      c.subtitle = (artists.size() > 1 ? QString("Various artists") : (tr.first().artist.isEmpty() ? QString("Unknown artist") : tr.first().artist)) + QString("  -  %1 track(s)").arg(tr.size());
      for (const MediaItem& m : tr) c.paths << m.path;
      cards << c;
    }
    std::sort(cards.begin(), cards.end(), [](const Card& a, const Card& b) { return a.title.compare(b.title, Qt::CaseInsensitive) < 0; });
    albums_->setCards(cards);
    stack_->setCurrentIndex(1);
    count_->setText(QString("%1 album(s)").arg(cards.size()));
  } else {
    table_->setItems(v);
    table_->markPlaying(env.player->currentPath());
    stack_->setCurrentIndex(0);
    count_->setText(q.isEmpty() ? QString("%1 song(s)").arg(v.size()) : QString("%1 of %2").arg(v.size()).arg(all.size()));
  }
}

// ---------------------------------------------------------------- Videos

VideosPage::VideosPage(Env& e, QWidget* parent) : Page(e, parent) {
  auto* v = new QVBoxLayout(this);
  v->setContentsMargins(28, 22, 28, 12);
  auto* top = new QHBoxLayout;
  top->addWidget(heading("Videos", 24));
  count_ = muted("");
  top->addWidget(count_);
  top->addStretch(1);
  search_ = new QLineEdit;
  search_->setPlaceholderText("Search videos (Ctrl+F)");
  search_->setClearButtonEnabled(true);
  search_->setFixedWidth(260);
  sort_ = new QComboBox;
  sort_->addItems({"Title", "Recently added", "Longest first"});
  top->addWidget(search_);
  top->addWidget(sort_);
  v->addLayout(top);
  auto* r2 = new QHBoxLayout;
  r2->addStretch(1);
  r2->addWidget(addButtons(e));
  v->addLayout(r2);
  stack_ = new QStackedWidget;
  grid_ = new CardGrid(e, 230);
  stack_->addWidget(grid_);
  stack_->addWidget(emptyState("No videos yet", "Add a folder with your videos (MP4, MKV, AVI, WebM, MOV...). Thumbnails are taken from the videos themselves. Whether a file plays depends on the codecs installed on this system.", addButtons(e)));
  v->addWidget(stack_, 1);
  connect(search_, &QLineEdit::textChanged, this, [this] { refresh(); });
  connect(sort_, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
  connect(grid_, &CardGrid::activated, this, [this](const Card& c) {
    env.player->playPaths(visible_, static_cast<int>(visible_.indexOf(c.filePath)));
    env.showPage("now");
  });
  connect(grid_, &CardGrid::contextRequested, this, [this](const Card& c, const QPoint& pos) { showItemMenu(env, this, pos, c.paths); });
  connect(env.lib, &media::Library::changed, this, [this] {
    if (isVisible()) refresh();
  });
}

void VideosPage::refresh() {
  QList<MediaItem> all = env.lib->libraryItems(Kind::Video);
  if (all.isEmpty()) {
    stack_->setCurrentIndex(1);
    count_->setText({});
    return;
  }
  const QString q = search_->text().trimmed();
  QList<MediaItem> v;
  for (const MediaItem& m : all)
    if (matches(m, q)) v << m;
  sortItems(v, sort_->currentIndex() == 0 ? 0 : sort_->currentIndex() == 1 ? 4 : 3);
  QList<Card> cards;
  visible_.clear();
  for (const MediaItem& m : v) {
    cards << cardFor(env, m, true);
    visible_ << m.path;
  }
  grid_->setCards(cards);
  stack_->setCurrentIndex(0);
  count_->setText(q.isEmpty() ? QString("%1 video(s)").arg(v.size()) : QString("%1 of %2").arg(v.size()).arg(all.size()));
}

// ---------------------------------------------------------------- Playlists

PlaylistsPage::PlaylistsPage(Env& e, QWidget* parent) : Page(e, parent) {
  auto* root = new QHBoxLayout(this);
  root->setContentsMargins(28, 22, 28, 12);
  auto* left = new QVBoxLayout;
  left->addWidget(heading("Playlists", 24));
  auto* nb = new QPushButton("New playlist");
  nb->setObjectName("primary");
  left->addWidget(nb);
  list_ = new QListWidget;
  list_->setObjectName("plain");
  left->addWidget(list_, 1);
  auto* lw = new QWidget;
  lw->setLayout(left);
  lw->setFixedWidth(260);
  root->addWidget(lw);

  right_ = new QStackedWidget;
  auto* rp = new QWidget;
  auto* rl = new QVBoxLayout(rp);
  rl->setContentsMargins(16, 0, 0, 0);
  title_ = heading("", 20);
  info_ = muted("");
  rl->addWidget(title_);
  rl->addWidget(info_);
  auto* br = new QHBoxLayout;
  play_ = new QPushButton("Play");
  play_->setObjectName("primary");
  shuffle_ = new QPushButton("Shuffle");
  rename_ = new QPushButton("Rename");
  delete_ = new QPushButton("Delete playlist");
  for (auto* b : {play_, shuffle_, rename_, delete_}) br->addWidget(b);
  br->addStretch(1);
  rl->addLayout(br);
  table_ = new SongTable(e);
  rl->addWidget(table_, 1);
  right_->addWidget(rp);
  right_->addWidget(emptyState("No playlist selected", "Create a playlist, then add songs or videos from their right-click menu (Add to playlist).", nullptr));
  root->addWidget(right_, 1);

  connect(nb, &QPushButton::clicked, this, [this] { createNew(); });
  connect(list_, &QListWidget::currentRowChanged, this, [this] { refresh(); });
  connect(play_, &QPushButton::clicked, this, [this] {
    if (!table_->paths().isEmpty()) env.player->playPaths(table_->paths(), 0);
  });
  connect(shuffle_, &QPushButton::clicked, this, [this] {
    if (table_->paths().isEmpty()) return;
    env.player->setShuffle(true);
    env.player->playPaths(table_->paths(), static_cast<int>(QRandomGenerator::global()->bounded(static_cast<quint32>(table_->paths().size()))));
  });
  connect(rename_, &QPushButton::clicked, this, [this] {
    const media::Playlist* p = env.lib->playlist(current());
    if (!p) return;
    bool ok = false;
    const QString n = QInputDialog::getText(this, "Rename playlist", "Name:", QLineEdit::Normal, p->name, &ok);
    if (!ok) return;
    QString err;
    if (!env.lib->renamePlaylist(p->id, n, &err)) env.toast(err, true);
  });
  connect(delete_, &QPushButton::clicked, this, [this] {
    const media::Playlist* p = env.lib->playlist(current());
    if (!p) return;
    if (QMessageBox::question(this, "Delete playlist", QString("Delete the playlist \"%1\"? The songs and videos in it are not deleted.").arg(p->name)) != QMessageBox::Yes) return;
    env.lib->deletePlaylist(p->id);
  });
  connect(table_, &SongTable::playRequested, this, [this](int row) { env.player->playPaths(table_->paths(), row); });
  connect(table_, &SongTable::contextRequested, this, [this](const QPoint& pos) {
    const QStringList sel = table_->selectedPaths();
    QAction* rm = new QAction("Remove from this playlist", this);
    connect(rm, &QAction::triggered, this, [this, sel] {
      const media::Playlist* p = env.lib->playlist(current());
      if (!p) return;
      for (const QString& s : sel) env.lib->removeFromPlaylist(p->id, static_cast<int>(env.lib->playlist(p->id)->paths.indexOf(s)));
    });
    showItemMenu(env, this, pos, sel, {rm});
  });
  connect(env.lib, &media::Library::changed, this, [this] {
    if (isVisible()) refresh();
  });
}

QString PlaylistsPage::current() const { return list_->currentItem() ? list_->currentItem()->data(Qt::UserRole).toString() : QString(); }

void PlaylistsPage::createNew() {
  bool ok = false;
  const QString name = QInputDialog::getText(this, "New playlist", "Name:", QLineEdit::Normal, {}, &ok);
  if (!ok) return;
  QString err;
  const QString id = env.lib->createPlaylist(name, &err);
  if (id.isEmpty()) {
    env.toast(err, true);
    return;
  }
  refresh();
  for (int i = 0; i < list_->count(); ++i)
    if (list_->item(i)->data(Qt::UserRole).toString() == id) list_->setCurrentRow(i);
}

void PlaylistsPage::refresh() {
  const QString keep = current();
  QSignalBlocker b(list_);
  list_->clear();
  int sel = -1;
  for (const media::Playlist& p : env.lib->playlists()) {
    auto* it = new QListWidgetItem(QString("%1   (%2)").arg(p.name).arg(p.paths.size()));
    it->setData(Qt::UserRole, p.id);
    list_->addItem(it);
    if (p.id == keep) sel = list_->count() - 1;
  }
  if (sel < 0 && list_->count() > 0) sel = 0;
  list_->setCurrentRow(sel);
  const media::Playlist* p = env.lib->playlist(current());
  if (!p) {
    right_->setCurrentIndex(1);
    return;
  }
  right_->setCurrentIndex(0);
  title_->setText(p->name);
  QList<MediaItem> items;
  qint64 total = 0;
  for (const QString& path : p->paths) {
    MediaItem m;
    if (env.lib->lookup(path, &m)) {
      items << m;
      total += m.durationMs;
    }
  }
  info_->setText(QString("%1 item(s)%2").arg(items.size()).arg(total > 0 ? ",  " + media::formatTime(total) : QString()));
  table_->setItems(items, true);
  table_->markPlaying(env.player->currentPath());
  for (auto* x : {play_, shuffle_}) x->setEnabled(!items.isEmpty());
}

// ---------------------------------------------------------------- Settings

SettingsPage::SettingsPage(Env& e, std::function<void()> applyTheme, QWidget* parent) : Page(e, parent), applyTheme_(std::move(applyTheme)) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  auto* inner = new QWidget;
  inner->setObjectName("page");
  col_ = new QVBoxLayout(inner);
  col_->setContentsMargins(28, 22, 28, 28);
  outer->addWidget(scrollOf(inner));
  connect(e.lib, &media::Library::scanProgress, this, [this](int done, int total) {
    if (scanStatus_) scanStatus_->setText(QString("Scanning... %1 of %2 files").arg(done).arg(total));
  });
  connect(e.lib, &media::Library::scanFinished, this, [this](int added, int removed) {
    if (scanStatus_) scanStatus_->setText(QString("Scan finished: %1 added, %2 removed.").arg(added).arg(removed));
  });
}

void SettingsPage::refresh() { build(); }

void SettingsPage::build() {
  if (body_) body_->deleteLater();
  body_ = new QWidget;
  auto* v = new QVBoxLayout(body_);
  v->setContentsMargins(0, 0, 0, 0);
  v->setSpacing(12);
  col_->addWidget(body_);
  v->addWidget(heading("Settings", 24));
  auto section = [&](const QString& title) {
    auto* f = new QFrame;
    f->setObjectName("card");
    auto* l = new QVBoxLayout(f);
    l->setContentsMargins(18, 14, 18, 16);
    l->addWidget(heading(title, 16));
    v->addWidget(f);
    return l;
  };

  QVBoxLayout* l = section("Appearance");
  auto* theme = new QComboBox;
  theme->addItem("Match SCREW OS", "system");
  theme->addItem("Light", "light");
  theme->addItem("Dark", "dark");
  theme->setCurrentIndex(std::max(0, theme->findData(env.lib->setting("theme", "system").toString())));
  l->addWidget(theme);
  connect(theme, &QComboBox::currentIndexChanged, this, [this, theme] {
    env.lib->setSetting("theme", theme->currentData().toString());
    applyTheme_();
  });

  l = section("Library folders");
  l->addWidget(muted("The player scans these folders (including subfolders) for music and videos. Removing a folder only removes it from the library; files on disk are never touched."));
  auto* folders = new QListWidget;
  folders->setObjectName("plain");
  folders->setFixedHeight(110);
  for (const QString& r : env.lib->roots()) folders->addItem(r);
  l->addWidget(folders);
  auto* br = new QHBoxLayout;
  auto* add = new QPushButton("Add folder...");
  add->setObjectName("primary");
  auto* rem = new QPushButton("Remove selected");
  auto* rescan = new QPushButton("Rescan now");
  br->addWidget(add);
  br->addWidget(rem);
  br->addWidget(rescan);
  br->addStretch(1);
  l->addLayout(br);
  scanStatus_ = muted(env.lib->scanning() ? "Scanning..." : QString());
  l->addWidget(scanStatus_);
  connect(add, &QPushButton::clicked, this, [this] { env.addFolder(); });
  connect(rem, &QPushButton::clicked, this, [this, folders] {
    if (!folders->currentItem()) return;
    const QString dir = folders->currentItem()->text();
    const bool drop = QMessageBox::question(this, "Remove folder", "Also remove the songs and videos from this folder from the library? (The files stay on disk.)", QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) == QMessageBox::Yes;
    env.lib->removeFolder(dir, drop);
    build();
  });
  connect(rescan, &QPushButton::clicked, this, [this] {
    if (env.lib->roots().isEmpty()) return env.toast("There are no watched folders yet.", true);
    scanStatus_->setText("Scanning...");
    env.lib->rescan();
  });

  l = section("Playback");
  auto* dev = new QComboBox;
  dev->addItem("System default", QByteArray());
  for (const QAudioDevice& d : QMediaDevices::audioOutputs()) dev->addItem(d.description(), d.id());
  const QByteArray saved = env.lib->setting("audioDevice", QString()).toString().toUtf8();
  dev->setCurrentIndex(std::max(0, dev->findData(saved)));
  l->addWidget(new QLabel("Audio output"));
  l->addWidget(dev);
  connect(dev, &QComboBox::currentIndexChanged, this, [this, dev] {
    const QByteArray id = dev->currentData().toByteArray();
    env.lib->setSetting("audioDevice", QString::fromUtf8(id));
    for (const QAudioDevice& d : QMediaDevices::audioOutputs())
      if (d.id() == id) return env.player->setAudioDevice(d);
    env.player->setAudioDevice(QMediaDevices::defaultAudioOutput());
  });
  auto* resume = new QCheckBox("Resume videos (and long recordings) where I stopped");
  resume->setChecked(env.lib->setting("resume", true).toBool());
  connect(resume, &QCheckBox::toggled, this, [this](bool on) { env.lib->setSetting("resume", on); });
  l->addWidget(resume);
  auto* notif = new QCheckBox("Show a notification when a new track starts while the player is in the background");
  notif->setChecked(env.lib->setting("notify", true).toBool());
  connect(notif, &QCheckBox::toggled, this, [this](bool on) { env.lib->setSetting("notify", on); });
  l->addWidget(notif);
  auto* clr = new QPushButton("Clear recently played");
  connect(clr, &QPushButton::clicked, this, [this] {
    env.lib->clearRecents();
    env.toast("Recently played cleared.", false);
  });
  l->addWidget(clr, 0, Qt::AlignLeft);

  l = section("Default player");
  const bool isDef = isDefaultPlayer();
  l->addWidget(muted(isDef ? "SCREW Media Player is the default app for music and video files." : "Other apps may currently open music and video files. Make this player the default for MP3, FLAC, WAV, OGG, MP4, MKV, WebM and the other formats it handles."));
  auto* mk = new QPushButton(isDef ? "Already the default" : "Make default player");
  mk->setEnabled(!isDef);
  mk->setObjectName("primary");
  l->addWidget(mk, 0, Qt::AlignLeft);
  connect(mk, &QPushButton::clicked, this, [this] {
    QString err;
    if (makeDefaultPlayer("screw-media.desktop", &err)) env.toast("Done. File Manager and double-clicking now open media here.", false);
    else env.toast(err, true);
    build();
  });

  l = section("Formats supported on this system");
  QMediaFormat mf;
  QStringList fmts, ac, vc;
  for (auto f : mf.supportedFileFormats(QMediaFormat::Decode)) fmts << QMediaFormat::fileFormatName(f);
  for (auto c : mf.supportedAudioCodecs(QMediaFormat::Decode)) ac << QMediaFormat::audioCodecName(c);
  for (auto c : mf.supportedVideoCodecs(QMediaFormat::Decode)) vc << QMediaFormat::videoCodecName(c);
  l->addWidget(muted("Containers: " + (fmts.isEmpty() ? QString("none reported") : fmts.join(", "))));
  l->addWidget(muted("Audio codecs: " + (ac.isEmpty() ? QString("none reported") : ac.join(", "))));
  l->addWidget(muted("Video codecs: " + (vc.isEmpty() ? QString("none reported") : vc.join(", "))));
  l->addWidget(muted("Anything not listed here will show an error instead of playing. Install the matching GStreamer plugins to add formats."));

  l = section("Keyboard shortcuts");
  l->addWidget(muted("Space play/pause   Left/Right seek 5 s (Shift: 30 s)   Up/Down volume   M mute   N next   P previous\nS shuffle   R repeat   [ ] speed   F or F11 fullscreen   Esc leave fullscreen   Ctrl+O open files\nCtrl+Shift+O add folder   Ctrl+F search   Ctrl+Q queue   Ctrl+1..5 pages   Media keys: play, pause, stop, next, previous"));

  l = section("About");
  auto* ab = new QHBoxLayout;
  auto* logo = new QLabel;
  logo->setPixmap(appicons::pixmap("mediaplayer", 72, devicePixelRatioF()));
  ab->addWidget(logo);
  auto* at = new QVBoxLayout;
  at->addWidget(heading("SCREW Media Player", 18));
  at->addWidget(muted("Version 1.0  -  part of SCREW OS"));
  const QByteArray be = qgetenv("QT_MEDIA_BACKEND");
  at->addWidget(muted(QString("Playback by Qt %1 Multimedia (%2 backend). Tags and cover art by TagLib.").arg(QString::fromLatin1(qVersion()), be.isEmpty() ? QString("default") : QString::fromLatin1(be))));
  at->addWidget(muted("Your media stays where it is: the library only remembers where files are."));
  ab->addLayout(at, 1);
  l->addLayout(ab);
  v->addStretch(1);
}

}  // namespace screw::media_ui
