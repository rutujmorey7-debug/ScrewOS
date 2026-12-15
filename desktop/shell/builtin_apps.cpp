#include "builtin_apps.h"
#include "settings/settings_window.h"
#include "ai_window.h"
#include "classic_apps.h"

#include <pwd.h>
#include <signal.h>
#include <unistd.h>

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFontComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "main_window.h"
#include "explorer_window.h"
#include "store_window.h"
#ifdef SCREW_HAVE_MEDIA
#include "media_window.h"
#endif
#include "view_helpers.h"
#include "ui/fluent.h"
#include "screw/core/permissions.h"
#include "screw/core/process_monitor.h"
#include "screw/core/system_info.h"
#include "screw/core/version.h"
#include "shell_context.h"

namespace screw::shell {

namespace {

QString userName(unsigned uid) {
  if (const passwd* pw = ::getpwuid(uid)) return QString::fromLocal8Bit(pw->pw_name);
  return QString::number(uid);
}

// ---- Task Manager -------------------------------------------------------------------------------

class TaskManager : public QWidget {
 public:
  explicit TaskManager(QWidget* parent = nullptr) : QWidget(parent) {
    auto* col = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    filter_ = new QLineEdit;
    filter_->setPlaceholderText("Filter by name or PID");
    summary_ = new QLabel;
    endButton_ = new QPushButton("End task");
    top->addWidget(filter_, 1);
    top->addWidget(summary_);
    top->addWidget(endButton_);
    col->addLayout(top);
    table_ = new QTableWidget(0, 6);
    table_->setHorizontalHeaderLabels({"PID", "Name", "CPU %", "Memory", "User", "State"});
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(18);  // compact classic rows
    table_->setShowGrid(false);
    table_->setAlternatingRowColors(false);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setColumnWidth(0, 70);
    table_->setColumnWidth(1, 220);
    table_->setColumnWidth(2, 70);
    table_->setColumnWidth(3, 100);
    table_->setColumnWidth(4, 110);
    col->addWidget(table_, 1);
    connect(filter_, &QLineEdit::textChanged, this, [this] { refresh(); });
    connect(endButton_, &QPushButton::clicked, this, [this] { endTask(); });
    timer_ = new QTimer(this);
    connect(timer_, &QTimer::timeout, this, [this] { refresh(); });
    timer_->start(2000);
    refresh();
  }

  void refresh() {
    auto procs = monitor_.sample();
    std::sort(procs.begin(), procs.end(), [](const core::ProcessInfo& a, const core::ProcessInfo& b) {
      return a.cpuPercent.value_or(-1) != b.cpuPercent.value_or(-1) ? a.cpuPercent.value_or(-1) > b.cpuPercent.value_or(-1) : a.rssKiB > b.rssKiB;
    });
    const QString needle = filter_->text().trimmed().toLower();
    int selectedPid = -1;
    if (auto* item = table_->currentItem()) selectedPid = table_->item(item->row(), 0)->text().toInt();
    table_->setUpdatesEnabled(false);
    table_->setRowCount(0);
    int shown = 0;
    for (const auto& p : procs) {
      const QString name = QString::fromStdString(p.name);
      if (!needle.isEmpty() && !name.toLower().contains(needle) && !QString::number(p.pid).contains(needle)) continue;
      const int row = table_->rowCount();
      table_->insertRow(row);
      auto set = [&](int col, const QString& text, Qt::Alignment al = Qt::AlignLeft | Qt::AlignVCenter) {
        auto* it = new QTableWidgetItem(text);
        it->setTextAlignment(al);
        table_->setItem(row, col, it);
      };
      set(0, QString::number(p.pid), Qt::AlignRight | Qt::AlignVCenter);
      set(1, name);
      set(2, p.cpuPercent ? QString::number(*p.cpuPercent, 'f', 1) : QString::fromUtf8("—"), Qt::AlignRight | Qt::AlignVCenter);
      set(3, QString::fromStdString(core::formatKiB(p.rssKiB)), Qt::AlignRight | Qt::AlignVCenter);
      set(4, userName(p.uid));
      set(5, QString(QChar(p.state)));
      if (p.pid == selectedPid) table_->selectRow(row);
      ++shown;
    }
    table_->setUpdatesEnabled(true);
    summary_->setText(QString("%1 of %2 processes").arg(shown).arg(procs.size()));
  }

  void endTask() {
    const int row = table_->currentRow();
    if (row < 0) return;
    const int pid = table_->item(row, 0)->text().toInt();
    const QString name = table_->item(row, 1)->text();
    if (pid == ::getpid()) {
      QMessageBox::information(this, "Task Manager", "That is the desktop itself. Use SCREW > Quit desktop.");
      return;
    }
    const auto info = [&] {
      for (const auto& p : monitor_.sample()) {
        if (p.pid == pid) return std::optional<core::ProcessInfo>(p);
      }
      return std::optional<core::ProcessInfo>();
    }();
    if (!info) {
      QMessageBox::information(this, "Task Manager", "That process has already ended.");
      return;
    }
    if (info->uid != ::geteuid() && ::geteuid() != 0) {
      QMessageBox::warning(this, "Task Manager", QString("'%1' belongs to %2. You can only end your own processes from here.").arg(name, userName(info->uid)));
      return;
    }
    if (QMessageBox::question(this, "End task", QString("Ask '%1' (PID %2) to quit?\nIt may lose unsaved work.").arg(name).arg(pid)) != QMessageBox::Yes) return;
    if (::kill(pid, SIGTERM) != 0) QMessageBox::warning(this, "Task Manager", QString("Could not signal PID %1: %2").arg(pid).arg(strerror(errno)));
    QTimer::singleShot(400, this, [this] { refresh(); });
  }

 private:
  core::ProcessMonitor monitor_;
  QLineEdit* filter_;
  QLabel* summary_;
  QPushButton* endButton_;
  QTableWidget* table_;
  QTimer* timer_;
};

// ---- About ----------------------------------------------------------------------------------------

QWidget* makeAbout() {
  auto* w = new QWidget;
  auto* col = new QVBoxLayout(w);
  col->setContentsMargins(28, 24, 28, 24);
  auto* title = new QLabel(QString("<span style='font-size:26pt;font-weight:700;letter-spacing:3px'>SCREW OS</span><br><span style='color:#FF6A38'>%1</span>")
                               .arg(core::kTagline));
  col->addWidget(title);
  const auto snap = core::collectSystemSnapshot();
  auto* info = new QLabel;
  info->setTextInteractionFlags(Qt::TextSelectableByMouse);
  QString text = QString("<p><b>Desktop version</b> %1</p>").arg(core::kVersionString);
  auto line = [&](const QString& k, const QString& v) { text += QString("<p><b>%1</b> %2</p>").arg(k, v.toHtmlEscaped()); };
  line("Computer", snap.hostname ? QString::fromStdString(*snap.hostname) : "unavailable");
  line("System", snap.os ? QString::fromStdString(snap.os->prettyName) : "unavailable");
  line("Kernel", snap.kernel ? QString::fromStdString(snap.kernel->sysname + " " + snap.kernel->release + " (" + snap.kernel->machine + ")") : "unavailable");
  line("Processor", snap.cpu ? QString::fromStdString(snap.cpu->model) + QString(" (%1 threads)").arg(snap.cpu->logicalCores) : "unavailable");
  line("Memory", snap.memory ? QString::fromStdString(core::formatKiB(snap.memory->totalKiB)) : "unavailable");
  line("Uptime", snap.uptimeSeconds ? QString::fromStdString(core::formatDuration(*snap.uptimeSeconds)) : "unavailable");
  info->setText(text);
  col->addWidget(info);
  col->addStretch(1);
  return w;
}

// ---- Appearance ------------------------------------------------------------------------------------

class AppearancePanel : public QScrollArea {
 public:
  explicit AppearancePanel(ShellContext& ctx) : ctx_(ctx) {
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    auto* host = new QWidget;
    setWidget(host);
    auto* form = new QFormLayout(host);
    form->setContentsMargins(20, 16, 20, 16);
    form->setVerticalSpacing(10);

    status_ = new QLabel;
    status_->setWordWrap(true);
    form->addRow(status_);

    preset_ = new QComboBox;
    preset_->addItems({"(custom)", "classic", "xp", "classic-dark", "contrast"});
    form->addRow("Scheme", preset_);
    mode_ = combo({"light", "dark"});
    form->addRow("Colours", mode_);
    style_ = combo({"solid", "minimal"});
    form->addRow("Controls", style_);
    accent_ = new QPushButton;
    form->addRow("Title bar / selection colour", accent_);
    wallpaper_ = new QComboBox;
    wallpaper_->addItems({"gradient:graphite", "gradient:aurora", "gradient:ember", "solid", "image…"});
    form->addRow("Wallpaper", wallpaper_);
    topBar_ = spin(22, 44);
    form->addRow("Taskbar height", topBar_);
    font_ = new QFontComboBox;
    form->addRow("Font", font_);
    fontSize_ = spin(8, 20);
    form->addRow("Font size", fontSize_);
    animations_ = new QCheckBox("Window animations (off keeps the desktop fastest)");
    form->addRow(animations_);

    auto* reset = new QPushButton("Reset appearance to defaults");
    form->addRow(reset);

    for (auto* c : {mode_, style_}) connect(c, &QComboBox::currentIndexChanged, this, [this] { apply(); });
    for (auto* sp : {topBar_, fontSize_}) connect(sp, &QSpinBox::valueChanged, this, [this] { apply(); });
    connect(animations_, &QCheckBox::toggled, this, [this] { apply(); });
    connect(font_, &QFontComboBox::currentFontChanged, this, [this] { apply(); });
    connect(preset_, &QComboBox::activated, this, [this](int) {
      desktop::Theme t;
      if (desktop::themePreset(preset_->currentText().toStdString(), t)) {
        t.fontFamily = ctx_.themes().theme().fontFamily;
        t.fontSize = ctx_.themes().theme().fontSize;
        ctx_.themes().setTheme(t);
      }
    });
    connect(accent_, &QPushButton::clicked, this, [this] {
      const QColor c = QColorDialog::getColor(QColor(QString::fromStdString(ctx_.themes().theme().accent)), this, "Accent colour");
      if (!c.isValid()) return;
      desktop::Theme t = ctx_.themes().theme();
      t.accent = c.name(QColor::HexRgb).toUpper().toStdString();
      ctx_.themes().setTheme(t);
    });
    connect(wallpaper_, &QComboBox::activated, this, [this](int) { chooseWallpaper(); });
    connect(reset, &QPushButton::clicked, this, [this] {
      ctx_.themes().setTheme(desktop::Theme{});
      ctx_.themes().setMotion(motion::MotionSettings{});
    });
    connect(&ctx_.themes(), &ThemeManager::themeChanged, this, [this] { load(); });
    connect(&ctx_.themes(), &ThemeManager::motionChanged, this, [this] { load(); });
    load();
  }

 private:
  static QComboBox* combo(const QStringList& items) {
    auto* c = new QComboBox;
    c->addItems(items);
    return c;
  }
  static QSpinBox* spin(int lo, int hi) {
    auto* s = new QSpinBox;
    s->setRange(lo, hi);
    return s;
  }
  static QDoubleSpinBox* dspin(double lo, double hi, double step) {
    auto* s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setSingleStep(step);
    s->setDecimals(2);
    return s;
  }

  void chooseWallpaper() {
    const QString text = wallpaper_->currentText();
    desktop::Theme t = ctx_.themes().theme();
    if (text.startsWith("gradient:")) {
      t.wallpaper = text.toStdString();
    } else if (text == "solid") {
      const QColor c = QColorDialog::getColor(QColor("#3A6EA5"), this, "Wallpaper colour");
      if (!c.isValid()) return load();
      t.wallpaper = "solid:" + c.name(QColor::HexRgb).toUpper().toStdString();
    } else {
      const QString file = QFileDialog::getOpenFileName(this, "Choose wallpaper", QDir::homePath() + "/Pictures", "Images (*.png *.jpg *.jpeg *.bmp *.webp)");
      if (file.isEmpty()) return load();
      t.wallpaper = "image:" + file.toStdString();
    }
    ctx_.themes().setTheme(t);
  }

  void apply() {
    if (loading_) return;
    desktop::Theme t = ctx_.themes().theme();
    t.mode = mode_->currentText() == "light" ? desktop::ThemeMode::Light : desktop::ThemeMode::Dark;
    t.style = style_->currentText() == "solid" ? desktop::SurfaceStyle::Solid : style_->currentText() == "minimal" ? desktop::SurfaceStyle::Minimal : desktop::SurfaceStyle::Glass;
    t.topBarHeight = topBar_->value();
    t.fontFamily = font_->currentFont().family().toStdString();
    t.fontSize = fontSize_->value();
    auto m = ctx_.themes().motion();
    m.enabled = animations_->isChecked();
    ctx_.themes().setMotion(m);
    ctx_.themes().setTheme(t);
  }

  void load() {
    loading_ = true;
    const desktop::Theme& t = ctx_.themes().theme();
    const auto& m = ctx_.themes().motion();
    mode_->setCurrentText(desktop::toString(t.mode));
    style_->setCurrentText(desktop::toString(t.style));
    accent_->setText(QString::fromStdString(t.accent));
    accent_->setStyleSheet(QString("QPushButton{background:%1;color:#FFFFFF;}").arg(QString::fromStdString(t.accent)));
    topBar_->setValue(t.topBarHeight);
    if (!t.fontFamily.empty()) font_->setCurrentFont(QFont(QString::fromStdString(t.fontFamily)));
    fontSize_->setValue(t.fontSize);
    animations_->setChecked(m.enabled);
    wallpaper_->setCurrentText(QString::fromStdString(t.wallpaper).startsWith("gradient:") ? QString::fromStdString(t.wallpaper)
                               : QString::fromStdString(t.wallpaper).startsWith("solid:") ? "solid" : "image…");
    QString msg;
    if (ctx_.themes().configPath().empty()) msg = "Changes apply now but are not saved (no settings file configured).";
    else msg = QString("Saved automatically to %1").arg(QString::fromStdString(ctx_.themes().configPath()));
    if (!ctx_.themes().lastError().isEmpty()) msg = "<b>Not saved:</b> " + ctx_.themes().lastError();
    if (!ctx_.themes().loadWarnings().empty()) msg += "<br>Settings file notes: " + QString::fromStdString(ctx_.themes().loadWarnings());
    status_->setText(msg);
    loading_ = false;
  }

  ShellContext& ctx_;
  bool loading_ = false;
  QLabel* status_;
  QComboBox *preset_, *mode_, *style_, *wallpaper_;
  QPushButton* accent_;
  QSpinBox *topBar_, *fontSize_;
  QCheckBox* animations_;
  QFontComboBox* font_;
};

// ---- Applications (installed ScrewAppFS apps) -----------------------------------------------------

class InstalledApps : public QWidget {
 public:
  explicit InstalledApps(ShellContext& ctx) : ctx_(ctx) {
    auto* col = new QVBoxLayout(this);
    status_ = new QLabel;
    status_->setWordWrap(true);
    col->addWidget(status_);
    list_ = new QListWidget;
    col->addWidget(list_, 1);
    details_ = new QLabel;
    details_->setWordWrap(true);
    details_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    col->addWidget(details_);
    auto* row = new QHBoxLayout;
    auto* install = new QPushButton("Install from file…");
    launch_ = new QPushButton("Open");
    pin_ = new QPushButton("Keep in dock");
    uninstall_ = new QPushButton("Uninstall…");
    for (auto* b : {install, launch_, pin_, uninstall_}) row->addWidget(b);
    col->addLayout(row);
    connect(list_, &QListWidget::currentRowChanged, this, [this] { showDetails(); });
    connect(install, &QPushButton::clicked, this, [this] { installFromFile(); });
    connect(launch_, &QPushButton::clicked, this, [this] { emit ctx_.openRequested(currentId(), {}); });
    connect(pin_, &QPushButton::clicked, this, [this] {
      QStringList pinned = ctx_.themes().dockPinned();
      const QString id = currentId();
      if (id.isEmpty()) return;
      if (pinned.contains(id)) pinned.removeAll(id);
      else pinned << id;
      ctx_.themes().setDockPinned(pinned);
      showDetails();
    });
    connect(uninstall_, &QPushButton::clicked, this, [this] { uninstallSelected(); });
    reload();
  }

 private:
  QString currentId() const {
    auto* it = list_->currentItem();
    return it ? it->data(Qt::UserRole).toString() : QString();
  }

  void reload() {
    list_->clear();
    auto* fs = ctx_.appfs();
    if (fs == nullptr) {
      status_->setText("The application filesystem is not available: " + ctx_.appfsError());
      return;
    }
    std::vector<std::string> problems;
    const auto r = fs->list_installed_apps(&problems);
    if (!r.ok()) {
      status_->setText("Cannot list applications: " + QString::fromStdString(r.error()));
      return;
    }
    QString text = r.value.empty() ? QString("No applications are installed in %1.").arg(QString::fromStdString(fs->root()))
                                   : QString("%1 installed in %2").arg(r.value.size()).arg(QString::fromStdString(fs->root()));
    text += "<br><small>There is no online catalogue yet: applications are installed from .screwapp package files.</small>";
    for (const auto& p : problems) text += "<br>Problem: " + QString::fromStdString(p).toHtmlEscaped();
    status_->setText(text);
    for (const auto& a : r.value) {
      auto* item = new QListWidgetItem(QString("%1  %2").arg(QString::fromStdString(a.manifest.name), QString::fromStdString(a.manifest.version)));
      item->setData(Qt::UserRole, QString::fromStdString(a.manifest.id));
      list_->addItem(item);
    }
    if (list_->count() > 0) list_->setCurrentRow(0);
    showDetails();
  }

  void showDetails() {
    const QString id = currentId();
    for (auto* b : {launch_, pin_, uninstall_}) b->setEnabled(!id.isEmpty());
    if (id.isEmpty() || ctx_.appfs() == nullptr) {
      details_->clear();
      return;
    }
    const auto info = ctx_.appfs()->get_app_info(id.toStdString());
    if (!info.ok()) {
      details_->setText("Cannot read this app: " + QString::fromStdString(info.error()));
      return;
    }
    const auto& a = info.value;
    auto mib = [](std::uint64_t b) { return QString::number(static_cast<double>(b) / (1024.0 * 1024.0), 'f', 1) + " MiB"; };
    QString perms;
    for (const auto& p : a.manifest.permissions) perms += QString::fromStdString(p) + (a.hasPermission(p) ? " (granted), " : " (not granted), ");
    details_->setText(QString("<b>%1</b> — %2<br>%3<br>Permissions: %4<br>Storage: app %5, data %6, config %7, cache %8 (limit %9)%10")
                          .arg(QString::fromStdString(a.manifest.name).toHtmlEscaped(), QString::fromStdString(a.manifest.id).toHtmlEscaped(),
                               QString::fromStdString(a.manifest.description).toHtmlEscaped(), perms.isEmpty() ? "none requested" : perms.chopped(2),
                               mib(a.usage.appBytes), mib(a.usage.dataBytes), mib(a.usage.configBytes), mib(a.usage.cacheBytes), mib(a.usage.quotaBytes),
                               a.system ? "<br><i>System app: cannot be uninstalled here.</i>" : ""));
    pin_->setText(ctx_.themes().dockPinned().contains(id) ? "Remove from dock" : "Keep in dock");
    uninstall_->setEnabled(!a.system);
  }

  void installFromFile() {
    auto* fs = ctx_.appfs();
    if (fs == nullptr) return;
    const QString file = QFileDialog::getOpenFileName(this, "Install application", QDir::homePath(), "SCREW packages (*.screwapp)");
    if (file.isEmpty()) return;
    packaging::Package pkg;
    if (auto s = packaging::readPackageFile(file.toStdString(), pkg); !s.isOk()) {
      QMessageBox::warning(this, "Install", "This package cannot be installed:\n" + QString::fromStdString(s.message()));
      return;
    }
    QString perms;
    for (const auto& p : pkg.manifest.permissions) {
      const auto* info = packaging::findPermission(p);
      perms += "• " + QString::fromStdString(p) + (info ? " — " + QString::fromStdString(info->description) : QString()) + "\n";
    }
    const QString question = QString("Install %1 %2 by %3?\n\nIt asks for:\n%4\nOnly 'storage' is enforced today; other permissions are recorded but not restricted by the system. Packages are not signed: install only what you trust.")
                                 .arg(QString::fromStdString(pkg.manifest.name), QString::fromStdString(pkg.manifest.version), QString::fromStdString(pkg.manifest.author),
                                      perms.isEmpty() ? "• nothing\n" : perms);
    if (QMessageBox::question(this, "Install application", question) != QMessageBox::Yes) return;
    appfs::InstallOptions opts;
    opts.grantedPermissions = pkg.manifest.permissions;
    const bool installed = fs->app_exists(pkg.manifest.id);
    const auto r = installed ? fs->update_app(pkg, opts) : fs->install_app(pkg, opts);
    if (!r.ok()) {
      QMessageBox::warning(this, "Install", "Installation failed (nothing was changed):\n" + QString::fromStdString(r.error()));
      return;
    }
    emit ctx_.notify(installed ? "Application updated" : "Application installed", QString::fromStdString(pkg.manifest.name));
    ctx_.themes().setDockPinned(ctx_.themes().dockPinned());  // refresh the dock
    reload();
  }

  void uninstallSelected() {
    auto* fs = ctx_.appfs();
    const QString id = currentId();
    if (fs == nullptr || id.isEmpty()) return;
    QMessageBox box(QMessageBox::Question, "Uninstall", QString("Uninstall %1?").arg(id), QMessageBox::NoButton, this);
    auto* keep = box.addButton("Uninstall, keep my data", QMessageBox::AcceptRole);
    auto* wipe = box.addButton("Uninstall and delete data", QMessageBox::DestructiveRole);
    box.addButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != keep && box.clickedButton() != wipe) return;
    appfs::UninstallOptions opts;
    opts.deleteData = box.clickedButton() == wipe;
    if (auto s = fs->uninstall_app(id.toStdString(), opts); !s.isOk()) {
      QMessageBox::warning(this, "Uninstall", QString::fromStdString(s.message()));
      return;
    }
    QStringList pinned = ctx_.themes().dockPinned();
    pinned.removeAll(id);
    ctx_.themes().setDockPinned(pinned);
    reload();
  }

  ShellContext& ctx_;
  QLabel* status_;
  QListWidget* list_;
  QLabel* details_;
  QPushButton *launch_, *pin_, *uninstall_;
};

}  // namespace

void registerBuiltinApps(ShellContext& ctx) {
  auto& reg = ctx.registry();
  {
    AppDescriptor a;
    a.id = "org.screwos.explorer";
    a.name = "File Explorer";
    a.glyph = "F";
    a.defaultSize = {980, 620};
    a.minimumSize = {560, 360};
    a.create = [](ShellContext& c) -> QWidget* {
      // Explorer preferences live in the desktop's settings file; the Settings > File Explorer page edits the same keys.
      static bool wired = false;
      if (!wired) {
        wired = true;
        ThemeManager* tm = &c.themes();
        explorer_app::Prefs::instance().useBackend([tm](const QString& k) { return QString::fromStdString(tm->config().getString(k.toStdString())); },
                                                   [tm](const QString& k, const QString& v) { tm->setSetting(k.toStdString(), v.toStdString()); });
        QObject::connect(tm, &ThemeManager::settingChanged, qApp, [](const QString& key) {
          if (key.startsWith("explorer.")) explorer_app::Prefs::instance().notifyChanged(key.mid(9));
        });
      }
      const QString start = c.pendingArgument.isEmpty() ? QString() : c.pendingArgument;
      auto* w = new explorer_app::ExplorerWindow(start);
      w->setProperty("screwOwnStyle", true);  // the Explorer composes its own sheet from the desktop theme
      auto sync = [w, &c] {
        const ui::Tokens t = ui::Tokens::forTheme(c.themes().effective());
        w->setTheme(explorer_app::ExplorerTheme::make(t.dark, t.accent));
        const auto& m = c.themes().motion();
        explorer_app::setMotionAllowed(m.enabled && !m.reducedMotion);
      };
      sync();
      QObject::connect(&c.themes(), &ThemeManager::themeChanged, w, sync);
      QObject::connect(&c.themes(), &ThemeManager::motionChanged, w, sync);
      explorer_app::ExplorerHost host;
      ShellContext* shellCtx = &c;
      host.openNewWindow = [shellCtx](const explorer_app::Location& l) { emit shellCtx->openRequested("org.screwos.explorer", l.toString()); };
      host.openTerminal = [shellCtx](const QString& path) { emit shellCtx->openRequested("org.screwos.terminal", path); };
      host.openSettings = [shellCtx] { emit shellCtx->openRequested("org.screwos.settings", "apps.explorer"); };
      w->setHost(host);
      w->setWindowFlags(Qt::Widget);
      return w;
    };
    reg.add(a);
  }
  {
    AppDescriptor a;
    a.id = "org.screwos.settings";
    a.name = "Settings";
    a.glyph = "S";
    a.defaultSize = {1000, 660};
    a.minimumSize = {720, 480};
    a.singleInstance = true;
    a.create = [](ShellContext& c) -> QWidget* {
      auto* w = new settings::SettingsWindow(c);
      if (!c.pendingArgument.isEmpty()) w->navigateTo(c.pendingArgument);  // e.g. "personalization.taskbar"
      return w;
    };
    reg.add(a);
  }
  {
    AppDescriptor a;
    a.id = "org.screwos.taskmanager";
    a.name = "Task Manager";
    a.glyph = "TM";
    a.defaultSize = {720, 520};
    a.singleInstance = true;
    a.create = [](ShellContext&) -> QWidget* { return new TaskManager; };
    reg.add(a);
  }
  {
    AppDescriptor a;
    a.id = "org.screwos.appearance";
    a.name = "Appearance";
    a.glyph = "A";
    a.defaultSize = {560, 680};
    a.minimumSize = {460, 360};
    a.singleInstance = true;
    a.create = [](ShellContext& c) -> QWidget* { return new AppearancePanel(c); };
    reg.add(a);
  }
  {
    AppDescriptor a;
    a.id = "org.screwos.applications";
    a.name = "Applications";
    a.glyph = "+";
    a.defaultSize = {680, 520};
    a.singleInstance = true;
    a.create = [](ShellContext& c) -> QWidget* { return new InstalledApps(c); };
    reg.add(a);
  }
  {
    AppDescriptor a;
    a.id = "org.screwos.sysinfo";
    a.name = "System Information";
    a.glyph = "i";
    a.defaultSize = {520, 420};
    a.resizable = false;
    a.singleInstance = true;
    a.pinnedByDefault = false;
    a.create = [](ShellContext&) -> QWidget* { return makeAbout(); };
    reg.add(a);
  }
  {
    AppDescriptor a;
    a.id = "org.screwos.store";
    a.name = "SCREW PLAY STORE";
    a.glyph = "PS";
    a.defaultSize = {1100, 700};
    a.minimumSize = {760, 480};
    a.singleInstance = true;
    a.create = [](ShellContext& c) -> QWidget* {
      appfs::ScrewAppFS* fs = c.appfs();
      if (!fs) {
        auto* l = new QLabel("The application store needs the SCREW application storage, which could not be opened:\n" + c.appfsError());
        l->setAlignment(Qt::AlignCenter);
        l->setWordWrap(true);
        return l;
      }
      auto* w = new store_ui::StoreWindow(fs);
      w->setProperty("screwOwnStyle", true);
      auto sync = [w, &c] { w->setSystemDark(ui::Tokens::forTheme(c.themes().effective()).dark); };
      sync();
      QObject::connect(&c.themes(), &ThemeManager::themeChanged, w, sync);
      w->setWindowFlags(Qt::Widget);
      return w;
    };
    reg.add(a);
  }
#ifdef SCREW_HAVE_MEDIA
  {
    AppDescriptor a;
    a.id = "org.screwos.mediaplayer";
    a.name = "SCREW Media Player";
    a.glyph = "MP";
    a.defaultSize = {1100, 700};
    a.minimumSize = {820, 520};
    a.singleInstance = true;
    a.create = [](ShellContext& c) -> QWidget* {
      auto* w = new media_ui::MediaWindow;
      w->setProperty("screwOwnStyle", true);
      auto sync = [w, &c] { w->setSystemDark(ui::Tokens::forTheme(c.themes().effective()).dark); };
      sync();
      QObject::connect(&c.themes(), &ThemeManager::themeChanged, w, sync);
      w->setNotifier([&c](const QString& title, const QString& body) { c.notify(title, body); });
      w->listenForCommands();  // media keys and "open with" from File Manager reach this window
      if (!c.pendingArgument.isEmpty()) QTimer::singleShot(0, w, [w, arg = c.pendingArgument] { w->openPaths({arg}); });
      return w;
    };
    reg.add(a);
  }
#endif
  {
    AppDescriptor a;
    a.id = "org.screwos.ai";
    a.name = "SCREW AI";
    a.glyph = "AI";
    a.defaultSize = {640, 460};
    a.minimumSize = {460, 340};
    a.singleInstance = true;
    a.create = [](ShellContext& c) -> QWidget* { return createAiWindow(c); };
    reg.add(a);
  }
  {
    AppDescriptor a;
    a.id = "org.screwos.notepad";
    a.name = "Notepad";
    a.defaultSize = {560, 400};
    a.create = [](ShellContext& c) -> QWidget* { return createNotepad(c, c.pendingArgument); };
    reg.add(a);
  }
  {
    AppDescriptor a;
    a.id = "org.screwos.calculator";
    a.name = "Calculator";
    a.defaultSize = {250, 320};
    a.minimumSize = {230, 300};
    a.resizable = false;
    a.singleInstance = true;
    a.create = [](ShellContext& c) -> QWidget* { return createCalculator(c); };
    reg.add(a);
  }
  {
    AppDescriptor a;
    a.id = "org.screwos.paint";
    a.name = "Paint";
    a.defaultSize = {720, 540};
    a.create = [](ShellContext& c) -> QWidget* { return createPaint(c, c.pendingArgument); };
    reg.add(a);
  }
  {
    AppDescriptor a;
    a.id = "org.screwos.terminal";
    a.name = "Terminal";
    a.defaultSize = {640, 400};
    a.create = [](ShellContext& c) -> QWidget* { return createTerminal(c); };
    reg.add(a);
  }
}

}  // namespace screw::shell
