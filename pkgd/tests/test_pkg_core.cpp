// Tests for the APT catalogue. Parsing/mapping tests use fixed input; the "system" tests run libapt-pkg against
// the package lists of the machine they run on and skip (never pass silently) when the lists are absent.
#include <QtTest>

#include "apt_catalog.h"

using namespace screw::pkg;

static const char* kYaml = R"(---
File: DEP-11
Version: '0.14'
Origin: ubuntu-noble-universe
---
Type: desktop-application
ID: org.gimp.GIMP.desktop
Package: gimp
Name:
  C: GNU Image Manipulation Program
  de: GIMP Bildbearbeitung
Summary:
  C: Create images and edit photographs
Categories:
  - Graphics
  - 2DGraphics
  - RasterGraphics
  - GTK
Icon:
  cached:
  - name: gimp_org.gimp.GIMP.png
    width: 64
    height: 64
  stock: gimp
---
Type: desktop-application
ID: vim.desktop
Package: vim-gtk3
Name:
  C: 'Vim ''GTK'''
Summary:
  C: Vi IMproved
Categories:
  - Utility
  - TextEditor
Icon:
  stock: gvim
---
Type: console-application
ID: htop
Package: htop
Name:
  C: htop
---
Type: desktop-application
ID: broken.desktop
Name:
  C: No package field
)";

class PkgCoreTest : public QObject {
  Q_OBJECT
 private slots:
  void packageNames() {
    QVERIFY(validPackageName("gimp"));
    QVERIFY(validPackageName("libstdc++6"));
    QVERIFY(validPackageName("g++"));
    QVERIFY(validPackageName("python3.12-venv"));
    for (const char* bad : {"", "a", "-rf", "--yes", "Gimp", "gimp;ls", "gimp ls", "gimp\nls", "$(id)", "a/b", "gimp=1.0", "gimp:i386", "../x", "\xc3\xa9", "pkg*"})
      QVERIFY2(!validPackageName(QString::fromUtf8(bad)), bad);
    QVERIFY(!validPackageName(QString(200, 'a')));
    QVERIFY(validVersion("1:2.10.36-3ubuntu0.24.04.1"));
    QVERIFY(validVersion("1.0~rc1+dfsg-2"));
    for (const char* bad : {"", "-1", "1 2", "1;2", "$(x)", "1\n2", "1/2"}) QVERIFY2(!validVersion(bad), bad);
  }

  void categoryMapping() {
    QCOMPARE(mapCategories({"Graphics", "2DGraphics", "GTK"}), Category::Graphics);
    QCOMPARE(mapCategories({"Network", "WebBrowser"}), Category::Internet);
    QCOMPARE(mapCategories({"Development", "IDE"}), Category::Development);
    QCOMPARE(mapCategories({"Utility", "TextEditor"}), Category::Accessories);
    QCOMPARE(mapCategories({"AudioVideo", "Player"}), Category::Multimedia);
    QCOMPARE(mapCategories({"Office", "WordProcessor"}), Category::Office);
    QCOMPARE(mapCategories({"Science", "Math"}), Category::Education);
    QCOMPARE(mapCategories({"System", "Monitor"}), Category::SystemUtilities);
    QCOMPARE(mapCategories({"Game", "ArcadeGame"}), Category::Other);
    QCOMPARE(mapCategories({}), Category::Other);
    // precedence: a development tool that also lists Utility is still Development
    QCOMPARE(mapCategories({"Utility", "Development"}), Category::Development);
    QCOMPARE(mapSection("universe/web"), Category::Internet);
    QCOMPARE(mapSection("graphics"), Category::Graphics);
    QCOMPARE(mapSection("libs"), Category::Other);
    for (Category c : {Category::Internet, Category::Development, Category::Education, Category::Graphics, Category::Multimedia, Category::Office,
                       Category::SystemUtilities, Category::Accessories})
      QCOMPARE(categoryFromId(categoryId(c)), c);
  }

  void appStreamParsing() {
    AppStreamIndex idx;
    QCOMPARE(idx.parse(kYaml), 2);  // console-application and the entry without Package are skipped
    const AppStreamEntry* g = idx.find("gimp");
    QVERIFY(g);
    QCOMPARE(g->name, QString("GNU Image Manipulation Program"));
    QCOMPARE(g->summary, QString("Create images and edit photographs"));
    QCOMPARE(g->icon, QString("gimp_org.gimp.GIMP.png"));
    QVERIFY(!g->iconIsStock);
    QVERIFY(g->categories.contains("Graphics"));
    const AppStreamEntry* v = idx.find("vim-gtk3");
    QVERIFY(v);
    QCOMPARE(v->name, QString("Vim 'GTK'"));
    QCOMPARE(v->icon, QString("gvim"));
    QVERIFY(v->iconIsStock);
    QVERIFY(!idx.find("htop"));
    AppStreamIndex de;
    de.parse(kYaml, "de");
    QCOMPARE(de.find("gimp")->name, QString("GIMP Bildbearbeitung"));
    QCOMPARE(de.find("vim-gtk3")->name, QString("Vim 'GTK'"));  // falls back to C
  }

  void appStreamGarbage() {
    AppStreamIndex idx;
    QCOMPARE(idx.parse(""), 0);
    QCOMPARE(idx.parse("not yaml at all\n\x01\x02\n---\n- - -\n"), 0);
    QCOMPARE(idx.loadFile("/nonexistent/file.yml.gz"), 0);
  }

  void iconLookupIsContained() {
    QTemporaryDir dir;
    QDir(dir.path()).mkpath("ubuntu-noble-main/64x64");
    QDir(dir.path()).mkpath("ubuntu-noble-main/48x48");
    QFile a(dir.filePath("ubuntu-noble-main/64x64/x.png"));
    QVERIFY(a.open(QIODevice::WriteOnly));
    a.close();
    QFile b(dir.filePath("ubuntu-noble-main/48x48/x.png"));
    QVERIFY(b.open(QIODevice::WriteOnly));
    b.close();
    QCOMPARE(findCachedIcon("x.png", {dir.path()}), dir.filePath("ubuntu-noble-main/64x64/x.png"));
    QVERIFY(findCachedIcon("../x.png", {dir.path()}).isEmpty());
    QVERIFY(findCachedIcon("a/b.png", {dir.path()}).isEmpty());
    QVERIFY(findCachedIcon("missing.png", {dir.path()}).isEmpty());
    QVERIFY(findCachedIcon("x.png", {"/nonexistent"}).isEmpty());
  }

  void formatSizes() {
    QCOMPARE(formatSize(0), QString("0 B"));
    QCOMPARE(formatSize(1536), QString("1.5 kB"));
    QCOMPARE(formatSize(5 * 1024 * 1024), QString("5.0 MB"));
    QCOMPARE(formatSize(-2048), QString("-2.0 kB"));
  }

  void protectedNames() {
    for (const char* p : {"apt", "dpkg", "bash", "systemd", "screw-store", "libc6", "network-manager", "polkitd", "linux-image-generic"})
      QVERIFY2(AptCatalog::isProtectedName(p), p);
    for (const char* p : {"gimp", "vlc", "libreoffice-writer", "firefox"}) QVERIFY2(!AptCatalog::isProtectedName(p), p);
  }

  // ---- against the real APT database of this machine ----
  void systemCatalogue() {
    AptCatalog c;
    QVERIFY2(c.open(), qPrintable(c.error()));
    if (c.listsMissing()) QSKIP("No package lists on this machine (apt-get update was never run)");
    QVERIFY(c.packageCount() > 1000);
    const QList<AppInfo> all = c.search({});
    QVERIFY2(all.size() > 100, "catalogue should contain many applications");
    for (const AppInfo& a : all) {
      QVERIFY(!a.package.isEmpty());
      QVERIFY(!a.name.isEmpty());
      QVERIFY(!a.candidateVersion.isEmpty() || a.installed);
    }
    // sorted by display name
    for (int i = 1; i < std::min<int>(all.size(), 200); ++i) QVERIFY(all[i - 1].name.compare(all[i].name, Qt::CaseInsensitive) <= 0);
  }

  void systemSearch() {
    AptCatalog c;
    QVERIFY(c.open());
    if (c.listsMissing()) QSKIP("No package lists");
    Query q;
    q.text = "gimp";
    const QList<AppInfo> r = c.search(q);
    if (r.isEmpty()) QSKIP("gimp is not in this machine's lists");
    QCOMPARE(r.first().package, QString("gimp"));  // exact package match ranks first
    QVERIFY(!r.first().summary.isEmpty());
    QVERIFY(r.first().downloadSize > 0);
    QVERIFY(r.first().installedSize > 0);
    QVERIFY(!r.first().candidateVersion.isEmpty());
    q.text = "no-such-application-xyzzy";
    QVERIFY(c.search(q).isEmpty());
    // multi-word search matches all words, in any field
    q.text = "image manipulation";
    QVERIFY(!c.search(q).isEmpty());
    // case-insensitive
    q.text = "GIMP";
    QVERIFY(!c.search(q).isEmpty());
  }

  void systemCategories() {
    AptCatalog c;
    QVERIFY(c.open());
    if (c.listsMissing()) QSKIP("No package lists");
    int nonEmpty = 0;
    for (Category cat : {Category::Internet, Category::Development, Category::Education, Category::Graphics, Category::Multimedia, Category::Office,
                         Category::SystemUtilities, Category::Accessories}) {
      Query q;
      q.filterCategory = true;
      q.category = cat;
      q.limit = 5;
      const QList<AppInfo> r = c.search(q);
      if (!r.isEmpty()) ++nonEmpty;
      for (const AppInfo& a : r) QCOMPARE(a.category, cat);
    }
    QVERIFY2(nonEmpty >= 6, "most categories should have applications");
  }

  void systemInstalledSeparate() {
    AptCatalog c;
    QVERIFY(c.open());
    if (c.listsMissing()) QSKIP("No package lists");
    for (const AppInfo& a : c.installedApps()) QVERIFY(a.installed);
    Query q;
    q.notInstalledOnly = true;
    for (const AppInfo& a : c.search(q)) QVERIFY(!a.installed);
  }

  void systemInfoUnknownAndInvalid() {
    AptCatalog c;
    QVERIFY(c.open());
    QVERIFY(c.info("definitely-not-a-package-xyzzy").package.isEmpty());
    QVERIFY(c.info("--help").package.isEmpty());
    QVERIFY(c.info("").package.isEmpty());
    const AppInfo bash = c.info("bash");
    QCOMPARE(bash.package, QString("bash"));
    QVERIFY(bash.installed);
    QVERIFY(bash.isProtected);
    QVERIFY(!bash.description.isEmpty() || !bash.summary.isEmpty());
  }

  void planRefusals() {
    AptCatalog c;
    QVERIFY(c.open());
    QVERIFY(!c.plan(Op::Install, {}).ok());
    QVERIFY(!c.plan(Op::Install, {"--allow-unauthenticated"}).ok());
    QVERIFY(!c.plan(Op::Install, {"gimp; rm -rf /"}).ok());
    QVERIFY(!c.plan(Op::Install, {"definitely-not-a-package-xyzzy"}).ok());
    QVERIFY(!c.plan(Op::UpgradeAll, {"gimp"}).ok());
    QStringList many;
    for (int i = 0; i < 25; ++i) many << QString("pkg%1x").arg(i);
    QVERIFY(!c.plan(Op::Install, many).ok());
    // Removing base-system packages is refused with a reason.
    for (const char* p : {"bash", "apt", "dpkg", "libc6", "coreutils"}) {
      const Plan pl = c.plan(Op::Remove, {p});
      QVERIFY2(!pl.ok(), p);
      QVERIFY2(!pl.refusal.isEmpty(), p);
    }
    // Not installed -> cannot remove / upgrade.
    QVERIFY(!c.plan(Op::Remove, {"definitely-not-a-package-xyzzy"}).ok());
  }

  void planInstallIsConsistent() {
    AptCatalog c;
    QVERIFY(c.open());
    if (c.listsMissing()) QSKIP("No package lists");
    Query q;
    q.notInstalledOnly = true;
    q.limit = 400;
    QList<AppInfo> cand = c.search(q);
    int checked = 0;
    for (const AppInfo& a : cand) {
      const Plan p = c.plan(Op::Install, {a.package});
      if (!p.ok()) continue;
      ++checked;
      bool listed = false;
      for (const PlanItem& i : p.installs)
        if (i.name == a.package) {
          listed = true;
          QCOMPARE(i.version, a.candidateVersion);
        }
      QVERIFY2(listed, qPrintable(a.package));
      QVERIFY(p.removes.isEmpty());
      QVERIFY(p.downloadBytes > 0);
      QCOMPARE(p.hash.size(), 64);
      // planning twice yields the same hash (deterministic)
      QCOMPARE(c.plan(Op::Install, {a.package}).hash, p.hash);
      if (checked >= 5) break;
    }
    if (checked == 0) QSKIP("no installable candidate found");
  }

  void planInstallAlreadyInstalledIsRefused() {
    AptCatalog c;
    QVERIFY(c.open());
    const Plan p = c.plan(Op::Install, {"bash"});
    QVERIFY(!p.ok());
    QVERIFY(p.refusal.contains("already installed"));
  }

  void planUpgradeAllWithoutUpdatesIsHonest() {
    AptCatalog c;
    QVERIFY(c.open());
    const Plan p = c.plan(Op::UpgradeAll, {});
    if (p.ok()) {
      QVERIFY(!p.upgrades.isEmpty());
      QVERIFY(p.installs.isEmpty());
      QVERIFY(p.removes.isEmpty());
    } else {
      QVERIFY(!p.refusal.isEmpty());
    }
  }
};

QTEST_GUILESS_MAIN(PkgCoreTest)
#include "test_pkg_core.moc"
