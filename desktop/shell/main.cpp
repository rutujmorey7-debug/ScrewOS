// SCREW desktop shell.
//
//   screw-shell [--config FILE] [--windowed WxH] [--open APP_ID]... [--smoke] [--screenshot FILE.png] [--version]
//
// Full screen by default. --smoke opens the given apps (default: File Explorer, Settings, Task Manager),
// checks that the windows, taskbar buttons, Start menu and tray are really there and exits (0 = ok).

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPixmap>
#include <QAbstractButton>
#include <QLineEdit>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QGuiApplication>
#include <QClipboard>
#include <QElapsedTimer>
#include <memory>
#include <QMouseEvent>
#include <QPushButton>
#include <QStyleFactory>
#include <QTimer>

#include <iostream>

#include "app_frame.h"
#include "ai_window.h"
#include "builtin_apps.h"
#include "classic_apps.h"
#include "desktop_view.h"
#include "shell_context.h"
#include "shell_window.h"
#include "flyout.h"
#include "notification_center.h"
#include "clipboard_history.h"
#include "notification_model.h"
#include "start_menu.h"
#include "settings/settings_window.h"
#include "settings/settings_components.h"
#include "settings/settings_pages.h"
#include "sound_player.h"
#include <QComboBox>
#include <QFile>
#include "taskbar.h"
#include "screw/core/config.h"
#include "screw/core/version.h"

static void QTest_middleClick(QWidget* w) {
  QMouseEvent press(QEvent::MouseButtonPress, QPointF(w->width() / 2.0, w->height() / 2.0), w->mapToGlobal(QPointF(w->width() / 2.0, w->height() / 2.0)),
                    Qt::MiddleButton, Qt::MiddleButton, Qt::NoModifier);
  QMouseEvent release(QEvent::MouseButtonRelease, QPointF(w->width() / 2.0, w->height() / 2.0), w->mapToGlobal(QPointF(w->width() / 2.0, w->height() / 2.0)),
                      Qt::MiddleButton, Qt::NoButton, Qt::NoModifier);
  QCoreApplication::sendEvent(w, &press);
  QCoreApplication::sendEvent(w, &release);
}

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  app.setApplicationName("screw-shell");
  app.setStyle(QStyleFactory::create("Fusion"));

  std::string configPath = screw::core::Config::defaultUserConfigPath();
  QSize windowed;
  bool smoke = false;
  QString shot;
  QString smokeAi;
  QStringList open;
  const QStringList args = app.arguments();
  for (int i = 1; i < args.size(); ++i) {
    const QString& a = args[i];
    auto next = [&]() { return i + 1 < args.size() ? args[++i] : QString(); };
    if (a == "--version") {
      std::cout << screw::core::kProductName << " shell " << screw::core::kVersionString << "\n";
      return 0;
    } else if (a == "--config") {
      configPath = next().toStdString();
    } else if (a == "--windowed") {
      const QStringList wh = next().split('x');
      if (wh.size() != 2 || wh[0].toInt() < 640 || wh[1].toInt() < 480) {
        std::cerr << "--windowed needs WxH of at least 640x480\n";
        return 2;
      }
      windowed = QSize(wh[0].toInt(), wh[1].toInt());
    } else if (a == "--open") {
      open << next();
    } else if (a == "--smoke") {
      smoke = true;
    } else if (a == "--smoke-ai") {
      smokeAi = next();
    } else if (a == "--screenshot") {
      shot = next();
    }
  }

  screw::shell::ThemeManager themes(configPath);
  screw::shell::ShellContext context(themes);
  screw::shell::registerBuiltinApps(context);
  screw::shell::ShellWindow shell(context);
  if (windowed.isValid()) {
    shell.resize(windowed);
    shell.show();
  } else {
    shell.setWindowFlag(Qt::FramelessWindowHint);
    shell.showFullScreen();
  }
  if (!themes.loadWarnings().empty()) context.notify("Settings file", QString::fromStdString(themes.loadWarnings()));

  if (smoke && open.isEmpty())
    open << "org.screwos.explorer" << "org.screwos.settings" << "org.screwos.taskmanager" << "org.screwos.notepad" << "org.screwos.calculator" << "org.screwos.paint"
         << "org.screwos.terminal";
  QTimer::singleShot(0, [&] {
    for (const QString& id : open) shell.openApp(id);
  });
  if (!smokeAi.isEmpty()) {
    // Drives the real SCREW AI window with a real (tiny, random-weight) GGUF: load, chat, stop, attach, persist.
    // It proves the pipeline end to end, not the quality of any model.
    QTimer::singleShot(100, [&] {
      auto fail = [&](const QString& why) {
        std::cerr << "SMOKE-AI FAILED: " << why.toStdString() << "\n";
        app.exit(1);
      };
      shell.openApp("org.screwos.ai");
      const auto ids = context.windows().windowsOfApp("org.screwos.ai");
      auto* f = ids.empty() ? nullptr : shell.frameFor(ids.front());
      QWidget* w = f != nullptr ? f->content() : nullptr;
      if (w == nullptr) return fail("SCREW AI window did not open");
      auto* svc = context.ai();
      if (!svc->backendAvailable()) return fail("no inference backend in this build");
      svc->setSystemPrompt("Be brief.");
      svc->setContextSize(512);
      svc->setMaxTokens(24);
      svc->setTemperature(0.0);
      QObject::connect(svc, &screw::shell::AiService::failed, [&](const QString& m) { fail("load failed: " + m); });
      QObject::connect(svc, &screw::shell::AiService::modelLoaded, [&, w, svc](const QString& d) {
        std::cout << "ai: loaded " << d.toStdString() << "\n";
        QFile att(QDir::tempPath() + "/screw-ai-att.txt");
        if (att.open(QIODevice::WriteOnly)) att.write("note: the sky is blue\n");
        att.close();
        const QString aerr = screw::shell::aiWindowAttachForTest(w, att.fileName());
        std::cout << "ai: attach error='" << aerr.toStdString() << "'\n";
        if (!aerr.isEmpty()) return fail("attach");
        screw::shell::aiWindowSubmitForTest(w, "hi");
        QObject::connect(svc, &screw::shell::AiService::turnFinished, [&, w](const screw::ai::Conversation& c, bool ok, const QString& sum) {
          const QString t = screw::shell::aiWindowTranscriptForTest(w);
          bool bad = false;  // no control characters or replacement characters may reach the screen
          for (const QChar ch : t)
            if ((ch.unicode() < 0x20 && ch != '\n' && ch != '\t') || ch == QChar::ReplacementCharacter) bad = true;
          const QString path = QDir::homePath() + "/.local/share/screw/ai/chats/" + QString::fromStdString(c.id) + ".json";
          std::cout << "ai: ok=" << ok << " messages=" << c.messages.size() << " summary='" << sum.toStdString() << "' saved=" << QFileInfo::exists(path)
                    << " clean-display=" << !bad << " shows-attachment=" << t.contains("sky is blue") << "\n";
          if (!ok || c.messages.size() != 2 || !QFileInfo::exists(path) || bad || !t.contains("sky is blue")) return fail("turn");
          std::cout << "SMOKE-AI OK\n";
          app.exit(0);
        });
      });
      svc->loadModel(smokeAi);
    });
  }
  if (smoke || !shot.isEmpty()) {
    QTimer::singleShot(900, [&] {
      int code = 0;
      if (!shot.isEmpty() && !shell.grab().save(shot)) {
        std::cerr << "cannot write " << shot.toStdString() << "\n";
        code = 1;
      }
      if (smoke) {
        auto fail = [&](const char* why) {
          std::cerr << "SMOKE FAILED: " << why << "\n";
          code = 1;
        };
        const int visible = shell.visibleFrameCount();
        std::cout << "windows: " << context.windows().all().size() << " visible: " << visible << " taskbar buttons: " << shell.taskbar()->taskButtonCount()
                  << " clock: " << shell.taskbar()->clockText().toStdString() << "\n";
        if (static_cast<qsizetype>(visible) != open.size()) fail("not every window is visible");
        if (shell.taskbar()->windowCount() != visible) fail("taskbar does not represent every window");
        if (shell.taskbar()->clockText().isEmpty()) fail("empty clock");
        // The Start menu must offer the documented entries, and every one of them must open something.
        // Start menu: opens, offers the documented entries, and every pinned/All-apps entry maps to an application that opens.
        shell.showStartMenu();
        screw::shell::StartMenu* sm = shell.startMenu();
        if (!sm->isVisible()) fail("Start menu did not open");
        std::cout << "start menu: pinned=" << sm->pinnedIds().join(",").toStdString() << " all=" << sm->allAppIds().size() << " user=" << sm->userDisplayName().toStdString() << "\n";
        for (const char* want : {"org.screwos.explorer", "org.screwos.ai", "org.screwos.settings", "org.screwos.terminal", "org.screwos.notepad", "org.screwos.paint",
                                 "org.screwos.calculator", "org.screwos.taskmanager"}) {
          if (!sm->allAppIds().contains(want)) {
            std::cerr << "missing All apps entry: " << want << "\n";
            code = 1;
          }
        }
        for (const QString& id : sm->pinnedIds()) {
          if (context.registry().find(id) == nullptr) fail("pinned entry cannot open");
        }
        for (const char* name : {"startSearch", "allAppsButton", "startSettings", "startPower", "profileName"}) {
          if (sm->findChild<QWidget*>(name) == nullptr) {
            std::cerr << "missing Start menu control: " << name << "\n";
            code = 1;
          }
        }
        sm->close();
        // ---- taskbar and Start menu interactions (real widgets, driven programmatically) ----
        {
          using screw::shell::StartMenu;
          auto* tb = shell.taskbar();
          const QString shots = qEnvironmentVariable("SCREW_SMOKE_SHOTS");
          auto snap = [&](const char* name) {
            if (shots.isEmpty()) return;
            for (int i = 0; i < 3; ++i) QCoreApplication::processEvents();
            shell.grab().save(shots + "/" + name + ".png");
          };
          auto pump = [] { QCoreApplication::processEvents(); };
          auto key = [](QWidget* w, int k) {
            QKeyEvent ev(QEvent::KeyPress, k, Qt::NoModifier);
            QCoreApplication::sendEvent(w, &ev);
          };
          tb->startButton()->click();
          pump();
          if (!sm->isVisible()) fail("Start button did not open the Start menu");
          if (sm->page() != "home") fail("Start menu should open on the pinned page");
          snap("start-home");
          tb->startButton()->click();
          pump();
          if (sm->isVisible()) fail("second Start click did not close the menu");
          // Search, All apps, Escape.
          shell.showStartMenu();
          sm->searchField()->setText("pai");
          pump();
          if (sm->page() != "search" || !sm->resultIds().contains("org.screwos.paint")) fail("search for 'pai' did not find Paint");
          snap("start-search");
          sm->searchField()->setText("zzzq");
          pump();
          if (!sm->resultIds().isEmpty()) fail("search for nonsense returned results");
          sm->searchField()->clear();
          pump();
          if (sm->page() != "home") fail("clearing the search did not return to the pinned page");
          sm->showAllApps();
          if (sm->page() != "all") fail("All apps page");
          snap("start-all");
          key(sm->searchField(), Qt::Key_Escape);
          if (sm->isVisible()) fail("Escape did not close the Start menu");
          // Enter in the search box launches the first match; the menu closes.
          if (const auto t = context.windows().windowsOfApp("org.screwos.terminal"); !t.empty()) context.windows().focus(t.front());
          shell.showStartMenu();
          sm->searchField()->setText("calc");
          pump();
          key(sm->searchField(), Qt::Key_Return);
          pump();
          if (sm->isVisible()) fail("launching from search left the menu open");
          {
            const auto c = context.windows().windowsOfApp("org.screwos.calculator");
            if (c.empty() || std::find(c.begin(), c.end(), context.windows().focused()) == c.end()) fail("search + Enter did not open/focus Calculator");
          }
          // Pinning persists in the settings file and is reflected in the taskbar.
          sm->pinToStart("org.screwos.paint", false);
          if (sm->pinnedIds().contains("org.screwos.paint")) fail("unpin from Start");
          sm->pinToStart("org.screwos.paint", true);
          if (!sm->pinnedIds().contains("org.screwos.paint")) fail("pin to Start");
          sm->pinToTaskbar("org.screwos.sysinfo", true);
          pump();
          if (!tb->pinnedAppIds().contains("org.screwos.sysinfo") || tb->buttonForApp("org.screwos.sysinfo") == nullptr) fail("pin to taskbar did not add a button");
          sm->pinToTaskbar("org.screwos.sysinfo", false);
          pump();
          if (tb->buttonForApp("org.screwos.sysinfo") != nullptr) fail("unpin from taskbar did not remove the button");
          // Taskbar buttons: running app toggles minimize/focus; a pinned app that is not running launches.
          {
            const auto tids = context.windows().windowsOfApp("org.screwos.terminal");
            QAbstractButton* tbtn = tb->buttonForApp("org.screwos.terminal");
            if (tids.empty() || tbtn == nullptr) {
              fail("no taskbar button for the running Terminal");
            } else {
              context.windows().focus(tids.front());
              tbtn->click();
              pump();
              if (context.windows().find(tids.front())->state != screw::desktop::WindowState::Minimized) fail("clicking the active app's button did not minimize it");
              tbtn->click();
              pump();
              if (context.windows().find(tids.front())->state == screw::desktop::WindowState::Minimized || context.windows().focused() != tids.front())
                fail("clicking a minimized app's button did not restore it");
            }
            if (!context.windows().windowsOfApp("org.screwos.ai").empty()) fail("AI window unexpectedly open");
            QAbstractButton* aibtn = tb->buttonForApp("org.screwos.ai");
            if (aibtn == nullptr) fail("AI is not pinned to the taskbar by default");
            else {
              aibtn->click();
              pump();
              if (context.windows().windowsOfApp("org.screwos.ai").empty()) fail("clicking a pinned app did not launch it");
            }
          }
          // Flyouts open and close.
          for (const char* which : {"volume", "calendar", "network"}) {
            tb->openFlyout(which);
            pump();
            if (tb->activeFlyout() == nullptr || !tb->activeFlyout()->isVisible()) {
              std::cerr << "flyout did not open: " << which << "\n";
              code = 1;
            }
            snap(which);
            tb->closeFlyout();
            pump();
            if (tb->activeFlyout() != nullptr) fail("flyout did not close");
          }
          // Quick settings: opens, tiles reflect real availability (no NetworkManager here -> disabled, not faked).
          tb->openFlyout("quick");
          pump();
          if (tb->activeFlyout() == nullptr) fail("Quick settings did not open");
          else {
            auto* qf = tb->activeFlyout();
            for (const char* tile : {"wifi", "airplane", "batterysaver", "darkmode", "dnd"}) {
              bool found = false;
              for (auto* b : qf->findChildren<QPushButton*>("tile"))
                if (b->property("tileName").toString() == tile) found = true;
              if (!found) {
                std::cerr << "missing quick tile " << tile << "\n";
                code = 1;
              }
            }
            auto tileFor = [&](const char* n) -> QPushButton* {
              for (auto* b : qf->findChildren<QPushButton*>("tile"))
                if (b->property("tileName").toString() == n) return b;
              return nullptr;
            };
            if (tb->controls()->networkAvailable() == tileFor("wifi")->isEnabled()) { /* enabled state mirrors availability */ }
            else fail("Wi-Fi tile enabled state does not match NetworkManager availability");
            // Do Not Disturb really changes behaviour: with it on, notifications are recorded but no toast shows.
            const bool dndBefore = context.themes().config().getString("notify.dnd") == "1";
            tileFor("dnd")->click();
            pump();
            if ((context.themes().config().getString("notify.dnd") == "1") == dndBefore) fail("DND tile did not toggle the setting");
            snap("quick");
            tileFor("dnd")->click();
            pump();
            // Dark mode tile switches the theme mode and back.
            const auto modeBefore = context.themes().theme().mode;
            tileFor("darkmode")->click();
            pump();
            if (context.themes().theme().mode == modeBefore) fail("Dark mode tile did not change the theme");
            tileFor("darkmode")->click();
            pump();
            if (context.themes().theme().mode != modeBefore) fail("Dark mode tile did not switch back");
            // Wi-Fi list page is reachable even without NetworkManager (its button is disabled then).
            if (qf->findChild<QPushButton*>("wifiNetworks") == nullptr) fail("Wi-Fi networks button missing");
          }
          tb->closeFlyout();
          pump();
          // Notification center: lists what was recorded, groups, dismisses, clears; DND switch works.
          {
            auto* nm = shell.notifications();
            nm->clear();
            shell.showNotification("Alpha", "first body", "Files");
            shell.showNotification("Beta", "second body", "AI");
            shell.showNotification("Gamma", "third body", "Files");
            pump();
            if (nm->count() != 3) fail("notifications were not recorded");
            shell.showNotificationCenter();
            pump();
            auto* nc = shell.notificationCenter();
            if (!nc->isVisible()) fail("notification center did not open");
            else {
              if (nc->findChildren<QPushButton*>("ncDismiss").size() != 3) fail("notification center does not list every notification");
              if (nc->findChild<QPushButton*>("ncClearGroup:Files") == nullptr || nc->findChild<QPushButton*>("ncClearGroup:AI") == nullptr) fail("notifications are not grouped by app");
              snap("notifications");
              nc->findChildren<QPushButton*>("ncDismiss").first()->click();
              pump();
              if (nm->count() != 2) fail("dismiss did not remove one notification");
              nc->findChild<QPushButton*>("ncClearGroup:AI")->click();
              pump();
              if (nm->count() != 1) fail("clear group did not remove the group");
              nc->findChild<QPushButton*>("ncClearAll")->click();
              pump();
              if (nm->count() != 0) fail("clear all did not clear");
              const bool dnd0 = nc->doNotDisturb();
              nc->findChild<QPushButton*>("ncDnd")->click();
              pump();
              if (nc->doNotDisturb() == dnd0) fail("DND switch in the notification center did not toggle");
              nc->findChild<QPushButton*>("ncDnd")->click();
              nc->close();
            }
          }
          // Clock format setting, Show desktop, lock, middle-click close.
          {
            context.themes().setSetting("clock.format", "12");
            tb->reload();
            if (!(tb->clockText().contains("AM") || tb->clockText().contains("PM"))) fail("12-hour clock setting not applied");
            context.themes().setSetting("clock.format", "24");
            tb->reload();
            if (tb->clockText().contains("M")) fail("24-hour clock setting not applied");
            int visibleBefore = 0;
            for (auto id : context.windows().all()) {
              auto* w = context.windows().find(id);
              if (w != nullptr && w->state != screw::desktop::WindowState::Minimized) ++visibleBefore;
            }
            shell.showDesktop();
            int visibleAfter = 0;
            for (auto id : context.windows().all()) {
              auto* w = context.windows().find(id);
              if (w != nullptr && w->state != screw::desktop::WindowState::Minimized) ++visibleAfter;
            }
            if (visibleBefore == 0 || visibleAfter != 0) fail("Show desktop did not minimize the windows");
            shell.showDesktop();
            int visibleBack = 0;
            for (auto id : context.windows().all()) {
              auto* w = context.windows().find(id);
              if (w != nullptr && w->state != screw::desktop::WindowState::Minimized) ++visibleBack;
            }
            if (visibleBack != visibleBefore) fail("second Show desktop did not restore the windows");
            // Lock: pin changes through the Start menu are ignored while locked.
            context.themes().setSetting("taskbar.locked", "1");
            sm->pinToTaskbar("org.screwos.sysinfo", true);
            pump();
            if (tb->buttonForApp("org.screwos.sysinfo") != nullptr) fail("pinning worked although the taskbar is locked");
            context.themes().setSetting("taskbar.locked", "0");
            // Middle-click on an app button asks to close that app.
            QString closed;
            auto conn = QObject::connect(tb, &screw::shell::Taskbar::closeRequested, [&](const QString& id) { closed = id; });
            if (auto* b = tb->buttonForApp("org.screwos.settings")) {
              const auto before = context.windows().windowsOfApp("org.screwos.settings").size();
              QTest_middleClick(b);
              pump();
              if (closed != "org.screwos.settings") fail("middle-click did not request closing the app");
              if (context.windows().windowsOfApp("org.screwos.settings").size() + 1 != before) fail("middle-click did not close the app's window");
            } else fail("no Settings button for the middle-click test");
            QObject::disconnect(conn);
          }
          // Global search: grouped results, keyboard navigation, fixed commands, opening files.
          {
            shell.showStartMenu();
            sm->searchField()->setText("dark");
            pump();
            if (!sm->resultIds().contains("cmd:darkmode") || !sm->resultCategories().contains("Commands")) fail("search 'dark' did not offer the dark mode command");
            snap("search-commands");
            const int idx = static_cast<int>(sm->resultIds().indexOf("cmd:darkmode"));
            while (sm->selectedIndex() != idx) {
              key(sm->searchField(), Qt::Key_Down);
              if (sm->selectedIndex() == 0) break;
            }
            if (sm->selectedIndex() != idx) fail("arrow keys did not reach the command");
            const auto modeBefore = context.themes().theme().mode;
            key(sm->searchField(), Qt::Key_Return);
            pump();
            if (context.themes().theme().mode == modeBefore) fail("Enter on a command result did not run it");
            shell.runCommand("cmd:darkmode");
            if (context.themes().theme().mode != modeBefore) fail("running the command again did not switch back");
            shell.runCommand("cmd:rm -rf /");  // unknown ids are ignored
            shell.showStartMenu();
            sm->searchField()->setText("a");
            pump();
            if (sm->resultIds().size() > 1) {
              key(sm->searchField(), Qt::Key_Down);
              if (sm->selectedIndex() != 1) fail("Down arrow did not move the selection");
              key(sm->searchField(), Qt::Key_Up);
              if (sm->selectedIndex() != 0) fail("Up arrow did not move the selection back");
            }
            key(sm->searchField(), Qt::Key_Escape);
            if (sm->isVisible()) fail("Escape did not close search");
            // A file result opens in the matching app; a missing path is reported, not opened.
            QTemporaryDir tmp;
            const QString note = tmp.path() + "/search-note.txt";
            { QFile f(note); f.open(QIODevice::WriteOnly); f.write("hello from search"); }
            const auto histBefore = shell.notifications()->count();
            shell.openPath(note, false);
            pump();
            if (context.windows().windowsOfApp("org.screwos.notepad").empty()) fail("opening a .txt search result did not open Notepad");
            shell.openPath(tmp.path() + "/missing.txt", false);
            if (shell.notifications()->count() != histBefore + 1) fail("opening a missing file was not reported");
          }
          // Clipboard history: records copies, skips password-like text, copy again, clear.
          {
            auto* ch = tb->clipboardHistory();
            ch->clear();
            QGuiApplication::clipboard()->setText("smoke clipboard text");
            pump();
            QGuiApplication::clipboard()->setText("Tr0ub4dor&3xYz!");
            pump();
            if (ch->entries().size() != 1 || ch->entries().first().text != "smoke clipboard text") fail("clipboard history did not record exactly the non-sensitive copy");
            tb->openFlyout("clipboard");
            pump();
            auto* cf = tb->activeFlyout();
            if (cf == nullptr) fail("clipboard flyout did not open");
            else {
              snap("clipboard");
              QGuiApplication::clipboard()->setText("something else");
              pump();
              tb->closeFlyout();
              tb->openFlyout("clipboard");
              pump();
              cf = tb->activeFlyout();
              if (auto* b = cf->findChild<QPushButton*>("clip:1")) {
                b->click();
                pump();
                if (QGuiApplication::clipboard()->text() != "smoke clipboard text") fail("copy again did not restore the text");
              } else fail("clipboard entry button missing");
              tb->openFlyout("clipboard");
              pump();
              cf = tb->activeFlyout();
              cf->findChild<QLineEdit*>("clipSearch")->setText("zzz-no-match");
              pump();
              for (auto* b : cf->findChildren<QPushButton*>(QRegularExpression("^clip:")))
                if (b->isVisible()) fail("clipboard search did not filter");
              cf->findChild<QPushButton*>("clipClear")->click();
              pump();
              if (!ch->entries().isEmpty()) fail("clipboard clear did not forget the history");
              tb->closeFlyout();
            }
          }
          // Power: the panel opens; actions go through the confirmation path (dry-run here: nothing is executed).
          qputenv("SCREW_POWER_DRY_RUN", "1");
          shell.showStartMenu();
          sm->findChild<QPushButton*>("startPower")->click();
          if (!sm->powerPanelVisible()) fail("Power panel did not open");
          snap("start-power");
          sm->findChild<QPushButton*>("powerShutdown")->click();
          pump();
          if (sm->isVisible()) fail("Power action left the menu open");
          if (shell.notificationHistory().isEmpty() || !shell.notificationHistory().first().contains("systemctl poweroff")) fail("Shut down did not request 'systemctl poweroff'");
          // Settings button opens the Settings app.
          const auto setBefore = context.windows().windowsOfApp("org.screwos.settings").size();
          shell.showStartMenu();
          sm->findChild<QPushButton*>("startSettings")->click();
          pump();
          if (context.windows().windowsOfApp("org.screwos.settings").size() == setBefore && setBefore == 0) fail("Settings button did not open Settings");
          std::cout << "taskbar/start interactions checked; taskbar apps: " << tb->pinnedAppIds().join(",").toStdString() << " | running: " << tb->runningAppIds().join(",").toStdString() << "\n";
        }
        // ---- the applications really work (driven without a mouse) ----
        auto contentOf = [&](const char* appId) -> QWidget* {
          const auto ids = context.windows().windowsOfApp(appId);
          if (ids.empty()) return nullptr;
          auto* f = shell.frameFor(ids.front());
          return f != nullptr ? f->content() : nullptr;
        };
        const QString tmp = QDir::tempPath() + "/screw-smoke-" + QString::number(QCoreApplication::applicationPid());
        QDir().mkpath(tmp);
        if (QWidget* np = contentOf("org.screwos.notepad")) {
          QFile f(tmp + "/in.txt");
          if (f.open(QIODevice::WriteOnly)) f.write("alpha\nbeta\n");
          f.close();
          const bool opened = screw::shell::notepadOpenForTest(np, tmp + "/in.txt");
          const bool text = screw::shell::notepadTextForTest(np) == "alpha\nbeta\n";
          const bool saved = screw::shell::notepadSaveForTest(np, tmp + "/out.txt");
          QFile g(tmp + "/out.txt");
          const bool same = g.open(QIODevice::ReadOnly) && g.readAll() == QByteArray("alpha\nbeta\n");
          std::cout << "notepad: open=" << opened << " text=" << text << " save=" << saved << " roundtrip=" << same << " title=" << np->windowTitle().toStdString() << "\n";
          if (!(opened && text && saved && same)) fail("notepad");
        } else fail("no notepad window");
        if (QWidget* calc = contentOf("org.screwos.calculator")) {
          for (const int key : {Qt::Key_1, Qt::Key_2, Qt::Key_Plus, Qt::Key_3, Qt::Key_0, Qt::Key_Return}) {
            QKeyEvent ev(QEvent::KeyPress, key, Qt::NoModifier);
            QCoreApplication::sendEvent(calc, &ev);
          }
          auto* d = calc->findChild<QLabel*>("calcDisplay");
          std::cout << "calculator: 12+30 = " << (d ? d->text().toStdString() : "?") << "\n";
          if (d == nullptr || d->text() != "42") fail("calculator");
        } else fail("no calculator window");
        if (QWidget* paint = contentOf("org.screwos.paint")) {
          screw::shell::paintStrokeForTest(paint, 4, QPoint(200, 200), QPoint(300, 300));  // rectangle outline
          screw::shell::paintStrokeForTest(paint, 6, QPoint(250, 250), QPoint(250, 250));  // flood fill inside
          const QImage img = screw::shell::paintImageForTest(paint);
          const bool outline = img.pixelColor(200, 250) == QColor(Qt::black) || img.pixelColor(201, 250) == QColor(Qt::black);
          const bool inside = img.pixelColor(250, 250) == QColor(Qt::black);
          const bool outside = img.pixelColor(400, 400) == QColor(Qt::white);
          const bool saved = screw::shell::paintSaveForTest(paint, tmp + "/p.png");
          const QImage back(tmp + "/p.png");
          std::cout << "paint: outline=" << outline << " fill-inside=" << inside << " outside-untouched=" << outside << " png=" << back.width() << "x" << back.height() << "\n";
          if (!(outline && inside && outside && saved && back.size() == QSize(640, 480))) fail("paint");
        } else fail("no paint window");
        QWidget* term = contentOf("org.screwos.terminal");
        if (term != nullptr) screw::shell::terminalSubmitForTest(term, "echo smoke-ok-$((6*7)); pwd");
        else fail("no terminal window");
        // Settings app: navigation, search, controls that really change state, confirmation dialogs.
        {
          using namespace screw::settings;
          auto pump = [] { for (int i = 0; i < 5; ++i) QCoreApplication::processEvents(); };
          SettingsWindow sw(context);
          sw.resize(1000, 660);
          sw.show();
          pump();
          if (sw.currentPageId() != "home" || sw.breadcrumb() != "Home") fail("settings: should open on Home");
          if (sw.currentPage() == nullptr || sw.currentPage()->findChildren<SettingsCard*>().isEmpty()) fail("settings: Home has no profile card");
          const int npages = static_cast<int>(sw.catalog().pages().size());
          for (const auto& p : sw.catalog().pages()) {
            if (!sw.navigateTo(p.id) || sw.currentPage() == nullptr || sw.currentPage()->pageTitle().isEmpty()) fail(("settings: cannot open " + p.id.toStdString()).c_str());
            pump();
          }
          if (!sw.canGoBack()) fail("settings: no back history");
          const QString last = sw.currentPageId();
          sw.back();
          if (sw.currentPageId() == last || !sw.canGoForward()) fail("settings: back");
          sw.forward();
          if (sw.currentPageId() != last) fail("settings: forward");
          // Search finds a single setting and opens its page.
          sw.searchField()->setText("do not disturb");
          pump();
          if (sw.searchResultTitles().isEmpty() || !sw.activateSearchResult(0) || sw.currentPageId() != "system.notifications") fail("settings: search for 'do not disturb' did not open Notifications");
          sw.searchField()->setText("zzzqqq");
          pump();
          if (!sw.searchResultTitles().isEmpty()) fail("settings: nonsense search returned results");
          sw.searchField()->clear();
          // Toggles persist through ThemeManager.
          auto* page = sw.currentPage();
          auto* dnd = page->findChild<SettingsToggle*>("dndToggle");
          if (dnd == nullptr) fail("settings: no DND toggle");
          else {
            dnd->setChecked(true);
            if (context.themes().config().getString("notify.dnd") != "1") fail("settings: DND did not persist");
            dnd->setChecked(false);
          }
          sw.navigateTo("personalization.taskbar");
          pump();
          if (auto* fmt = sw.currentPage()->findChild<SettingsDropdown*>("clockFormat")) {
            fmt->setCurrentIndex(fmt->findData("24"));
            pump();
            if (context.themes().config().getString("clock.format") != "24" || shell.taskbar()->clockText().contains("M")) fail("settings: 24-hour clock did not apply to the taskbar");
          } else fail("settings: no clock format control");
          sw.navigateTo("personalization.colors");
          if (auto* dark = sw.currentPage()->findChild<SettingsToggle*>("darkToggle")) {
            const bool was = dark->isChecked();
            dark->setChecked(!was);
            if ((context.themes().theme().mode == screw::desktop::ThemeMode::Dark) == was) fail("settings: dark mode toggle did not change the theme");
            dark->setChecked(was);
          } else fail("settings: no dark toggle");
          // Destructive actions ask first; declining changes nothing.
          int asked = 0;
          SettingsDialog::autoAnswer = [&](const QString&, const QString&) { ++asked; return false; };
          sw.navigateTo("system.notifications");
          int cleared = 0;
          QObject::connect(&context, &screw::shell::ShellContext::notificationsClearRequested, [&] { ++cleared; });
          if (auto* b = sw.currentPage()->findChild<QPushButton*>("clearNotifications")) b->click();
          SettingsDialog::autoAnswer = nullptr;
          if (asked != 1 || cleared != 0) fail("settings: Clear all must ask first and do nothing when declined");
          std::cout << "settings: " << npages << " pages open, search/back/forward/toggles ok (dialogs asked=" << asked << ", cleared=" << cleared << ")\n";
          if (qEnvironmentVariableIsSet("SCREW_SMOKE_SHOTDIR")) {
            for (const char* id : {"system.display", "system.sound"}) {
              sw.navigateTo(id);
              QElapsedTimer et;
              et.start();
              while (et.elapsed() < 1500) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
              sw.grab().save(qEnvironmentVariable("SCREW_SMOKE_SHOTDIR") + "/win-" + id + ".png");
            }
          }
          const QPixmap shotp = sw.grab();
          shotp.save(tmp + "/settings.png");
        }
        // Display and Sound pages with fake wlr-randr / wpctl / audio player scripts: controls call the right commands,
        // declined confirmations revert, missing tools give an honest "not available" state.
        {
          using namespace screw::settings;
          auto pump = [](int ms = 0) {
            QElapsedTimer et;
            et.start();
            do { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); } while (et.elapsed() < ms);
          };
          auto waitFor = [&](const std::function<bool()>& pred, int ms = 4000) {
            QElapsedTimer et;
            et.start();
            while (et.elapsed() < ms && !pred()) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            return pred();
          };
          auto script = [&](const QString& name, const QString& body) {
            const QString path = tmp + "/" + name;
            QFile f(path);
            f.open(QIODevice::WriteOnly | QIODevice::Truncate);
            f.write(("#!/bin/sh\n" + body + "\n").toUtf8());
            f.close();
            QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner);
            return path;
          };
          auto readLog = [](const QString& p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); };
          const QString randrLog = tmp + "/randr.log";
          const QString randrOut = tmp + "/randr.out";
          { QFile f(randrOut); f.open(QIODevice::WriteOnly);
            f.write("HDMI-A-1 \"Monitor A\"\n  Enabled: yes\n  Modes:\n    1920x1080 px, 60.000000 Hz (current)\n    1920x1080 px, 50.000000 Hz\n    1280x720 px, 60.000000 Hz\n  Position: 0,0\n  Transform: normal\n  Scale: 1.000000\n"
                    "eDP-1 \"Panel\"\n  Enabled: yes\n  Modes:\n    1366x768 px, 60.000000 Hz (current)\n  Position: 1920,0\n  Transform: normal\n  Scale: 1.500000\n"); }
          const QString randr = script("fake-wlr-randr", "if [ $# -eq 0 ]; then cat '" + randrOut + "'; else echo \"$@\" >> '" + randrLog + "'; fi");
          std::unique_ptr<SettingsPage> dp(createDisplayPage(context, randr));
          dp->resize(900, 700);
          dp->show();
          dp->refresh();
          if (!waitFor([&] { return dp->findChild<SettingsDropdown*>("res:HDMI-A-1") != nullptr; })) fail("display page: no resolution control for a detected monitor");
          else {
            if (dp->findChild<SettingsDropdown*>("scale:eDP-1") == nullptr || dp->findChild<SettingsToggle*>("enabled:eDP-1") == nullptr || dp->findChild<SettingsDropdown*>("arrange:eDP-1") == nullptr) fail("display page: missing controls for two monitors");
            const auto infos = dp->findChildren<DeviceInformationCard*>();
            auto* info = infos.isEmpty() ? nullptr : infos.first();
            if (info == nullptr || !info->valueOf("Current mode").contains("1920 x 1080")) fail("display page: current mode not shown from the compositor");
            if (qEnvironmentVariableIsSet("SCREW_SMOKE_SHOTDIR")) dp->grab().save(qEnvironmentVariable("SCREW_SMOKE_SHOTDIR") + "/display.png");
            // Declined confirmation -> change then revert to the previous value.
            int asked = 0;
            SettingsDialog::autoAnswer = [&](const QString&, const QString&) { ++asked; return false; };
            auto* sc = dp->findChild<SettingsDropdown*>("scale:eDP-1");
            sc->setCurrentIndex(sc->findData("2.00"));
            emit sc->activated(sc->currentIndex());
            if (!waitFor([&] { return readLog(randrLog).count('\n') >= 2; })) fail("display page: declined scale change was not reverted");
            if (asked != 1 || readLog(randrLog) != "--output eDP-1 --scale 2.00\n--output eDP-1 --scale 1.50\n") fail(("display page: scale/revert commands wrong: " + readLog(randrLog).toStdString()).c_str());
            // Accepted confirmation -> no revert.
            QFile::remove(randrLog);
            pump(300);
            SettingsDialog::autoAnswer = [&](const QString&, const QString&) { ++asked; return true; };
            auto* hz = dp->findChild<SettingsDropdown*>("hz:HDMI-A-1");
            if (hz == nullptr) fail("display page: no refresh rate control");
            else {
              hz->setCurrentIndex(hz->findData("50.000"));
              emit hz->activated(hz->currentIndex());
              if (!waitFor([&] { return asked == 2; })) fail("display page: kept change did not ask");
              pump(300);
              if (readLog(randrLog) != "--output HDMI-A-1 --mode 1920x1080@50.000Hz\n") fail(("display page: refresh rate command wrong / unexpected revert: " + readLog(randrLog).toStdString()).c_str());
            }
            // Arrangement computes a position from the other monitor's real size and scale.
            QFile::remove(randrLog);
            pump(300);
            auto* arr = dp->findChild<SettingsDropdown*>("arrange:eDP-1");
            arr->setCurrentIndex(arr->findData("below|HDMI-A-1"));
            emit arr->activated(arr->currentIndex());
            if (!waitFor([&] { return readLog(randrLog).contains("--pos"); })) fail("display page: arrangement did not run");
            else if (!readLog(randrLog).startsWith("--output eDP-1 --pos 0,1080")) fail(("display page: arrangement position wrong: " + readLog(randrLog).toStdString()).c_str());
            SettingsDialog::autoAnswer = nullptr;
          }
          // Not available: tool missing / compositor refuses.
          {
            std::unique_ptr<SettingsPage> bad(createDisplayPage(context, script("randr-fail", "echo 'failed to connect to display' >&2; exit 1")));
            bad->refresh();
            if (!waitFor([&] { auto* c = bad->cardTitled("Display settings are not available"); return c != nullptr && c->findChildren<QLabel*>().size() > 0 && c->findChild<QLabel*>() != nullptr; })) fail("display page: no 'not available' state");
            if (bad->findChild<SettingsDropdown*>() != nullptr) fail("display page: shows controls although no monitor is known");
          }
          // Sound page.
          const QString wpLog = tmp + "/wpctl.log";
          const QString wpStatus = tmp + "/wpctl.status";
          { QFile f(wpStatus); f.open(QIODevice::WriteOnly);
            f.write(QString::fromUtf8("PipeWire 'pipewire-0'\n\nAudio\n ├─ Sinks:\n │  *   48. Speakers                            [vol: 0.40]\n │      52. Headphones                          [vol: 1.00]\n ├─ Sources:\n │  *   49. Microphone                          [vol: 0.75]\n").toUtf8()); }
          const QString wpctl = script("fake-wpctl", "if [ \"$1\" = status ]; then cat '" + wpStatus + "'; else echo \"$@\" >> '" + wpLog + "'; fi");
          const QString playLog = tmp + "/play.log";
          context.setSoundPlayer(new screw::shell::SoundPlayer(SCREW_SOUNDS_SOURCE_DIR, script("fake-pw-play", "echo \"$@\" >> '" + playLog + "'")));
          std::unique_ptr<SettingsPage> sp(createSoundPage(context, wpctl));
          sp->resize(900, 800);
          sp->show();
          sp->refresh();
          auto* outDev = sp->findChild<SettingsDropdown*>("outputDevice");
          if (!waitFor([&] { return outDev != nullptr && outDev->count() == 2; })) fail("sound page: output devices not listed");
          else {
            if (outDev->value() != "48" || sp->findChild<SettingsSlider*>("outputVolume")->value() != 40 || sp->findChild<SettingsSlider*>("inputVolume")->value() != 75) fail("sound page: state does not match wpctl");
            outDev->setCurrentIndex(outDev->findData("52"));
            emit outDev->activated(outDev->currentIndex());
            if (!waitFor([&] { return readLog(wpLog).contains("set-default 52"); })) fail("sound page: device switch not sent");
            sp->findChild<SettingsSlider*>("outputVolume")->slider()->setValue(65);
            if (!waitFor([&] { return readLog(wpLog).contains("set-volume @DEFAULT_AUDIO_SINK@ 0.65"); })) fail("sound page: volume not sent");
            sp->findChild<SettingsToggle*>("outputMute")->setChecked(true);
            if (!waitFor([&] { return readLog(wpLog).contains("set-mute @DEFAULT_AUDIO_SINK@ 1"); })) fail("sound page: mute not sent");
            sp->findChild<SettingsToggle*>("inputMute")->setChecked(true);
            if (!waitFor([&] { return readLog(wpLog).contains("set-mute @DEFAULT_AUDIO_SOURCE@ 1"); })) fail("sound page: mic mute not sent");
            if (qEnvironmentVariableIsSet("SCREW_SMOKE_SHOTDIR")) sp->grab().save(qEnvironmentVariable("SCREW_SMOKE_SHOTDIR") + "/sound.png");
            // Unmute plays the unmute sound; the volume slider plays the volume sound.
            sp->findChild<SettingsToggle*>("outputMute")->setCheckedSilently(true);  // the fake wpctl never changes its status file
            sp->findChild<SettingsToggle*>("outputMute")->setChecked(false);
            if (!waitFor([&] { return readLog(playLog).contains("dialog-information.oga"); })) fail("sound page: no unmute sound");
            if (!readLog(playLog).contains("audio-volume-change.oga")) fail("sound page: no volume sound");
            // Test button.
            QFile::remove(playLog);
            auto* tb = sp->findChild<QPushButton*>("testSound");
            if (tb == nullptr || !tb->isEnabled()) fail("sound page: test button missing/disabled");
            else {
              tb->click();
              if (!waitFor([&] { return readLog(playLog).contains("complete.oga"); })) fail("sound page: test sound not played");
            }
            // Interface sounds switch persists and silences events (but not the Test button).
            auto* ui = sp->findChild<SettingsToggle*>("uiSounds");
            ui->setChecked(false);
            if (context.themes().config().getString("sound.ui.enabled") != "0") fail("sound page: interface sounds setting not saved");
            QFile::remove(playLog);
            context.sounds()->play(screw::shell::SoundPlayer::Event::Notification);
            pump(300);
            if (!readLog(playLog).isEmpty()) fail("sound page: event sound played although interface sounds are off");
            tb->click();
            if (!waitFor([&] { return readLog(playLog).contains("complete.oga"); })) fail("sound page: test sound must still play with interface sounds off");
            ui->setChecked(true);
            // Device removal is noticed while the page is open.
            { QFile f(wpStatus); f.open(QIODevice::WriteOnly | QIODevice::Truncate);
              f.write(QString::fromUtf8("PipeWire 'pipewire-0'\n\nAudio\n ├─ Sinks:\n │  *   48. Speakers                            [vol: 0.40]\n ├─ Sources:\n │  *   49. Microphone                          [vol: 0.75]\n").toUtf8()); }
            QFile::remove(playLog);
            sp->refresh();
            if (!waitFor([&] { return readLog(playLog).contains("device-removed.oga"); })) fail("sound page: no device-removed sound");
          }
          // Not available states.
          {
            std::unique_ptr<SettingsPage> dead(createSoundPage(context, script("wpctl-dead", "echo 'Could not connect to PipeWire' >&2; exit 1")));
            dead->resize(900, 700);
            dead->show();
            dead->refresh();
            if (!waitFor([&] { auto* c = dead->cardTitled("Audio is not available"); return c != nullptr && c->isVisible(); })) fail("sound page: no 'not available' state when the audio server is down");
            if (dead->findChild<QPushButton*>("testSound")->isEnabled()) fail("sound page: test button enabled without an output device");
            if (dead->cardTitled("Volume") != nullptr && dead->cardTitled("Volume")->isVisible()) fail("sound page: volume control shown without devices");
          }
          context.setSoundPlayer(new screw::shell::SoundPlayer(SCREW_SOUNDS_SOURCE_DIR, {}));
          std::cout << "settings: display + sound pages checked with fake wlr-randr/wpctl\n";
        }
        // Closing a window removes its frame and taskbar button.
        {
          const auto ids = context.windows().windowsOfApp("org.screwos.calculator");
          const int before = shell.taskbar()->windowCount();
          if (ids.empty() || !shell.closeWindow(ids.front())) fail("close calculator");
          QCoreApplication::processEvents();
          if (shell.taskbar()->windowCount() != before - 1) fail("taskbar window not removed on close");
        }
        // The terminal is asynchronous: check its output a moment later.
        if (term != nullptr) {
          QTimer::singleShot(1500, [&, term, code]() mutable {
            const QString t = screw::shell::terminalTextForTest(term);
            const bool ok = t.contains("smoke-ok-42");
            std::cout << "terminal: output has smoke-ok-42 = " << ok << "\n";
            if (!ok) {
              std::cerr << "SMOKE FAILED: terminal did not run the command\n";
              code = 1;
            }
            if (code == 0) std::cout << "SMOKE OK\n";
            app.exit(code);
          });
          return;
        }
        if (code == 0) std::cout << "SMOKE OK\n";
      }
      app.exit(code);
    });
  }
  return app.exec();
}
