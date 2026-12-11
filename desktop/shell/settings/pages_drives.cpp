// Settings > System > Drives and filesystems: real drive list (lsblk), usage, mount/unmount through the privileged helper.
// There is no format/erase/partition control anywhere: an unrecognised partition is only reported.
#include <QCheckBox>
#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>

#include "../shell_context.h"
#include "../tool_runner.h"
#include "dev_tools.h"
#include "drives.h"
#include "page_helpers.h"
#include "settings_catalog.h"
#include "settings_pages.h"

namespace screw::settings {
using shell::ShellContext;
namespace {

QString userMediaRoot() {
  const QString u = qEnvironmentVariable("USER").isEmpty() ? qEnvironmentVariable("LOGNAME") : qEnvironmentVariable("USER");
  return "/media/" + u + "/";
}

class DrivesPage : public RebuildPage {
 public:
  explicit DrivesPage(ShellContext& ctx)
      : RebuildPage("Drives and filesystems", "Internal and removable drives. Mounting needs administrator permission; nothing is ever formatted or erased by SCREW OS."), ctx_(ctx) {
    (void)ctx_;
    admin_ = new AdminClient(this);
    connect(admin_, &AdminClient::output, this, [this](const QString& l) {
      if (l.startsWith("MOUNTED ")) lastMount_ = l.mid(8).trimmed();
    });
    connect(admin_, &AdminClient::finished, this, [this](bool ok, const QString& msg) {
      busy_ = false;
      status_ = ok ? (pendingUnmount_ ? "Drive unmounted. It is safe to remove it." : "Drive mounted" + (lastMount_.isEmpty() ? QString() : " at " + lastMount_) + ".") : msg;
      statusOk_ = ok;
      if (!ok) SettingsDialog::error(this, "Drives", msg);
      pendingUnmount_ = false;
      load();
    });
    load();
  }
  void refresh() override {
    if (!busy_) load();
  }

 private:
  void load() {
    shell::runTool(this, QStandardPaths::findExecutable("lsblk"), lsblkArgs(), 15000, [this](const shell::ToolResult& r) {
      if (!r.started) { vols_.clear(); error_ = "lsblk is not available, so drives cannot be listed."; }
      else if (!r.ok) { vols_.clear(); error_ = "The drive list could not be read: " + r.error; }
      else { error_.clear(); vols_ = parseLsblk(r.output.toUtf8(), &error_); }
      build();
    });
  }

  void build() {
    clearContent();
    const QString procFs = readProcFilesystems();
    const bool ntfs3g = ntfs3gInstalled();
    if (!status_.isEmpty()) {
      auto* l = addLabel((statusOk_ ? "✔ " : "✖ ") + status_, "sectionText");
      l->setStyleSheet(statusOk_ ? "color:#3fb950;" : "color:#f85149;");
    }
    auto* refreshBtn = new QPushButton("Refresh", host_);
    connect(refreshBtn, &QPushButton::clicked, this, [this] { if (!busy_) load(); });
    addRow("Drive list", "Read from the system when this page opens and after each action; it does not poll in the background.", refreshBtn);
    if (!error_.isEmpty()) { addNote("Drives unavailable", error_); return; }
    int shown = 0;
    for (const Volume& v : vols_) {
      if (v.type == "disk" && v.fstype.isEmpty() && v.mountpoints.isEmpty() && v.size == 0) continue;
      ++shown;
      const FsSupport sup = fsSupport(v.fstype, procFs, ntfs3g);
      QStringList info;
      info << v.path + (v.model.isEmpty() ? QString() : "  •  " + v.model) + (v.removable || v.hotplug ? "  •  removable" : "");
      info << sup.display + (v.size > 0 ? "  •  " + humanSize(v.size) : QString()) + (v.used >= 0 && v.size > 0 ? "  •  " + humanSize(v.used) + " used, " + humanSize(v.avail) + " free" : QString());
      if (v.uuid.size()) info << "UUID " + v.uuid;
      QStorageInfo qs;
      if (v.mounted()) {
        info << "Mounted at " + v.mountpoints.join(", ");
        qs = QStorageInfo(v.mountpoints.first());
        const bool writable = !qs.isReadOnly() && QFileInfo(v.mountpoints.first()).isWritable();
        info << (writable ? "You can write to this drive." : (qs.isReadOnly() ? "Mounted read-only." : "Your user cannot write here (ownership comes from the drive)."));
      }
      auto* ctl = new QWidget(host_);
      auto* h = new QHBoxLayout(ctl);
      h->setContentsMargins(0, 0, 0, 0);
      if (v.system) {
        h->addWidget(new QLabel("In use by the system", ctl));
      } else if (!sup.mountable) {
        info << sup.driverNote;
      } else if (!sup.driver) {
        info << sup.driverNote;
        if (!sup.installSet.isEmpty()) {
          auto* b = new QPushButton("Install driver…", ctl);
          b->setEnabled(!busy_);
          connect(b, &QPushButton::clicked, this, [this, sup] {
            if (busy_) return;
            if (!SettingsDialog::confirm(this, "Install driver", "Install the " + sup.display + " driver from Ubuntu's repositories? You will be asked for your password.", "Install")) return;
            start("pkg-install", {sup.installSet}, false);
          });
          h->addWidget(b);
        }
      } else if (v.mounted()) {
        info << sup.permissionNote;
        const QString mp = v.mountpoints.first();
        auto* open = new QPushButton("Open", ctl);
        connect(open, &QPushButton::clicked, this, [mp] { QDesktopServices::openUrl(QUrl::fromLocalFile(mp)); });
        h->addWidget(open);
        if (mp.startsWith(userMediaRoot())) {
          auto* um = new QPushButton("Unmount", ctl);
          um->setEnabled(!busy_);
          connect(um, &QPushButton::clicked, this, [this, mp] {
            if (busy_) return;
            start("umount", {mp}, true);
          });
          h->addWidget(um);
        } else {
          h->addWidget(new QLabel("Mounted by the system", ctl));
        }
      } else {
        info << sup.permissionNote;
        QCheckBox* rw = nullptr;
        if (v.fstype == "ntfs") {
          rw = new QCheckBox("Allow writing", ctl);
          rw->setToolTip("NTFS drives are mounted read-only by default. If Windows was hibernated or shut down with Fast Startup, writing can corrupt the drive.");
          h->addWidget(rw);
        }
        auto* mt = new QPushButton("Mount", ctl);
        mt->setEnabled(!busy_ && !v.readOnly);
        if (v.readOnly) mt->setToolTip("This device is read-only.");
        connect(mt, &QPushButton::clicked, this, [this, v, rw] {
          if (busy_) return;
          QStringList args{v.path};
          if (rw != nullptr && rw->isChecked()) {
            if (!SettingsDialog::confirm(this, "Allow writing to NTFS", "Write access to " + v.title() + " can corrupt the drive if Windows was hibernated or used Fast Startup. Windows partitions are safest read-only.\n\nMount with write access anyway?", "Mount read-write", true)) return;
            args << "rw";
          } else if (v.fstype == "ntfs") {
            args << "ro";
          }
          start("mount", args, false);
        });
        h->addWidget(mt);
      }
      auto* card = addRow(v.title() + (v.size > 0 ? "  (" + humanSize(v.size) + ")" : QString()), info.join("\n"), ctl);
      (void)card;
    }
    if (shown == 0) addNote("No drives found", "The system reported no partitions or removable drives.");
  }

  void start(const QString& op, const QStringList& args, bool unmount) {
    busy_ = true;
    pendingUnmount_ = unmount;
    lastMount_.clear();
    status_ = "Working…";
    statusOk_ = true;
    build();
    if (!admin_->run(op, args)) { busy_ = false; status_ = "Another administrative action is already running."; statusOk_ = false; build(); }
  }

  ShellContext& ctx_;
  AdminClient* admin_;
  QList<Volume> vols_;
  QString error_, status_, lastMount_;
  bool statusOk_ = true, busy_ = false, pendingUnmount_ = false;
};

}  // namespace

void registerDrivePages(Catalog& c) {
  c.add({"system.drives", "System", "Drives and filesystems", "Mount, unmount and inspect internal and USB drives", {"usb", "ntfs", "ext4", "btrfs", "xfs", "fat32", "exfat", "mount", "unmount", "eject", "partition", "filesystem", "removable", "windows partition"},
         {{"Drives", {"disks"}}, {"Mount", {"unmount"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new DrivesPage(ctx); }});
}

}  // namespace screw::settings
