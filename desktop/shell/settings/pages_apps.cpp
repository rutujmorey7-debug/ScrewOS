// Apps pages: Installed apps (with safe uninstall), Default apps, Startup apps.
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>

#include <algorithm>

#include "../app_registry.h"
#include "../shell_context.h"
#include "../sound_player.h"
#include "../theme_manager.h"
#include "app_entries.h"
#include "app_uninstall.h"
#include "autostart.h"
#include "page_helpers.h"
#include "settings_pages.h"

namespace screw::settings {

using shell::ShellContext;

namespace {

// ---- Installed apps ------------------------------------------------------------------------------------

class InstalledAppsPage : public RebuildPage {
 public:
  InstalledAppsPage(ShellContext& ctx, QStringList dirs, QString userDir, AppUninstaller::Tools tools)
      : RebuildPage("Installed apps", "Applications installed on this device."), ctx_(ctx), dirs_(std::move(dirs)), userDir_(std::move(userDir)), un_(tools, this) {
    if (dirs_.isEmpty()) {
      dirs_ = defaultApplicationDirs();
      userDir_ = userApplicationsDir();
    }
    connect(&un_, &AppUninstaller::ownerFound, this, &InstalledAppsPage::onOwner);
    connect(&un_, &AppUninstaller::planReady, this, &InstalledAppsPage::onPlan);
    connect(&un_, &AppUninstaller::removeFinished, this, &InstalledAppsPage::onRemoved);
    rebuild();
  }
  void refresh() override {
    apps_ = scanApplications(dirs_, userDir_);
    rebuild();
  }

 private:
  void setBusy(const QString& text) {
    busyText_ = text;
    if (busy_) {
      busy_->setText(text);
      busy_->setVisible(!text.isEmpty());
    }
  }

  void rebuild() {
    clearContent();
    busy_ = addLabel(busyText_, "muted");
    busy_->setObjectName("busyLabel");
    busy_->setVisible(!busyText_.isEmpty());
    auto* search = new QLineEdit(host_);
    search->setObjectName("appSearch");
    search->setPlaceholderText("Search apps");
    search->setText(filter_);
    search->setClearButtonEnabled(true);
    layout_->addWidget(search);
    connect(search, &QLineEdit::textChanged, this, [this](const QString& t) {
      filter_ = t;
      QTimer::singleShot(0, this, [this] { rebuild(); });
    });

    addLabel("SCREW OS apps");
    for (const auto& a : ctx_.registry().all())
      addRow(a.name, "Part of SCREW OS. It cannot be uninstalled.", nullptr)->setLogo(a.id);

    QList<AppEntry> shown;
    for (const AppEntry& a : apps_) {
      if (a.noDisplay || a.hidden) continue;
      if (!filter_.isEmpty() && !a.name.contains(filter_, Qt::CaseInsensitive) && !a.comment.contains(filter_, Qt::CaseInsensitive)) continue;
      shown << a;
    }
    std::sort(shown.begin(), shown.end(), [](const AppEntry& x, const AppEntry& y) { return x.name.toLower() < y.name.toLower(); });
    addLabel(QString("Installed applications (%1)").arg(shown.size()));
    if (shown.isEmpty()) addLabel(apps_.isEmpty() ? "No installed applications were found." : "No apps match your search.", "muted");
    const int limit = 300;
    for (int i = 0; i < shown.size() && i < limit; ++i) addApp(shown[i]);
    if (shown.size() > limit) addLabel("Only the first 300 apps are shown. Use the search box to find others.", "muted");
  }

  void addApp(const AppEntry& a) {
    auto* b = new QPushButton(a.userOwned ? "Remove shortcut" : "Uninstall", host_);
    b->setObjectName("uninstall:" + a.id);
    b->setEnabled(!busy());
    connect(b, &QPushButton::clicked, this, [this, a] { startUninstall(a); });
    auto* card = addRow(a.name, a.comment.isEmpty() ? a.exec : a.comment, b);
    card->setLogo(a.icon.isEmpty() ? QFileInfo(a.id).completeBaseName() : a.icon);
    auto* info = new DeviceInformationCard("Details", card);
    info->addRow("Command", a.exec);
    info->addRow("Launcher file", a.path);
    info->addRow("Opens", a.mimeTypes.isEmpty() ? "Not specified" : a.mimeTypes.mid(0, 4).join(", ") + (a.mimeTypes.size() > 4 ? ", ..." : ""));
    card->addAdvanced(info);
  }

  bool busy() const { return !busyText_.isEmpty(); }

  void startUninstall(const AppEntry& a) {
    current_ = a;
    if (a.userOwned) {
      // A launcher in the user's own folder: only that file is removed (the program itself, if any, is not touched).
      if (!SettingsDialog::confirm(this, "Remove shortcut", "Remove the launcher for \"" + a.name + "\"? Only the shortcut file is deleted.", "Remove", true)) return;
      QString err;
      if (!removeUserLauncher(a, &err)) SettingsDialog::error(this, "Cannot remove shortcut", err);
      refresh();
      return;
    }
    if (!un_.canRemove()) {
      SettingsDialog::error(this, "Cannot uninstall", un_.missingToolReason());
      return;
    }
    setBusy("Finding the package for " + a.name + "...");
    un_.findOwner(a.path);
  }

  bool removeUserLauncher(const AppEntry& a, QString* err) {
    // Only files directly inside the user's applications folder, never anything else.
    if (QFileInfo(a.path).absolutePath() != QFileInfo(userDir_).absoluteFilePath() || !a.id.endsWith(".desktop") || a.id.contains('/')) {
      *err = "The launcher is not in your applications folder.";
      return false;
    }
    if (!QFile::remove(a.path)) {
      *err = "Could not delete " + a.path;
      return false;
    }
    return true;
  }

  void onOwner(const QString&, const QString& pkg) {
    if (pkg.isEmpty()) {
      setBusy({});
      SettingsDialog::error(this, "Cannot uninstall", "\"" + current_.name + "\" was not installed by the package manager, so it cannot be removed from here.");
      return;
    }
    setBusy("Checking what removing " + pkg + " would affect...");
    un_.plan(pkg);
  }

  void onPlan(const UninstallPlan& plan) {
    setBusy({});
    if (!plan.allowed()) {
      SettingsDialog::error(this, "Cannot uninstall " + current_.name, plan.refusal);
      return;
    }
    QString text = "Uninstall \"" + current_.name + "\" (package " + plan.package + ")?";
    if (plan.removes.size() > 1) text += "\n\nThese packages will also be removed:\n  " + plan.removes.mid(1).join("\n  ");
    text += "\n\nYou will be asked for administrator authorisation. Settings and documents are kept.";
    if (!SettingsDialog::confirm(this, "Uninstall", text, "Uninstall", true)) return;
    setBusy("Uninstalling " + current_.name + "...");
    un_.remove(plan);
  }

  void onRemoved(bool ok, const QString& msg) {
    setBusy({});
    if (!ok) {
      SettingsDialog::error(this, "Uninstall failed", msg);
      ctx_.sounds()->play(shell::SoundPlayer::Event::Error);
    } else {
      ctx_.notify("Uninstalled", current_.name + " was removed.");
    }
    refresh();
  }

  ShellContext& ctx_;
  QStringList dirs_;
  QString userDir_;
  AppUninstaller un_;
  QList<AppEntry> apps_;
  QString filter_, busyText_;
  QLabel* busy_ = nullptr;
  AppEntry current_;
};

// ---- Default apps --------------------------------------------------------------------------------------

struct DefaultKind {
  const char* key;
  const char* title;
  const char* description;
  QStringList mimes;  ///< The first one decides what is listed and shown.
};

const QList<DefaultKind>& defaultKinds() {
  static const QList<DefaultKind> k{
      {"browser", "Web browser", "Opens web links.", {"x-scheme-handler/http", "x-scheme-handler/https", "text/html"}},
      {"email", "Email", "Opens email links.", {"x-scheme-handler/mailto"}},
      {"text", "Text editor", "Opens plain text files.", {"text/plain"}},
      {"image", "Image viewer", "Opens pictures.", {"image/png", "image/jpeg", "image/gif", "image/webp"}},
      {"pdf", "PDF viewer", "Opens PDF documents.", {"application/pdf"}},
      {"music", "Music player", "Opens audio files.", {"audio/mpeg", "audio/flac", "audio/ogg", "audio/x-wav"}},
      {"video", "Video player", "Opens videos.", {"video/mp4", "video/x-matroska", "video/webm"}},
  };
  return k;
}

class DefaultAppsPage : public RebuildPage {
 public:
  DefaultAppsPage(ShellContext& ctx, QStringList dirs, QString userDir, QString configDir)
      : RebuildPage("Default apps", "Choose which app opens each kind of file or link."), ctx_(ctx), dirs_(std::move(dirs)), userDir_(std::move(userDir)), mime_(std::move(configDir)) {
    (void)ctx_;
    if (dirs_.isEmpty()) {
      dirs_ = defaultApplicationDirs();
      userDir_ = userApplicationsDir();
    }
    rebuild();
  }
  void refresh() override {
    rebuild();
  }

 private:
  void rebuild() {
    clearContent();
    const QList<AppEntry> apps = scanApplications(dirs_, userDir_);
    addNote("Where this applies", "Saved in " + mime_.file() + ". Apps that follow the freedesktop standard (xdg-open and most desktop software) use it.");
    for (const DefaultKind& k : defaultKinds()) {
      const QList<AppEntry> cands = MimeDefaults::candidates(k.mimes.first(), apps);
      if (cands.isEmpty()) {
        addNote(k.title, "No installed app can open this.");
        continue;
      }
      auto* box = new SettingsDropdown(host_);
      box->setObjectName(QString("default:") + k.key);
      const QString cur = mime_.defaultFor(k.mimes.first());
      bool known = false;
      for (const AppEntry& c : cands) {
        box->addChoice(c.name, c.id);
        known = known || c.id == cur;
      }
      if (!known) box->insertItem(0, "Not chosen (system decides)", QString());
      box->setValueSilently(known ? cur : QString());
      if (!known) box->setCurrentIndex(0);
      connect(box, &QComboBox::activated, this, [this, box, k, cands](int) {
        const QString id = box->value();
        if (id.isEmpty()) return;
        QString err;
        for (const QString& mime : k.mimes) {
          bool supports = false;
          for (const AppEntry& c : cands) supports = supports || (c.id == id && c.mimeTypes.contains(mime));
          if (!supports && mime != k.mimes.first()) continue;  // only types the app declares support for
          if (!mime_.setDefault(mime, id, &err)) {
            SettingsDialog::error(this, "Cannot save default app", err);
            return;
          }
        }
      });
      addRow(k.title, k.description, box);
    }
  }

  ShellContext& ctx_;
  QStringList dirs_;
  QString userDir_;
  MimeDefaults mime_;
};

// ---- Startup apps --------------------------------------------------------------------------------------

class StartupPage : public RebuildPage {
 public:
  StartupPage(ShellContext& ctx, QStringList dirs, QString userDir, Autostart autostart)
      : RebuildPage("Startup apps", "Apps that start automatically when you sign in."), ctx_(ctx), dirs_(std::move(dirs)), userDir_(std::move(userDir)), as_(std::move(autostart)) {
    if (dirs_.isEmpty()) {
      dirs_ = defaultApplicationDirs();
      userDir_ = userApplicationsDir();
    }
    rebuild();
  }
  void refresh() override { rebuild(); }

 private:
  void rebuild() {
    clearContent();
    auto* master = new SettingsToggle(host_);
    master->setObjectName("startupMaster");
    master->setCheckedSilently(ctx_.themes().config().getString("startup.run") != "0");
    connect(master, &QAbstractButton::toggled, this, [this](bool on) { ctx_.themes().setSetting("startup.run", on ? "1" : "0"); });
    addRow("Start apps at sign-in", "The SCREW OS desktop launches the enabled apps below a few seconds after you sign in.", master);

    addLabel("Startup apps");
    const auto entries = as_.list();
    if (entries.isEmpty()) addLabel("No startup apps.", "muted");
    for (const AutostartEntry& e : entries) {
      auto* box = new QWidget(host_);
      auto* hl = new QHBoxLayout(box);
      hl->setContentsMargins(0, 0, 0, 0);
      if (!e.system) {
        auto* rm = new QPushButton("Remove", box);
        rm->setObjectName("startup-remove:" + e.id);
        connect(rm, &QPushButton::clicked, this, [this, e] {
          if (!SettingsDialog::confirm(this, "Remove startup app", "Stop \"" + e.name + "\" from starting at sign-in and remove it from this list?", "Remove", true)) return;
          const QString err = as_.remove(e.id);
          if (!err.isEmpty()) SettingsDialog::error(this, "Cannot remove", err);
          rebuild();
        });
        hl->addWidget(rm);
      }
      auto* on = new SettingsToggle(box);
      on->setObjectName("startup:" + e.id);
      on->setCheckedSilently(e.enabled);
      connect(on, &QAbstractButton::toggled, this, [this, e](bool v) {
        const QString err = as_.setEnabled(e.id, v);
        if (!err.isEmpty()) {
          SettingsDialog::error(this, "Cannot change startup app", err);
          rebuild();
        }
      });
      hl->addWidget(on);
      addRow(e.name, (e.system ? "System entry  -  " : "") + e.exec, box);
    }

    addLabel("Add an app");
    const QList<AppEntry> apps = scanApplications(dirs_, userDir_);
    auto* pick = new SettingsDropdown(host_);
    pick->setObjectName("startupPick");
    QList<AppEntry> usable;
    for (const AppEntry& a : apps)
      if (!a.noDisplay && !a.hidden && Autostart::validId(a.id)) usable << a;
    std::sort(usable.begin(), usable.end(), [](const AppEntry& x, const AppEntry& y) { return x.name.toLower() < y.name.toLower(); });
    for (const AppEntry& a : usable) pick->addChoice(a.name, a.id);
    auto* add = new QPushButton("Add", host_);
    add->setObjectName("startupAdd");
    add->setEnabled(!usable.isEmpty());
    connect(add, &QPushButton::clicked, this, [this, pick, usable] {
      for (const AppEntry& a : usable)
        if (a.id == pick->value()) {
          const QString err = as_.add(a);
          if (!err.isEmpty()) SettingsDialog::error(this, "Cannot add startup app", err);
          rebuild();
          return;
        }
    });
    auto* row = new QWidget(host_);
    auto* rl = new QHBoxLayout(row);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->addWidget(pick);
    rl->addWidget(add);
    addRow("Add a startup app", usable.isEmpty() ? "No installed apps were found." : "Choose an installed app to start at sign-in.", row);
  }

  ShellContext& ctx_;
  QStringList dirs_;
  QString userDir_;
  Autostart as_;
};

}  // namespace


/// Settings > File Explorer: the same keys the Explorer itself reads ("explorer.*" in the desktop settings file). Open Explorer windows
/// follow changes immediately through ThemeManager::settingChanged.
class ExplorerPage : public RebuildPage {
 public:
  explicit ExplorerPage(ShellContext& ctx) : RebuildPage("File Explorer", "How the File Explorer starts and what it shows."), ctx_(ctx) { rebuild(); }
  void refresh() override { rebuild(); }

 private:
  bool flag(const char* key, bool def) const {
    const std::string v = ctx_.themes().config().getString(std::string("explorer.") + key);
    return v.empty() ? def : (v == "1" || v == "true");
  }
  void toggle(const QString& title, const QString& text, const char* key, bool def) {
    auto* t = new SettingsToggle(host_);
    t->setObjectName(QString("explorer:") + key);
    t->setCheckedSilently(flag(key, def));
    const std::string k = std::string("explorer.") + key;
    connect(t, &QAbstractButton::toggled, this, [this, k](bool on) { ctx_.themes().setSetting(k, on ? "1" : "0"); });
    addRow(title, text, t);
  }
  void choice(const QString& title, const QString& text, const char* key, const QString& def, const QList<QPair<QString, QString>>& options) {
    auto* box = new SettingsDropdown(host_);
    box->setObjectName(QString("explorer:") + key);
    for (const auto& o : options) box->addChoice(o.first, o.second);
    QString cur = QString::fromStdString(ctx_.themes().config().getString(std::string("explorer.") + key));
    if (cur.isEmpty()) cur = def;
    box->setValueSilently(cur);
    const std::string k = std::string("explorer.") + key;
    connect(box, &QComboBox::activated, this, [this, box, k](int) { ctx_.themes().setSetting(k, box->value().toStdString()); });
    addRow(title, text, box);
  }
  void rebuild() {
    clearContent();
    addLabel("When it opens");
    choice("Open File Explorer to", "The first location of a new window.", "openTo", "home", {{"Home", "home"}, {"This PC", "thispc"}});
    addLabel("Files and folders");
    toggle("Show hidden items", "Show files and folders whose names start with a dot.", "showHidden", false);
    toggle("Show file name extensions", "Show \".txt\", \".png\" and so on after file names.", "showExtensions", true);
    toggle("Show picture thumbnails", "Draw small previews of pictures instead of a generic icon (uses a little CPU while scrolling).", "thumbnails", true);
    choice("Default view", "How folders look in a new window.", "viewMode", "0", {{"Details", "0"}, {"List", "1"}, {"Tiles", "2"}, {"Icons", "3"}});
    toggle("Preview pane", "Keep the preview and details pane open by default.", "preview", false);
    addLabel("Safety and motion");
    toggle("Ask before moving to the Recycle Bin", "Permanent deletes always ask, this only adds a question for the Recycle Bin.", "confirmDelete", false);
    toggle("Animations", "Fades for folders, tabs, hover and selection. The desktop's Motion setting can still turn all motion off.", "animations", true);
    addLabel("Recent files");
    auto* clear = new QPushButton("Clear recent files", host_);
    clear->setObjectName("explorer:clearRecent");
    connect(clear, &QPushButton::clicked, this, [this] { ctx_.themes().setSetting("explorer.recent", ""); });
    addRow("Recent files list", "Forget the files you opened from the Explorer. Other programs' own history is not touched.", clear);
  }
  ShellContext& ctx_;
};

SettingsPage* createInstalledAppsPage(ShellContext& c, const QStringList& dirs, const QString& userDir, const QString& dpkg, const QString& apt, const QString& pkexec) {
  return new InstalledAppsPage(c, dirs, userDir, {dpkg, apt, pkexec});
}
SettingsPage* createDefaultAppsPage(ShellContext& c, const QStringList& dirs, const QString& userDir, const QString& configDir) { return new DefaultAppsPage(c, dirs, userDir, configDir); }
SettingsPage* createStartupPage(ShellContext& c, const QStringList& dirs, const QString& userDir, const QString& autostartUserDir, const QStringList& autostartSystemDirs) {
  return new StartupPage(c, dirs, userDir, Autostart(autostartUserDir, autostartSystemDirs));
}

void registerAppsPages(Catalog& c) {
  c.add({"apps.explorer", "Apps", "File Explorer", "Start location, hidden files, extensions, thumbnails and view defaults", {"files", "folders", "hidden files", "extensions", "thumbnails", "recycle bin", "preview pane", "explorer"},
         {{"Open File Explorer to", {"start", "home", "this pc"}}, {"Show hidden items", {"dotfiles"}}, {"Show file name extensions", {"suffix"}}, {"Show picture thumbnails", {"images"}},
          {"Default view", {"details", "list", "tiles", "icons"}}, {"Preview pane", {"details pane"}}, {"Ask before moving to the Recycle Bin", {"confirm delete"}}, {"Animations", {"motion"}}, {"Recent files list", {"clear history"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new ExplorerPage(ctx); }});
  c.add({"apps.installed", "Apps", "Installed apps", "Applications on this device and uninstalling them", {"programs", "software", "uninstall", "remove", "packages", "apt"},
         {{"Installed applications", {"programs", "uninstall"}}, {"Search apps", {"find app"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new InstalledAppsPage(ctx, {}, {}, {}); }});
  c.add({"apps.default", "Apps", "Default apps", "Which app opens each kind of file or link", {"default browser", "default email", "open with", "file association", "mime"},
         {{"Web browser", {"default browser", "links"}}, {"Email", {"mailto"}}, {"Text editor", {"txt"}}, {"Image viewer", {"pictures", "png", "jpg"}}, {"PDF viewer", {"pdf"}}, {"Music player", {"audio", "mp3"}}, {"Video player", {"mp4", "movies"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new DefaultAppsPage(ctx, {}, {}, {}); }});
  c.add({"apps.startup", "Apps", "Startup apps", "Apps that start when you sign in", {"autostart", "login", "boot", "launch at startup", "sign in"},
         {{"Start apps at sign-in", {"autostart", "startup"}}, {"Startup apps", {"autostart", "login items"}}, {"Add a startup app", {"autostart"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new StartupPage(ctx, {}, {}, Autostart()); }});
}

}  // namespace screw::settings
