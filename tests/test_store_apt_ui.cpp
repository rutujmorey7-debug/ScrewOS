// Ubuntu Apps page: real libapt-pkg catalogue + PackageClient talking to a real PackageService on a private
// D-Bus session bus (run via dbus-run-session). apt-get itself is a recording script; polkit is a stub.
#include <QApplication>
#include <QButtonGroup>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QTemporaryDir>
#include <QtTest>

#include "package_service.h"
#include "pages_apt.h"

using namespace screw;
using namespace screw::store_ui;

class AllowAuth : public pkg::Authorizer {
 public:
  bool allow = true;
  void check(const QString&, const QString&, std::function<void(bool, QString)> done) override {
    QTimer::singleShot(0, [=] { done(allow, allow ? QString() : QStringLiteral("no")); });
  }
};

class AptUiTest : public QObject {
  Q_OBJECT
  QTemporaryDir tmp_;
  Ctx ctx_;
  QStringList toasts_;
  AllowAuth auth_;
  std::unique_ptr<pkg::PackageService> svc_;
  QString argvFile_;

 private slots:
  void initTestCase() {
    ctx_.toast = [this](const QString& m, bool) { toasts_ << m; };
    argvFile_ = tmp_.filePath("argv.txt");
    QFile f(tmp_.filePath("apt.sh"));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QString("#!/bin/sh\necho \"$@\" > %1\necho dlstatus:1:100.0:Retrieving\necho pmstatus:x:100.0:Installing\nexit 0\n").arg(argvFile_).toUtf8());
    f.close();
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    pkg::ServiceConfig cfg;
    cfg.aptGet = tmp_.filePath("apt.sh");
    cfg.logPath = tmp_.filePath("log");
    cfg.idleExitMs = 0;
    svc_ = std::make_unique<pkg::PackageService>(QDBusConnection::connectToBus(QDBusConnection::SessionBus, "svc"), &auth_, cfg);
    QVERIFY(svc_->registerOnBus());
  }
  void cleanupTestCase() { svc_.reset(); }

  void browseSearchInstallFlow() {
    AptPage page(ctx_, std::make_unique<pkg::PackageClient>(QDBusConnection::connectToBus(QDBusConnection::SessionBus, "cli")));
    page.resize(1000, 700);
    page.show();
    QSignalSpy loaded(&page, &AptPage::catalogueLoaded);
    page.onShown();
    QTRY_VERIFY_WITH_TIMEOUT(page.catalogueReady(), 60000);
    if (page.statusLabel()->text().contains("empty")) QSKIP("no package lists on this machine");
    QVERIFY(page.shownCount() > 50);
    QVERIFY(page.list()->count() > 0);

    if (!qEnvironmentVariable("SCREW_SHOT_DIR").isEmpty()) {
      const QString dir = qEnvironmentVariable("SCREW_SHOT_DIR");
      page.setObjectName("page");  // picks up the themed page background, as inside StoreWindow
      for (bool dark : {false, true}) {
        page.hide();
        qApp->setStyleSheet(screw::store_ui::styleSheet(dark));  // like StoreWindow: app-wide, so plain labels get the theme text colour
        page.show();
        QTest::qWait(100);
        const QString suffix = dark ? "dark" : "light";
        page.setView(AptPage::View::Available);
        page.setCategory("");
        page.grab().save(dir + "/apt-all-" + suffix + ".png");
        for (const char* cat : {"internet", "development", "education", "graphics", "multimedia", "office", "system", "accessories"}) {
          page.setCategory(cat);
          QTest::qWait(150);
          page.grab().save(dir + "/apt-" + cat + "-" + suffix + ".png");
        }
        page.setCategory("");
        page.setView(AptPage::View::Installed);
        QTest::qWait(150);
        page.grab().save(dir + "/apt-installed-" + suffix + ".png");
        page.setView(AptPage::View::Updates);
        QTest::qWait(150);
        page.grab().save(dir + "/apt-updates-" + suffix + ".png");
        page.setView(AptPage::View::Available);
        page.setQuery("editor");
        QTest::qWait(150);
        page.grab().save(dir + "/apt-search-" + suffix + ".png");
        page.setQuery("");
      }
      qApp->setStyleSheet(QString());
    }
    // categories narrow the list, every category in the spec exists as a chip
    const int all = page.shownCount();
    page.setCategory("graphics");
    QVERIFY(page.shownCount() > 0);
    QVERIFY(page.shownCount() < all);
    page.setCategory("");
    QCOMPARE(page.shownCount(), all);
    QStringList labels;
    for (auto* b : page.findChildren<QPushButton*>())
      if (b->objectName() == "chip") labels << b->text();
    for (const char* l : {"Internet", "Development", "Education", "Graphics", "Multimedia", "Office", "System Utilities", "Accessories", "Available", "Installed"})
      QVERIFY2(labels.contains(l), l);

    // search
    page.setQuery("no-such-application-xyzzy");
    QCOMPARE(page.shownCount(), 0);
    QVERIFY(!page.actionButton()->isVisible());
    page.setQuery("");

    // Installed view only shows installed apps with a Remove (or disabled "Part of the system") button
    page.setView(AptPage::View::Installed);
    for (int i = 0; i < page.list()->count(); ++i) QVERIFY(page.list()->item(i)->text().contains("Installed"));
    page.setView(AptPage::View::Available);

    // pick the first installable app and install it through the service
    QString target;
    pkg::AptCatalog cat;
    QVERIFY(cat.open());
    for (int i = 0; i < page.list()->count() && i < 200; ++i) {
      const QString name = page.list()->item(i)->data(Qt::UserRole).toString();
      if (cat.plan(pkg::Op::Install, {name}).ok()) {
        target = name;
        break;
      }
    }
    QVERIFY(!target.isEmpty());
    page.selectPackage(target);
    QCOMPARE(page.selected(), target);
    QVERIFY(page.actionButton()->isVisible());
    QCOMPARE(page.actionButton()->text(), QString("Install"));
    QVERIFY(page.actionButton()->isEnabled());

    // user cancels the confirmation: nothing is sent
    int asked = 0;
    pkg::Plan seen;
    page.setConfirmHook([&](const pkg::Plan& p) {
      ++asked;
      seen = p;
      return false;
    });
    page.actionButton()->click();
    QCOMPARE(asked, 1);
    QVERIFY(!seen.installs.isEmpty());  // the dialog is given the full dependency list
    QVERIFY(!QFile::exists(argvFile_));
    QVERIFY(!page.operationRunning());

    // user confirms: service runs apt-get with the pinned package
    page.setConfirmHook([&](const pkg::Plan&) { return true; });
    toasts_.clear();
    page.actionButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(argvFile_), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(!toasts_.isEmpty(), 20000);
    QVERIFY2(toasts_.last() == "Done.", qPrintable(toasts_.last()));
    QFile f(argvFile_);
    QVERIFY(f.open(QIODevice::ReadOnly));
    QVERIFY(QString::fromUtf8(f.readAll()).contains("install -- " + target + "="));
    QVERIFY(!page.operationRunning());
    QTRY_VERIFY_WITH_TIMEOUT(page.catalogueReady(), 30000);  // list reloads after the operation
  }

  void protectedAppsCannotBeRemoved() {
    AptPage page(ctx_, std::make_unique<pkg::PackageClient>(QDBusConnection::connectToBus(QDBusConnection::SessionBus, "cli2")));
    page.show();
    page.onShown();
    QTRY_VERIFY_WITH_TIMEOUT(page.catalogueReady(), 60000);
    pkg::AptCatalog cat;
    QVERIFY(cat.open());
    QVERIFY(cat.info("bash").isProtected);
    // the Installed view never lets a base-system package be removed: the plan itself is refused
    const pkg::Plan p = cat.plan(pkg::Op::Remove, {"bash"});
    QVERIFY(!p.ok());
  }

  void deniedAuthIsReportedAndNothingRuns() {
    QFile::remove(argvFile_);
    auth_.allow = false;
    AptPage page(ctx_, std::make_unique<pkg::PackageClient>(QDBusConnection::connectToBus(QDBusConnection::SessionBus, "cli3")));
    page.show();
    page.onShown();
    QTRY_VERIFY_WITH_TIMEOUT(page.catalogueReady(), 60000);
    pkg::AptCatalog cat;
    QVERIFY(cat.open());
    QString target;
    for (int i = 0; i < page.list()->count() && i < 200; ++i) {
      const QString n = page.list()->item(i)->data(Qt::UserRole).toString();
      if (cat.plan(pkg::Op::Install, {n}).ok()) {
        target = n;
        break;
      }
    }
    if (target.isEmpty()) QSKIP("no installable candidate");
    page.setConfirmHook([](const pkg::Plan&) { return true; });
    page.selectPackage(target);
    toasts_.clear();
    page.actionButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(!toasts_.isEmpty(), 20000);
    QVERIFY2(toasts_.last().contains("Cancelled"), qPrintable(toasts_.last()));
    QVERIFY(!QFile::exists(argvFile_));
    QVERIFY(!page.operationRunning());
    QVERIFY(page.actionButton()->isEnabled());
    auth_.allow = true;
  }
};

int main(int argc, char** argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  AptUiTest t;
  return QTest::qExec(&t, argc, argv);
}
#include "test_store_apt_ui.moc"
