// Drive detection and mount/unmount end to end: parsing of lsblk output (real and hand-written), filesystem support rules, and a real
// loop-device round trip through AdminClient -> screw-admin-helper when run as root (otherwise reported SKIPPED).
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <unistd.h>

#include "settings/dev_tools.h"
#include "settings/drives.h"
#include "test_framework.h"

using namespace screw::settings;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_drives";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  (void)a;
}
QByteArray lsblk() {
  QProcess p;
  p.start("lsblk", lsblkArgs());
  p.waitForFinished(15000);
  return p.readAllStandardOutput();
}
Volume find(const QList<Volume>& v, const QString& path) {
  for (const Volume& x : v)
    if (x.path == path) return x;
  return {};
}
}  // namespace

SCREW_TEST(real_lsblk_output_parses_into_sane_volumes) {
  ensureApp();
  QString err;
  const QList<Volume> v = parseLsblk(lsblk(), &err);
  CHECK(err.isEmpty());
  for (const Volume& x : v) {
    CHECK(x.path.startsWith("/dev/"));
    CHECK(!x.name.startsWith("zram"));
    CHECK(x.size >= 0);
  }
  CHECK(parseLsblk("not json", &err).isEmpty() && !err.isEmpty());
}

SCREW_TEST(handwritten_layout_marks_system_swap_and_unknown_partitions) {
  ensureApp();
  // Synthetic JSON in lsblk's format (a laptop with Linux + Windows + a USB stick + zram).
  const QByteArray json = R"({"blockdevices":[
   {"name":"nvme0n1","path":"/dev/nvme0n1","type":"disk","fstype":null,"size":512110190592,"model":"Fake NVMe","rm":false,"ro":false,"hotplug":false,"mountpoints":[null],
    "children":[
      {"name":"nvme0n1p1","path":"/dev/nvme0n1p1","type":"part","fstype":"vfat","label":"ESP","size":536870912,"mountpoints":["/boot/efi"],"rm":false,"ro":false,"pkname":"nvme0n1"},
      {"name":"nvme0n1p2","path":"/dev/nvme0n1p2","type":"part","fstype":"ext4","size":300000000000,"fsused":100000000000,"fsavail":200000000000,"mountpoints":["/"],"pkname":"nvme0n1"},
      {"name":"nvme0n1p3","path":"/dev/nvme0n1p3","type":"part","fstype":"ntfs","label":"Windows","size":200000000000,"mountpoints":[null],"pkname":"nvme0n1"},
      {"name":"nvme0n1p4","path":"/dev/nvme0n1p4","type":"part","fstype":"swap","size":8000000000,"mountpoints":["[SWAP]"],"pkname":"nvme0n1"},
      {"name":"nvme0n1p5","path":"/dev/nvme0n1p5","type":"part","fstype":null,"size":1000000000,"mountpoints":[null],"pkname":"nvme0n1"}]},
   {"name":"sda","path":"/dev/sda","type":"disk","fstype":null,"size":32000000000,"rm":true,"hotplug":true,"mountpoints":[null],
    "children":[{"name":"sda1","path":"/dev/sda1","type":"part","fstype":"exfat","label":"USB STICK","size":32000000000,"mountpoints":["/media/alice/USB_STICK"],"rm":true,"hotplug":true,"pkname":"sda"}]},
   {"name":"zram0","path":"/dev/zram0","type":"disk","fstype":"swap","size":4000000000,"mountpoints":["[SWAP]"]},
   {"name":"sr0","path":"/dev/sr0","type":"rom","fstype":"iso9660","label":"SCREW_OS","size":800000000,"mountpoints":["/run/live/medium"]}
  ]})";
  QString err;
  const QList<Volume> v = parseLsblk(json, &err);
  CHECK(err.isEmpty());
  CHECK(find(v, "/dev/nvme0n1").path.isEmpty());  // a disk with a partition table is only a container
  CHECK(find(v, "/dev/zram0").path.isEmpty());
  CHECK(find(v, "/dev/nvme0n1p1").system && find(v, "/dev/nvme0n1p2").system && find(v, "/dev/nvme0n1p4").system);
  CHECK(find(v, "/dev/sr0").system);  // the live medium
  const Volume win = find(v, "/dev/nvme0n1p3");
  CHECK(!win.system && !win.mounted() && win.fstype == "ntfs" && win.label == "Windows" && win.parentDisk == "nvme0n1");
  const Volume usb = find(v, "/dev/sda1");
  CHECK(!usb.system && usb.mounted() && usb.removable && usb.mountpoints.first() == "/media/alice/USB_STICK");
  CHECK(find(v, "/dev/nvme0n1p5").fstype.isEmpty() && !find(v, "/dev/nvme0n1p5").system);
  CHECK(find(v, "/dev/nvme0n1p2").used == 100000000000LL);
}

SCREW_TEST(filesystem_support_depends_on_drivers_actually_present) {
  ensureApp();
  const QString fs = "nodev\tsysfs\n\text4\n\txfs\nnodev\tfuse\n";  // no vfat, exfat, btrfs, ntfs3
  CHECK(fsSupport("ext4", fs, false).driver && fsSupport("ext4", fs, false).mountable);
  CHECK(fsSupport("xfs", fs, false).driver);
  CHECK(!fsSupport("btrfs", fs, false).driver && !fsSupport("btrfs", fs, false).driverNote.isEmpty());
  CHECK(!fsSupport("vfat", fs, false).driver && !fsSupport("exfat", fs, false).driver);
  const FsSupport n1 = fsSupport("ntfs", fs, false);
  CHECK(n1.mountable && !n1.driver && n1.installSet == "ntfs3g");  // the UI offers the driver install, not a fake mount
  CHECK(fsSupport("ntfs", fs, true).driver);
  CHECK(fsSupport("ntfs", fs + "\tntfs3\n", false).driver);
  const FsSupport unk = fsSupport("", fs, true);
  CHECK(!unk.mountable && unk.driverNote.contains("never formats"));
  CHECK(!fsSupport("iso9660", fs, true).mountable);
  CHECK(fsSupport("vfat", fs + "\tvfat\n", false).permissionNote.contains("belong to you"));
  CHECK(fsSupport("ext4", fs, false).permissionNote.contains("stored on the drive"));
}

SCREW_TEST(loop_device_round_trip_through_admin_client) {
  ensureApp();
  const QString helper = qEnvironmentVariable("SCREW_ADMIN_HELPER_BIN");
  if (helper.isEmpty() || geteuid() != 0) { printf("  SKIPPED: needs root and the helper path\n"); return; }
  QTemporaryDir d;
  const QString img = d.path() + "/t.img";
  QProcess p;
  p.start("truncate", {"-s", "48M", img});
  p.waitForFinished();
  p.start("mkfs.ext4", {"-q", "-L", "SCREWTEST", img});
  CHECK(p.waitForFinished(30000) && p.exitCode() == 0);
  p.start("losetup", {"-f", "--show", img});
  if (!p.waitForFinished(10000) || p.exitCode() != 0) { printf("  SKIPPED: no loop device\n"); return; }
  const QString loop = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
  auto cleanup = [&] {
    QProcess::execute("umount", {"/media/root/SCREWTEST"});
    QProcess::execute("losetup", {"-d", loop});
  };
  Volume v = find(parseLsblk(lsblk()), loop);
  if (v.path.isEmpty()) { cleanup(); printf("  SKIPPED: lsblk does not list the loop device here\n"); return; }
  // lsblk takes fstype/label from udev; where udevd is not running (like this sandbox) they are empty, so only check them when reported.
  if (!v.fstype.isEmpty()) CHECK(v.fstype == "ext4" && v.label == "SCREWTEST");
  else printf("  note: lsblk reports no filesystem here (no udev); mount below still probes with blkid as root\n");
  CHECK(!v.mounted() && !v.system);
  CHECK(v.size == 48LL * 1024 * 1024);

  qputenv("SCREW_ADMIN_HELPER", helper.toUtf8());
  AdminClient a;
  QString mounted, outcome;
  bool ok = false;
  auto runOp = [&](const QString& op, const QStringList& args) {
    QEventLoop loopEv;
    mounted.clear();
    QObject::connect(&a, &AdminClient::output, &loopEv, [&](const QString& l) { if (l.startsWith("MOUNTED ")) mounted = l.mid(8).trimmed(); });
    QObject::connect(&a, &AdminClient::finished, &loopEv, [&](bool o, const QString& m) { ok = o; outcome = m; loopEv.quit(); });
    QTimer::singleShot(60000, &loopEv, &QEventLoop::quit);
    a.run(op, args);
    loopEv.exec();
    QObject::disconnect(&a, nullptr, &loopEv, nullptr);
  };
  runOp("mount", {loop});
  if (!ok) printf("mount failed: %s\n", qPrintable(outcome));
  CHECK(ok && mounted.startsWith("/media/root/SCREWTEST"));
  const QString mp = mounted;
  v = find(parseLsblk(lsblk()), loop);
  CHECK(v.mounted() && v.mountpoints.contains(mp));
  QFile f(mp + "/hello.txt");
  CHECK(f.open(QIODevice::WriteOnly) && f.write("hi") == 2);
  f.close();
  runOp("mount", {loop});
  CHECK(!ok);  // second mount refused
  runOp("umount", {mp});
  if (!ok) printf("umount failed: %s\n", qPrintable(outcome));
  CHECK(ok);
  CHECK(!QDir(mp).exists());
  CHECK(!find(parseLsblk(lsblk()), loop).mounted());
  runOp("umount", {"/proc"});
  CHECK(!ok);
  cleanup();
}
