#include <algorithm>
#include <cstdint>
// System pages: About, Storage, Notifications, Clipboard. Everything shown comes from the running system or the saved settings.
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QVBoxLayout>

#include "../shell_context.h"
#include "../theme_manager.h"
#include "settings_components.h"
#include "settings_pages.h"
#include "settings_storage.h"
#include "settings_sysinfo.h"

namespace screw::settings {

using shell::ShellContext;

namespace {

QString orUnknown(const QString& s) { return s.isEmpty() ? QString("Unknown") : s; }

// ---- About --------------------------------------------------------------------------------------------

class AboutPage : public SettingsPage {
 public:
  explicit AboutPage(ShellContext&) : SettingsPage("About", "Information about this computer and the operating system. Read from the running system.") {
    addSection("Device");
    device_ = new DeviceInformationCard("Device specifications", widget());
    addCard(device_);
    addSection("Operating system");
    os_ = new DeviceInformationCard("System software", widget());
    addCard(os_);
    auto* copy = new QPushButton("Copy", widget());
    copy->setObjectName("copySpecs");
    addSetting("Copy specifications", "Puts the device and system information on the clipboard.", copy);
    QObject::connect(copy, &QPushButton::clicked, copy, [this] { QApplication::clipboard()->setText(plainText()); });
    fill();
  }
  void refresh() override {
    device_->setValue("Uptime", orUnknown(sysinfo::formatDuration(sysinfo::uptimeSeconds())));
    device_->setValue("Memory available", sysinfo::memAvailableKb() > 0 ? sysinfo::formatBytes(sysinfo::memAvailableKb() * 1024) : "Unknown");
  }

 private:
  void fill() {
    device_->addRow("Device name", orUnknown(sysinfo::hostName()));
    const int threads = sysinfo::cpuThreads();
    const QString cpu = sysinfo::cpuModel();
    device_->addRow("Processor", cpu.isEmpty() ? "Unknown" : QString("%1 (%2 thread%3)").arg(cpu).arg(threads).arg(threads == 1 ? "" : "s"));
    device_->addRow("Installed memory", sysinfo::memTotalKb() > 0 ? sysinfo::formatBytes(sysinfo::memTotalKb() * 1024) : "Unknown");
    device_->addRow("Memory available", "");
    device_->addRow("System type", orUnknown(sysinfo::architecture()));
    device_->addRow("Uptime", "");
    os_->addRow("Edition", orUnknown(sysinfo::prettyOsName()));
    os_->addRow("Version", orUnknown(sysinfo::osVersionId()));
    os_->addRow("Kernel", orUnknown(sysinfo::kernelRelease()));
    os_->addRow("Desktop", "SCREW OS desktop shell");
    refresh();
  }
  QString plainText() const {
    QStringList out;
    for (auto* card : {device_, os_}) {
      for (auto* v : card->findChildren<QLabel*>("infoValue")) out << v->property("infoKey").toString() + ": " + v->text();
    }
    return out.join('\n');
  }
  DeviceInformationCard* device_;
  DeviceInformationCard* os_;
};

// ---- Storage ------------------------------------------------------------------------------------------

class StoragePage : public SettingsPage {
 public:
  explicit StoragePage(ShellContext& ctx)
      : SettingsPage("Storage", "Disk usage, temporary files and the largest files in your home folder. Nothing is deleted without asking."), ctx_(ctx) {
    addSection("Drives");
    drivesHost_ = new QWidget(widget());
    drivesLayout_ = new QVBoxLayout(drivesHost_);
    drivesLayout_->setContentsMargins(0, 0, 0, 0);
    addCard(drivesHost_);

    addSection("Temporary files");
    thumbs_ = addSetting("Thumbnail cache", "", cleanThumbs());
    trash_ = addSetting("Trash", "", cleanTrash());
    cacheInfo_ = addSetting("Application cache", "Shown for information; applications manage it themselves.", nullptr);

    addSection("Large files");
    scanBtn_ = new QPushButton("Find large files", widget());
    scanBtn_->setObjectName("scanLarge");
    addSetting("Largest files in your home folder", "Looks for files of 50 MB or more. The search is limited in depth and time, so it may not cover everything.", scanBtn_);
    resultsHost_ = new QWidget(widget());
    resultsLayout_ = new QVBoxLayout(resultsHost_);
    resultsLayout_->setContentsMargins(0, 0, 0, 0);
    resultsLayout_->setSpacing(4);
    addCard(resultsHost_);
    connect(scanBtn_, &QPushButton::clicked, this, [this] { startScan(); });
    connect(&scan_, &storage::LargeFileScan::finished, this, [this] { showResults(); });
    refresh();
  }

  void refresh() override {
    while (QLayoutItem* it = drivesLayout_->takeAt(0)) {
      if (QWidget* w = it->widget()) {
        w->hide();
        w->deleteLater();
      }
      delete it;
    }
    int shown = 0;
    for (const QStorageInfo& v : QStorageInfo::mountedVolumes()) {
      if (!v.isValid() || !v.isReady() || v.bytesTotal() <= 0) continue;
      const QString dev = QString::fromLocal8Bit(v.device());
      const bool real = dev.startsWith("/dev/") && !dev.startsWith("/dev/loop");
      if (!real && v.rootPath() != "/") continue;
      const qint64 used = v.bytesTotal() - v.bytesAvailable();
      const int pct = static_cast<int>(100.0 * used / v.bytesTotal());
      drivesLayout_->addWidget(new UsageBar(QString("%1  (%2, %3)").arg(v.rootPath(), QString::fromLatin1(v.fileSystemType()), dev),
                                            QString("%1 used of %2 - %3 free").arg(sysinfo::formatBytes(used), sysinfo::formatBytes(v.bytesTotal()), sysinfo::formatBytes(v.bytesAvailable())),
                                            pct, drivesHost_));
      ++shown;
    }
    if (shown == 0) drivesLayout_->addWidget(new QLabel("No drives could be read.", drivesHost_));
    updateTemp();
  }

  // Test hooks.
  QPushButton* scanButton() const { return scanBtn_; }
  bool scanning() const { return scan_.running(); }
  int largeFileRows() const { return resultsHost_->findChildren<QPushButton*>("showFile").size(); }
  QString homeRoot() const { return home_; }
  void setHomeForTest(const QString& home) {
    home_ = home;
    updateTemp();
  }
  QPushButton* thumbButton() const { return thumbBtn_; }
  QPushButton* trashButton() const { return trashBtn_; }

 private:
  QString home() const { return home_.isEmpty() ? QDir::homePath() : home_; }
  QWidget* cleanThumbs() {
    thumbBtn_ = new QPushButton("Clean up", widget());
    thumbBtn_->setObjectName("cleanThumbs");
    connect(thumbBtn_, &QPushButton::clicked, this, [this] { clean(home() + "/.cache/thumbnails", "thumbnail cache"); });
    return thumbBtn_;
  }
  QWidget* cleanTrash() {
    trashBtn_ = new QPushButton("Empty Trash", widget());
    trashBtn_->setObjectName("emptyTrash");
    connect(trashBtn_, &QPushButton::clicked, this, [this] {
      if (!SettingsDialog::confirm(this, "Empty Trash", "All items in the Trash will be permanently deleted. This cannot be undone.", "Empty Trash", true)) return;
      QString err;
      const QString base = home() + "/.local/share/Trash";
      for (const char* sub : {"/files", "/info"}) {
        if (QDir(base + sub).exists() && storage::cleanContents(base + sub, home(), &err) < 0) {
          SettingsDialog::error(this, "Could not empty Trash", err);
          break;
        }
      }
      updateTemp();
    });
    return trashBtn_;
  }
  void clean(const QString& dir, const QString& what) {
    if (!QDir(dir).exists()) return;
    if (!SettingsDialog::confirm(this, "Clean " + what, QString("The contents of %1 will be deleted. Applications rebuild this automatically.").arg(dir), "Delete", true)) return;
    QString err;
    const qint64 freed = storage::cleanContents(dir, home(), &err);
    if (freed < 0) SettingsDialog::error(this, "Could not clean " + what, err);
    updateTemp();
  }
  void updateTemp() {
    auto sizeText = [](const QString& dir) {
      if (!QDir(dir).exists()) return QString("0 B");
      bool trunc = false;
      const qint64 s = storage::dirSize(dir, 100000, &trunc);
      return sysinfo::formatBytes(s) + (trunc ? "+" : "");
    };
    const QString thumbDir = home() + "/.cache/thumbnails", trashDir = home() + "/.local/share/Trash/files";
    thumbs_->setDescription(sizeText(thumbDir) + " in " + thumbDir);
    trash_->setDescription(sizeText(trashDir) + " in the Trash");
    cacheInfo_->setDescription(sizeText(home() + "/.cache") + " in ~/.cache (applications manage it themselves).");
    thumbBtn_->setEnabled(QDir(thumbDir).exists());
    trashBtn_->setEnabled(QDir(trashDir).exists());
  }
  void startScan() {
    scanBtn_->setEnabled(false);
    scanBtn_->setText("Searching...");
    scan_.start(home());
  }
  void showResults() {
    scanBtn_->setEnabled(true);
    scanBtn_->setText("Find large files");
    while (QLayoutItem* it = resultsLayout_->takeAt(0)) {
      if (QWidget* w = it->widget()) {
        w->hide();
        w->deleteLater();
      }
      delete it;
    }
    if (scan_.results().isEmpty()) {
      auto* l = new QLabel(QString("No files of 50 MB or more found%1.").arg(scan_.hitLimit() ? " in the part of the folder that was searched" : ""), resultsHost_);
      l->setObjectName("muted");
      resultsLayout_->addWidget(l);
    }
    for (const auto& f : scan_.results()) {
      auto* row = new QWidget(resultsHost_);
      auto* rl = new QHBoxLayout(row);
      rl->setContentsMargins(0, 0, 0, 0);
      auto* name = new QLabel(QString("%1  -  %2").arg(sysinfo::formatBytes(f.size), f.path), row);
      name->setTextInteractionFlags(Qt::TextSelectableByMouse);
      auto* show = new QPushButton("Show in Files", row);
      show->setObjectName("showFile");
      const QString folder = QFileInfo(f.path).absolutePath();
      connect(show, &QPushButton::clicked, show, [this, folder] { emit ctx_.openRequested("org.screwos.explorer", folder); });
      rl->addWidget(name, 1);
      rl->addWidget(show);
      resultsLayout_->addWidget(row);
    }
    if (scan_.hitLimit()) {
      auto* l = new QLabel("The search stopped at its limit; larger folders may contain more.", resultsHost_);
      l->setObjectName("muted");
      resultsLayout_->addWidget(l);
    }
  }

  ShellContext& ctx_;
  QString home_;
  QWidget *drivesHost_, *resultsHost_;
  QVBoxLayout *drivesLayout_, *resultsLayout_;
  SettingsCard *thumbs_, *trash_, *cacheInfo_;
  QPushButton *scanBtn_, *thumbBtn_ = nullptr, *trashBtn_ = nullptr;
  storage::LargeFileScan scan_;
};

// ---- Notifications ------------------------------------------------------------------------------------

class NotificationsPage : public SettingsPage {
 public:
  explicit NotificationsPage(ShellContext& ctx) : SettingsPage("Notifications", "Choose how notifications from the desktop and its apps are shown."), ctx_(ctx) {
    dnd_ = new SettingsToggle(widget());
    dnd_->setObjectName("dndToggle");
    addSetting("Do not disturb", "Stops pop-ups. Notifications still collect in the notification center.", dnd_);
    duration_ = new SettingsSlider(2, 30, " s", widget());
    duration_->setObjectName("popupDuration");
    addSetting("Pop-up duration", "How long a notification pop-up stays on screen.", duration_);
    auto* clear = new QPushButton("Clear all", widget());
    clear->setObjectName("clearNotifications");
    addSetting("Notification history", "Removes every notification from the notification center.", clear);
    connect(dnd_, &QAbstractButton::toggled, this, [this](bool on) { ctx_.themes().setSetting("notify.dnd", on ? "1" : "0"); });
    connect(duration_, &SettingsSlider::valueChanged, this, [this](int v) { ctx_.themes().setSetting("notify.timeout", std::to_string(v)); });
    connect(clear, &QPushButton::clicked, this, [this] {
      if (SettingsDialog::confirm(this, "Clear notifications", "Every notification in the notification center will be removed.", "Clear", true)) emit ctx_.notificationsClearRequested();
    });
    refresh();
  }
  void refresh() override {
    dnd_->setCheckedSilently(ctx_.themes().config().getString("notify.dnd") == "1");
    duration_->setValueSilently(static_cast<int>(std::clamp<std::int64_t>(ctx_.themes().config().getInt("notify.timeout", 5), 2, 30)));
  }

 private:
  ShellContext& ctx_;
  SettingsToggle* dnd_;
  SettingsSlider* duration_;
};

// ---- Clipboard ----------------------------------------------------------------------------------------

class ClipboardPage : public SettingsPage {
 public:
  explicit ClipboardPage(ShellContext& ctx) : SettingsPage("Clipboard", "Clipboard history for the taskbar (Meta+V). Stays on this computer."), ctx_(ctx) {
    enabled_ = new SettingsToggle(widget());
    enabled_->setObjectName("clipboardToggle");
    addSetting("Clipboard history", "Remember recent copied text. Kept in memory only and forgotten when the desktop restarts. Password-manager copies and password-like text are never recorded.", enabled_);
    max_ = new SettingsSlider(5, 100, "", widget());
    max_->setObjectName("clipboardMax");
    addSetting("Items to remember", "The oldest items are dropped first.", max_);
    auto* clear = new QPushButton("Clear", widget());
    clear->setObjectName("clearClipboard");
    addSetting("Clear clipboard history", "Forgets everything recorded so far.", clear);
    connect(enabled_, &QAbstractButton::toggled, this, [this](bool on) { ctx_.themes().setSetting("clipboard.enabled", on ? "1" : "0"); });
    connect(max_, &SettingsSlider::valueChanged, this, [this](int v) { ctx_.themes().setSetting("clipboard.max", std::to_string(v)); });
    connect(clear, &QPushButton::clicked, this, [this] {
      if (SettingsDialog::confirm(this, "Clear clipboard history", "All remembered clipboard items will be forgotten.", "Clear", true)) emit ctx_.clipboardClearRequested();
    });
    refresh();
  }
  void refresh() override {
    enabled_->setCheckedSilently(ctx_.themes().config().getString("clipboard.enabled") != "0");
    max_->setValueSilently(static_cast<int>(std::clamp<std::int64_t>(ctx_.themes().config().getInt("clipboard.max", 25), 5, 100)));
  }

 private:
  ShellContext& ctx_;
  SettingsToggle* enabled_;
  SettingsSlider* max_;
};

}  // namespace

void registerSystemPages(Catalog& c) {
  c.add({"system.notifications", "System", "Notifications", "Pop-ups, do not disturb and history", {"alerts", "messages", "toast"},
         {{"Do not disturb", {"quiet", "mute", "silence", "focus"}}, {"Pop-up duration", {"timeout", "seconds"}}, {"Notification history", {"clear"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new NotificationsPage(ctx); }});
  c.add({"system.storage", "System", "Storage", "Disk usage, temporary files, large files", {"disk", "space", "drive", "cleanup", "trash", "cache", "partition"},
         {{"Drives", {"disk usage", "partitions", "free space"}}, {"Thumbnail cache", {"temporary files"}}, {"Trash", {"empty", "delete"}}, {"Largest files in your home folder", {"large files", "big files"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new StoragePage(ctx); }});
  c.add({"system.clipboard", "System", "Clipboard", "Clipboard history", {"copy", "paste", "history"},
         {{"Clipboard history", {"copy", "paste"}}, {"Items to remember", {"limit"}}, {"Clear clipboard history", {}}},
         [](ShellContext& ctx) -> SettingsPage* { return new ClipboardPage(ctx); }});
  c.add({"system.about", "System", "About", "Device and operating system information", {"version", "kernel", "cpu", "memory", "ram", "hostname", "device name", "specs"},
         {{"Device specifications", {"processor", "memory", "ram", "cpu"}}, {"System software", {"kernel", "version", "edition"}}, {"Copy specifications", {}}},
         [](ShellContext& ctx) -> SettingsPage* { return new AboutPage(ctx); }});
}

}  // namespace screw::settings
