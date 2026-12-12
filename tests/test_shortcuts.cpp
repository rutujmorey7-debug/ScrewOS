// ShortcutManager: parsing and validation, overrides persisted in the settings file, conflict handling, reset, Win+Arrow window logic.
#include <QApplication>
#include <QFile>
#include <QKeyEvent>
#include <QTemporaryDir>
#include <QTest>
#include <QWidget>
#include <memory>

#include "shortcut_manager.h"
#include "test_framework.h"
#include "theme_manager.h"

using namespace screw::shell;
using screw::desktop::Snap;
using screw::desktop::WindowState;
using R = ShortcutManager::Result;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_shortcuts";
  static char* argv[] = {name, nullptr};
  static QApplication* a = new QApplication(argc, argv);
  (void)a;
}
struct Fixture {
  QTemporaryDir dir;
  std::unique_ptr<ThemeManager> themes;
  std::unique_ptr<ShortcutManager> m;
  int hits = 0;
  Fixture() {
    ensureApp();
    themes = std::make_unique<ThemeManager>((dir.path() + "/settings.conf").toStdString());
    m = std::make_unique<ShortcutManager>(*themes);
    declareDefaultShortcuts(*m);
  }
};
}  // namespace

SCREW_TEST(all_default_keys_are_unique_and_valid) {
  Fixture f;
  QStringList seen;
  for (const auto& a : f.m->actions()) {
    for (const QString& k : a.defaults) {
      CHECK(!k.isEmpty());
      CHECK(!seen.contains(k));
      seen << k;
    }
  }
  CHECK(f.m->actions().size() >= 40);
  // The shortcuts the task asked for are all present with their Windows keys.
  CHECK(f.m->keys("explorer") == QStringList{"Meta+E"});
  CHECK(f.m->keys("settings") == QStringList{"Meta+I"});
  CHECK(f.m->keys("run") == QStringList{"Meta+R"});
  CHECK(f.m->keys("desktop.show") == QStringList{"Meta+D"});
  CHECK(f.m->keys("lock") == QStringList{"Meta+L"});
  CHECK(f.m->keys("taskview") == QStringList{"Meta+Tab"});
  CHECK(f.m->keys("window.switch") == QStringList{"Alt+Tab"});
  CHECK(f.m->keys("window.close") == QStringList{"Alt+F4"});
  CHECK(f.m->keys("quickmenu") == QStringList{"Meta+X"});
  CHECK(f.m->keys("clipboard") == QStringList{"Meta+V"});
  CHECK(f.m->keys("taskmanager") == QStringList{"Ctrl+Shift+Esc"});
  CHECK(f.m->keys("window.snap.left") == QStringList{"Meta+Left"});
  CHECK(f.m->keys("vdesktop.new") == QStringList{"Meta+Ctrl+D"});
  CHECK(f.m->displayKeys("explorer") == "Win+E");
}

SCREW_TEST(validation_rejects_keys_that_would_break_typing) {
  ensureApp();
  CHECK(ShortcutManager::validate("Meta+E") == R::Ok);
  CHECK(ShortcutManager::validate("Ctrl+Alt+K") == R::Ok);
  CHECK(ShortcutManager::validate("F9") == R::Ok);
  CHECK(ShortcutManager::validate("A") == R::Invalid);
  CHECK(ShortcutManager::validate("Shift+A") == R::Invalid);
  CHECK(ShortcutManager::validate("") == R::Invalid);
  CHECK(ShortcutManager::validate("Ctrl+K, Ctrl+C") == R::Invalid);
  CHECK(ShortcutManager::validate("garbage+++") == R::Invalid);
  CHECK(ShortcutManager::validate("Ctrl+C") == R::Reserved);
  CHECK(ShortcutManager::validate("Ctrl+V") == R::Reserved);
  CHECK(ShortcutManager::validate("Ctrl+Z") == R::Reserved);
  CHECK(ShortcutManager::validate("Ctrl") != R::Ok);
  CHECK(ShortcutManager::validate("F1") == R::Reserved);
}

SCREW_TEST(override_conflict_takeover_and_reset) {
  Fixture f;
  QString other;
  CHECK(f.m->setKeys("explorer", "Meta+R", false, &other) == R::Conflict);
  CHECK(other == "run");
  CHECK(f.m->keys("explorer") == QStringList{"Meta+E"});  // untouched after a refused change
  CHECK(f.m->setKeys("explorer", "Meta+F", false) == R::Ok);
  CHECK(f.m->keys("explorer") == QStringList{"Meta+F"});
  CHECK(f.m->isCustomized("explorer"));
  CHECK(f.m->ownerOf("Meta+E").isEmpty());
  CHECK(f.m->setKeys("settings", "Meta+F", false) == R::Conflict);
  CHECK(f.m->setKeys("settings", "Meta+F", true) == R::Ok);
  CHECK(f.m->keys("explorer").isEmpty());  // lost the key it was taken from
  CHECK(f.m->ownerOf("Meta+F") == "settings");
  CHECK(f.m->reset("settings"));
  CHECK(f.m->keys("settings") == QStringList{"Meta+I"});
  CHECK(!f.m->isCustomized("settings"));
  CHECK(f.m->setKeys("nope", "Meta+G") == R::Unknown);
  CHECK(f.m->setKeys("explorer", "Ctrl+C") == R::Reserved);
  CHECK(f.m->disable("run"));
  CHECK(f.m->keys("run").isEmpty());
  CHECK(f.m->displayKeys("run") == "Not set");
  f.m->resetAll();
  CHECK(f.m->keys("explorer") == QStringList{"Meta+E"});
  CHECK(f.m->keys("run") == QStringList{"Meta+R"});
  for (const auto& a : f.m->actions()) CHECK(!f.m->isCustomized(a.id));
}

SCREW_TEST(multi_key_action_loses_only_the_taken_key) {
  Fixture f;
  CHECK(f.m->keys("start.toggle") == (QStringList{"Meta", "Ctrl+Esc"}));
  CHECK(f.m->setKeys("run", "Ctrl+Esc", true) == R::Ok);
  CHECK(f.m->keys("start.toggle") == QStringList{"Meta"});
}

SCREW_TEST(assignments_persist_in_the_settings_file) {
  Fixture f;
  CHECK(f.m->setKeys("explorer", "Meta+F") == R::Ok);
  CHECK(f.m->disable("run"));
  ThemeManager again((f.dir.path() + "/settings.conf").toStdString());
  ShortcutManager m2(again);
  declareDefaultShortcuts(m2);
  CHECK(m2.keys("explorer") == QStringList{"Meta+F"});
  CHECK(m2.keys("run").isEmpty());
  CHECK(m2.keys("settings") == QStringList{"Meta+I"});
}

SCREW_TEST(triggering_runs_the_bound_handler_unless_suspended) {
  Fixture f;
  int n = 0;
  CHECK(f.m->bind("explorer", [&n] { ++n; }));
  CHECK(!f.m->bind("nope", [] {}));
  CHECK(f.m->trigger("explorer"));
  CHECK_EQ(n, 1);
  f.m->setSuspended(true);
  CHECK(!f.m->trigger("explorer"));
  f.m->setSuspended(false);
  CHECK(!f.m->trigger("run"));  // declared but never bound
  CHECK_EQ(n, 1);
}

SCREW_TEST(qshortcuts_follow_the_assignments_and_each_key_fires_once) {
  Fixture f;
  QWidget w;
  w.show();
  int a = 0, b = 0;
  f.m->bind("explorer", [&a] { ++a; });
  f.m->bind("settings", [&b] { ++b; });
  f.m->attach(&w);
  CHECK_EQ(f.m->liveShortcutCount(), 2);
  w.activateWindow();
  w.setFocus();
  CHECK(QTest::qWaitForWindowActive(&w));
  // Real key events: the default key fires its action, once.
  QTest::keyClick(&w, Qt::Key_E, Qt::MetaModifier);
  CHECK_EQ(a, 1);
  QTest::keyClick(&w, Qt::Key_I, Qt::MetaModifier);
  CHECK_EQ(b, 1);
  // Moving a key: the new key works, the old one is silent.
  f.m->setKeys("explorer", "Meta+F");
  f.m->setKeys("settings", "Ctrl+Alt+F5");
  QApplication::processEvents();
  CHECK_EQ(f.m->liveShortcutCount(), 2);
  QTest::keyClick(&w, Qt::Key_E, Qt::MetaModifier);
  CHECK_EQ(a, 1);
  QTest::keyClick(&w, Qt::Key_F, Qt::MetaModifier);
  CHECK_EQ(a, 2);
  QTest::keyClick(&w, Qt::Key_F5, Qt::ControlModifier | Qt::AltModifier);
  CHECK_EQ(b, 2);
  f.m->disable("settings");
  QApplication::processEvents();
  CHECK_EQ(f.m->liveShortcutCount(), 1);
  QTest::keyClick(&w, Qt::Key_F5, Qt::ControlModifier | Qt::AltModifier);
  CHECK_EQ(b, 2);
  // Suspended (a key is being recorded): nothing fires.
  for (int i = 0; i < 3; ++i) QTest::keyClick(&w, Qt::Key_F, Qt::MetaModifier);
  CHECK_EQ(a, 5);  // every press fires
  a = 2;
  f.m->setSuspended(true);
  QTest::keyClick(&w, Qt::Key_F, Qt::MetaModifier);
  CHECK_EQ(a, 2);
  f.m->setSuspended(false);
  QTest::keyClick(&w, Qt::Key_F, Qt::MetaModifier);
  CHECK_EQ(a, 3);
}

SCREW_TEST(win_arrow_follows_windows_behaviour) {
  using A = ShortcutManager::Arrow;
  using K = ShortcutManager::ArrowResult;
  auto r = [](WindowState s, Snap sn, A a) { return ShortcutManager::arrowAction(s, sn, a); };
  CHECK(r(WindowState::Normal, Snap::None, A::Left).kind == K::Snap && r(WindowState::Normal, Snap::None, A::Left).snap == Snap::Left);
  CHECK(r(WindowState::Normal, Snap::None, A::Right).snap == Snap::Right);
  CHECK(r(WindowState::Normal, Snap::None, A::Up).kind == K::Maximize);
  CHECK(r(WindowState::Normal, Snap::None, A::Down).kind == K::Minimize);
  CHECK(r(WindowState::Maximized, Snap::None, A::Down).kind == K::Restore);
  CHECK(r(WindowState::Maximized, Snap::None, A::Left).snap == Snap::Left);
  CHECK(r(WindowState::Normal, Snap::Left, A::Up).snap == Snap::TopLeft);
  CHECK(r(WindowState::Normal, Snap::Left, A::Down).snap == Snap::BottomLeft);
  CHECK(r(WindowState::Normal, Snap::Left, A::Right).kind == K::Restore);
  CHECK(r(WindowState::Normal, Snap::Right, A::Left).kind == K::Restore);
  CHECK(r(WindowState::Normal, Snap::TopRight, A::Left).snap == Snap::TopLeft);
  CHECK(r(WindowState::Normal, Snap::TopRight, A::Down).snap == Snap::Right);
  CHECK(r(WindowState::Normal, Snap::TopLeft, A::Up).kind == K::Maximize);
  CHECK(r(WindowState::Normal, Snap::BottomLeft, A::Down).kind == K::Minimize);
  CHECK(r(WindowState::Minimized, Snap::None, A::Up).kind == K::Restore);
  CHECK(r(WindowState::Minimized, Snap::None, A::Left).kind == K::Nothing);
  CHECK(r(WindowState::Fullscreen, Snap::None, A::Down).kind == K::Nothing);
}
