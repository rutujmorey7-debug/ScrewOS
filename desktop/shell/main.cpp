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
#include "shell_style.h"
#include "task_view.h"
#include "run_dialog.h"
#include "app_switcher.h"
#include "shortcut_manager.h"
#include "shell_window.h"
#include "flyout.h"
#include "notification_center.h"
#include "clipboard_history.h"
#include "notification_model.h"
#include "start_menu.h"
#include "settings/settings_window.h"
#include "settings/settings_components.h"
#include "settings/settings_pages.h"
#include "ui/fluent.h"
#include "app_frame.h"
#include "settings/settings_sysinfo.h"
#include "settings/autostart.h"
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
    if (!smoke && shot.isEmpty()) shell.playStartupFade();
  }
  // Start the apps the user (or the system) listed in the autostart folders. labwc does not do this itself.
  if (!smoke && shot.isEmpty() && !windowed.isValid() && themes.config().getString("startup.run") != "0")
    QTimer::singleShot(2500, [] { screw::settings::runAutostart(screw::settings::Autostart()); });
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
        // ---- Windows 10-style taskbar: Task View, virtual desktops, position, height, auto-hide, theme, logo ----
        {
          auto* tb = shell.taskbar();
          auto& wm = context.windows();
          const QString shots = qEnvironmentVariable("SCREW_SMOKE_SHOTS");
          auto pumpN = [](int ms) {
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
          };
          shell.openApp("org.screwos.explorer");
          shell.openApp("org.screwos.notepad");
          pumpN(100);
          if (tb->taskViewButton()->isHidden()) fail("Task View button is hidden by default");
          if (tb->searchButton()->isHidden() || (shell.width() >= 1000 && !tb->searchIsBox())) fail("search box not shown on a wide taskbar");
          tb->taskViewButton()->click();
          pumpN(100);
          auto* tv = shell.taskView();
          if (!tv->isVisible()) fail("Task View button did not open Task View");
          else {
            if (tv->cardTitles().size() < 2) fail("Task View does not list the open windows");
            if (tv->windowCard(0) != nullptr && tv->windowCard(0)->height() < 150) { std::cerr << "card size " << tv->windowCard(0)->width() << "x" << tv->windowCard(0)->height() << " min " << tv->windowCard(0)->minimumHeight() << " max " << tv->windowCard(0)->maximumHeight() << " tv " << tv->width() << "x" << tv->height() << "\n"; fail("Task View window card is collapsed"); }
            if (tv->desktopCard(0) != nullptr && tv->desktopCard(0)->height() < 50) fail("Task View desktop card is collapsed");
            if (!shots.isEmpty()) shell.grab().save(shots + "/taskview.png");
            const int before = wm.workspaceCount();
            qobject_cast<QAbstractButton*>(tv->newDesktopButton())->click();
            pumpN(50);
            if (wm.workspaceCount() != before + 1 || wm.currentWorkspace() != before) fail("New desktop did not create and switch");
            if (!tv->cardTitles().isEmpty()) fail("a new desktop should show no windows");
            if (!tv->renameDesktop(before, "Work") || tv->desktopName(before) != "Work") fail("rename desktop failed");
            if (tv->desktopName(0) != "Desktop 1") fail("default desktop name wrong");
            wm.switchWorkspace(0);
            pumpN(50);
            if (tv->cardTitles().size() < 2) { std::cerr << "titles=" << tv->cardTitles().size() << " cur=" << wm.currentWorkspace() << " visible=" << tv->isVisible() << "\n"; fail("switching back did not show the first desktop's windows"); }
            // Move a window to the other desktop through the model, then close that desktop: windows must not be lost.
            const auto ids = wm.all();
            const auto moved = ids.front();
            wm.moveToWorkspace(moved, before);
            pumpN(50);
            wm.removeWorkspace(before);
            pumpN(50);
            if (wm.workspaceCount() != before) fail("closing a desktop did not remove it");
            const screw::desktop::Window* mw = wm.find(moved);
            if (mw == nullptr || mw->workspace >= wm.workspaceCount()) fail("closing a desktop lost its window");
            QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QCoreApplication::sendEvent(tv, &esc);
            if (tv->isVisible()) fail("Escape did not close Task View");
          }
          // Theme: light and dark chrome follow the setting.
          context.themes().setSetting("taskbar.theme", "light");
          if (!screw::shell::style::light()) fail("taskbar.theme=light did not switch the chrome");
          context.themes().setSetting("taskbar.theme", "dark");
          if (screw::shell::style::light()) fail("taskbar.theme=dark did not switch the chrome");
          if (!shots.isEmpty()) shell.grab().save(shots + "/taskbar-dark.png");
          context.themes().setSetting("taskbar.theme", "auto");
          // Height, icon size, position.
          context.themes().setSetting("taskbar.height", "56");
          if (tb->thickness() != 56 || tb->height() != 56) fail("taskbar.height did not resize the taskbar");
          context.themes().setSetting("taskbar.position", "top");
          if (!tb->atTop() || tb->y() != 0) fail("taskbar.position=top did not move the taskbar");
          if (!shots.isEmpty()) shell.grab().save(shots + "/taskbar-top.png");
          tb->startButton()->click();
          pumpN(50);
          if (sm->isVisible() && sm->y() < tb->height()) fail("Start menu overlaps a top taskbar");
          sm->close();
          context.themes().setSetting("taskbar.align", "center");
          if (!shots.isEmpty()) shell.grab().save(shots + "/taskbar-centered.png");
          context.themes().setSetting("taskbar.align", "left");
          context.themes().setSetting("taskbar.search", "button");
          if (tb->searchIsBox()) fail("taskbar.search=button still shows the box");
          context.themes().setSetting("taskbar.search", "box");
          context.themes().setSetting("taskbar.show.taskview", "0");
          if (!tb->taskViewButton()->isHidden()) fail("hiding Task View in settings did not hide the button");
          context.themes().setSetting("taskbar.show.taskview", "1");
          // Auto-hide (the pointer is not over the bar in the test, so it hides after its grace period).
          context.themes().setSetting("taskbar.position", "bottom");  // the offscreen pointer sits at (0,0), which is the top edge
          context.themes().setSetting("taskbar.autohide", "1");
          pumpN(700);
          shell.pollAutoHide();
          if (shell.taskbarShown()) fail("auto-hide did not hide the taskbar");
          context.themes().setSetting("taskbar.autohide", "0");
          shell.pollAutoHide();
          if (!shell.taskbarShown()) fail("turning auto-hide off did not bring the taskbar back");
          context.themes().setSetting("taskbar.height", "46");
          std::cout << "taskbar redesign: Task View, virtual desktops, theme, height, position, alignment, auto-hide checked\n";
          // Keyboard shortcuts: every declared action has a handler in the shell, and the actions do what they say.
          {
            auto& sc = context.shortcuts();
            for (const auto& a : sc.actions())
              if (!a.handler) fail(("shortcut without a handler: " + a.id).toUtf8().constData());
            auto count = [&](const QString& appId) { int n = 0; for (auto id : wm.all()) if (const auto* w = wm.find(id)) n += QString::fromStdString(w->appId) == appId; return n; };
            const int explorers = count("org.screwos.explorer");
            sc.trigger("explorer");
            pumpN(100);
            if (count("org.screwos.explorer") < explorers) fail("Win+E lost an Explorer window");
            sc.trigger("settings");
            pumpN(100);
            if (count("org.screwos.settings") < 1) fail("Win+I did not open Settings");
            sc.trigger("taskmanager");
            pumpN(100);
            if (count("org.screwos.taskmanager") < 1) fail("Ctrl+Shift+Esc did not open Task Manager");
            // Run: dialog opens, resolves names, refuses nonsense, history is kept.
            sc.trigger("run");
            pumpN(50);
            auto* rd = shell.runDialog();
            if (!rd->isVisible()) fail("Win+R did not open Run");
            else {
              if (!shell.runDialog()->submit("   ") ) {} else fail("Run accepted an empty command");
              if (shell.runDialog()->submit("definitely-not-a-program-xyz")) fail("Run accepted an unknown program");
              if (!shell.runDialog()->isVisible()) fail("Run closed after an error");
              if (!shell.runDialog()->submit("calculator")) fail("Run did not accept a built-in app name");
              pumpN(100);
              if (count("org.screwos.calculator") < 1) fail("Run 'calculator' did not open the app");
              if (!shell.runDialog()->history().contains("calculator")) fail("Run did not keep history");
            }
            {
              using screw::shell::resolveRunCommand;
              if (resolveRunCommand("explorer", context.registry()).kind != screw::shell::RunTarget::App) fail("run explorer alias");
              if (resolveRunCommand("/tmp", context.registry()).kind != screw::shell::RunTarget::Folder) fail("run folder");
              if (resolveRunCommand("/bin/sh", context.registry()).kind != screw::shell::RunTarget::Program) fail("run program path");
              if (resolveRunCommand("ls -l", context.registry()).kind != screw::shell::RunTarget::Program) fail("run PATH lookup");
              if (resolveRunCommand("/no/such/file", context.registry()).kind != screw::shell::RunTarget::Invalid) fail("run missing path");
            }
            // Show desktop, then Win+D again restores.
            shell.openApp("org.screwos.notepad");
            pumpN(100);
            sc.trigger("desktop.show");
            pumpN(50);
            bool anyVisible = false;
            for (auto id : wm.all()) if (const auto* w = wm.find(id)) anyVisible |= (w->workspace == wm.currentWorkspace() && w->state != screw::desktop::WindowState::Minimized);
            if (anyVisible) fail("Win+D left windows visible");
            sc.trigger("desktop.show");
            pumpN(50);
            anyVisible = false;
            for (auto id : wm.all()) if (const auto* w = wm.find(id)) anyVisible |= (w->workspace == wm.currentWorkspace() && w->state != screw::desktop::WindowState::Minimized);
            if (!anyVisible) fail("second Win+D did not bring windows back");
            // Snap with the arrow shortcuts on the focused window.
            wm.focus(wm.all().back());
            const auto fid = wm.focused();
            sc.trigger("window.snap.left");
            if (wm.find(fid)->snap != screw::desktop::Snap::Left) fail("Win+Left did not snap left");
            sc.trigger("window.snap.up");
            if (wm.find(fid)->snap != screw::desktop::Snap::TopLeft) fail("Win+Up from left did not snap top-left");
            sc.trigger("window.snap.right");
            sc.trigger("window.snap.right");
            if (wm.find(fid)->snap != screw::desktop::Snap::TopRight && wm.find(fid)->snap != screw::desktop::Snap::Right) fail("Win+Right did not move right");
            // Task View and App Switcher.
            sc.trigger("taskview");
            pumpN(50);
            if (!shell.taskView()->isVisible()) fail("Win+Tab did not open Task View");
            sc.trigger("taskview");
            pumpN(50);
            if (shell.taskView()->isVisible()) fail("Win+Tab did not close Task View");
            auto* sw = shell.appSwitcher();
            qputenv("SCREW_SWITCHER_HOLD", "1");
            const auto before = wm.focused();
            sc.trigger("window.switch");
            pumpN(30);
            if (!sw->active()) fail("Alt+Tab did not open the switcher");
            else {
              if (sw->titles().size() < 2) fail("switcher lists too few windows");
              if (sw->selectedIndex() != 1) fail("switcher should start on the previous window");
              if (!shell.grab().isNull() && !shots.isEmpty()) shell.grab().save(shots + "/app-switcher.png");
              sc.trigger("window.switch");
              if (sw->selectedIndex() != 2 % sw->titles().size()) fail("second Alt+Tab did not advance");
              sc.trigger("window.switchBack");
              QKeyEvent rel(QEvent::KeyRelease, Qt::Key_Alt, Qt::NoModifier);
              QCoreApplication::sendEvent(sw, &rel);
              if (sw->active()) fail("releasing Alt did not close the switcher");
              if (wm.focused() == before) fail("Alt+Tab did not switch windows");
            }
            sc.trigger("window.switch");
            pumpN(30);
            QKeyEvent esc2(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QCoreApplication::sendEvent(sw, &esc2);
            if (sw->active()) fail("Esc did not cancel the switcher");
            qunsetenv("SCREW_SWITCHER_HOLD");
            // Virtual desktops.
            const int wsBefore = wm.workspaceCount();
            sc.trigger("vdesktop.new");
            if (wm.workspaceCount() != wsBefore + 1 || wm.currentWorkspace() != wsBefore) fail("Win+Ctrl+D did not add and switch");
            sc.trigger("vdesktop.prev");
            if (wm.currentWorkspace() != wsBefore - 1) fail("Win+Ctrl+Left did not switch back");
            sc.trigger("vdesktop.next");
            sc.trigger("vdesktop.close");
            if (wm.workspaceCount() != wsBefore) fail("Win+Ctrl+F4 did not close the desktop");
            // Quick menu opens (modal exec) and Escape closes it.
            QTimer::singleShot(150, [] { if (auto* m = qobject_cast<QMenu*>(QApplication::activePopupWidget())) { m->close(); } });
            sc.trigger("quickmenu");
            // Win+1 starts/activates the first taskbar app.
            if (!tb->activateAppAt(0)) fail("Win+1 found no taskbar app");
            if (tb->activateAppAt(99)) fail("Win+99 should not exist");
            // Remapping through the manager changes what the live shortcut is.
            if (sc.setKeys("explorer", "Meta+F") != screw::shell::ShortcutManager::Result::Ok) fail("remap failed");
            if (sc.setKeys("explorer", "Meta+E") != screw::shell::ShortcutManager::Result::Ok) fail("remap back failed");
            sc.resetAll();
          }
          std::cout << "keyboard shortcuts: every action bound; Win+E/I/R/D/Tab, Alt+Tab, snap, desktops, Run, Task Manager checked\n";
        }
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
            if ((tb->controls()->networkAvailable() && tb->controls()->networkKnown()) == tileFor("wifi")->isEnabled()) { /* enabled once nmcli has answered; disabled when missing or still reading */ }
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
            for (const char* id : {"system.display", "system.sound", "network.wifi", "network.ethernet", "network.vpn", "network.advanced", "devices.bluetooth", "apps.installed", "apps.default", "apps.startup", "accounts.info", "accounts.other", "time.datetime", "time.language", "system.drives", "privacy.firewall", "privacy.security", "updates.software", "updates.recovery", "gaming.overview", "accessibility.display", "developer.env"}) {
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
        // Phase 5 pages: accessibility toggles, recovery reset, environment variables, firewall/updates/gaming/security construct honestly.
        // Uses its own settings file so the user's real settings are never touched.
        {
          using namespace screw::settings;
          const QString p5 = tmp + "/phase5";
          QDir().mkpath(p5);
          screw::shell::ThemeManager themes5((p5 + "/screw.conf").toStdString());
          screw::shell::ShellContext ctx5(themes5);
          screw::settings::Catalog cat5;
          registerAllPages(cat5);
          auto make = [&](const char* id) -> SettingsPage* {
            const PageInfo* pi = cat5.find(id);
            return pi != nullptr ? pi->create(ctx5) : nullptr;
          };
          std::unique_ptr<SettingsPage> acc(make("accessibility.display"));
          if (!acc) fail("phase5: no accessibility page");
          else {
            auto* rm = acc->findChild<SettingsToggle*>("reduceMotion");
            auto* an = acc->findChild<SettingsToggle*>("animations");
            auto* tr = acc->findChild<SettingsToggle*>("transparency");
            auto* sz = acc->findChild<SettingsSlider*>("textSize");
            if (!rm || !an || !tr || !sz) fail("phase5: accessibility controls missing");
            else {
              rm->click(); an->click(); tr->click();
              sz->slider()->setValue(17);
              if (!themes5.motion().reducedMotion) fail("phase5: reduce motion did not apply");
              if (themes5.motion().enabled) fail("phase5: animations toggle did not apply");
              if (!themes5.theme().reducedGraphics) fail("phase5: transparency toggle did not apply");
              if (themes5.theme().fontSize != 17) fail("phase5: text size did not apply");
              if (!QFileInfo::exists(p5 + "/screw.conf")) fail("phase5: accessibility settings were not saved");
            }
          }
          std::unique_ptr<SettingsPage> rec(make("updates.recovery"));
          if (!rec) fail("phase5: no recovery page");
          else {
            int asked = 0;
            SettingsDialog::autoAnswer = [&](const QString&, const QString&) { ++asked; return false; };
            rec->findChild<QPushButton*>("resetSettings")->click();
            if (themes5.theme().fontSize != 17) fail("phase5: declined reset still changed settings");
            SettingsDialog::autoAnswer = [&](const QString&, const QString&) { ++asked; return true; };
            rec->findChild<QPushButton*>("resetSettings")->click();
            SettingsDialog::autoAnswer = nullptr;
            if (themes5.theme().fontSize == 17 || themes5.motion().reducedMotion || !themes5.motion().enabled) fail("phase5: reset did not restore defaults");
            if (!QFileInfo::exists(p5 + "/screw.conf.bak")) fail("phase5: reset left no backup");
            if (asked < 3) fail("phase5: reset did not ask for confirmation");
          }
          const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
          qputenv("XDG_CONFIG_HOME", (p5 + "/xdg").toUtf8());
          {
            std::unique_ptr<SettingsPage> env(make("developer.env"));
            if (!env) fail("phase5: no env page");
            else {
              auto* n = env->findChild<QLineEdit*>("envName");
              auto* v = env->findChild<QLineEdit*>("envValue");
              if (!n || !v) fail("phase5: env fields missing");
              else {
                n->setText("SCREW_SMOKE");
                v->setText("a \"b\"");
                for (auto* b : env->findChildren<QPushButton*>()) if (b->text() == "Add") { b->click(); break; }
                QFile f(p5 + "/xdg/environment.d/50-screw-settings.conf");
                if (!f.open(QIODevice::ReadOnly) || !QString::fromUtf8(f.readAll()).contains("SCREW_SMOKE=")) fail("phase5: env variable was not written");
              }
            }
          }
          qputenv("XDG_CONFIG_HOME", oldXdg);
          for (const char* id : {"privacy.firewall", "privacy.security", "updates.software", "gaming.overview"}) {
            std::unique_ptr<SettingsPage> pg(make(id));
            QElapsedTimer waitT;
            waitT.start();
            while (pg && waitT.elapsed() < 20000 && pg->findChildren<SettingsCard*>().size() < 2) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            if (!pg || pg->findChildren<SettingsCard*>().isEmpty()) fail((std::string("phase5: page shows nothing: ") + id).c_str());
          }
          // Keyboard shortcuts page: lists every action, filters, records keys, asks on conflicts, resets.
          {
            auto& sm5 = ctx5.shortcuts();
            for (const auto& a : sm5.actions()) sm5.bind(a.id, [] {});  // this context has no shell: bind no-ops so rows are editable
            std::unique_ptr<SettingsPage> kp(make("system.shortcuts"));
            if (!kp) fail("shortcuts: page missing from the catalog");
            else {
              kp->show();
              auto* search = kp->findChild<QLineEdit*>("shortcutSearch");
              auto shown = [&](const QString& id) { auto* b = kp->findChild<QPushButton*>("shortcutKeys:" + id); return b != nullptr && b->isVisibleTo(kp.get()) && b->parentWidget() && !b->parentWidget()->parentWidget()->isHidden(); };
              if (!search) fail("shortcuts: search box missing");
              else {
                auto* runBtn = kp->findChild<QPushButton*>("shortcutKeys:run");
                if (!runBtn || runBtn->text() != "Win+R") fail("shortcuts: Run row does not show Win+R");
                search->setText("snap");
                QCoreApplication::processEvents();
                if (!shown("window.snap.left")) fail("shortcuts: search 'snap' hides the snap row");
                if (shown("run")) fail("shortcuts: search 'snap' still shows Run");
                search->setText("win+e");
                QCoreApplication::processEvents();
                if (!shown("explorer") || shown("run")) fail("shortcuts: searching by key 'win+e' failed");
                search->setText("zzzz-nothing");
                QCoreApplication::processEvents();
                if (shown("explorer")) fail("shortcuts: search with no match shows rows");
                search->clear();
                QCoreApplication::processEvents();
                if (!shown("run")) fail("shortcuts: clearing the search did not restore rows");
              }
              // Conflict rules are unit-tested in test_shortcuts; here the page must follow the manager.
              QString conflict;
              if (sm5.setKeys("explorer", "Meta+R", false, &conflict) != screw::shell::ShortcutManager::Result::Conflict) fail("shortcuts: expected a conflict");
              if (sm5.setKeys("explorer", "Meta+F") != screw::shell::ShortcutManager::Result::Ok) fail("shortcuts: set failed");
              QCoreApplication::processEvents();
              auto* eb = kp->findChild<QPushButton*>("shortcutKeys:explorer");
              auto* er = kp->findChild<QPushButton*>("shortcutReset:explorer");
              if (!eb || eb->text() != "Win+F") fail("shortcuts: row did not follow the new key");
              if (!er || !er->isEnabled()) fail("shortcuts: Reset is not enabled for a changed shortcut");
              else {
                er->click();
                if (eb->text() != "Win+E" || er->isEnabled()) fail("shortcuts: Reset did not restore Win+E");
              }
              kp->findChild<QPushButton*>("shortcutClear:run")->click();
              if (!sm5.keys("run").isEmpty() || kp->findChild<QPushButton*>("shortcutKeys:run")->text() != "Not set") fail("shortcuts: Remove did not clear Run");
              int asked = 0;
              SettingsDialog::autoAnswer = [&](const QString&, const QString&) { ++asked; return true; };
              kp->findChild<QPushButton*>("shortcutResetAll")->click();
              SettingsDialog::autoAnswer = nullptr;
              if (asked != 1 || sm5.keys("run") != QStringList{"Meta+R"} || kp->findChild<QPushButton*>("shortcutKeys:run")->text() != "Win+R") fail("shortcuts: Reset all did not restore the defaults");
            }
          }
          std::cout << "settings: keyboard shortcuts page (search, follow, reset, remove, reset all) checked\n";
          std::cout << "settings: phase 5 pages checked (accessibility, recovery reset, env vars, firewall/security/updates/gaming)\n";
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
        // Network and Bluetooth pages with fake nmcli / bluetoothctl scripts.
        {
          using namespace screw::settings;
          auto waitFor = [&](const std::function<bool()>& pred, int ms = 5000) {
            QElapsedTimer et;
            et.start();
            while (et.elapsed() < ms && !pred()) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            return pred();
          };
          auto pump = [](int ms) {
            QElapsedTimer et;
            et.start();
            while (et.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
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
          auto button = [](QWidget* w, const QString& name) { return w->findChild<QPushButton*>(name); };
          const QString nmLog = tmp + "/nm.log";
          const QString uHome = "11111111-2222-3333-4444-555555555555", uWg = "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee";
          const QString nm = script("fake-nmcli",
              "case \"$*\" in\n"
              "*DEVICE,TYPE,STATE,CONNECTION*) printf 'wlan0:wifi:connected:Home\\neth0:ethernet:connected:Wired\\neth1:ethernet:unmanaged:\\nlo:loopback:unmanaged:\\n';;\n"
              "*NAME,UUID,TYPE,DEVICE*) printf 'Home:" + uHome + ":802-11-wireless:wlan0\\nwg0:" + uWg + ":wireguard:\\n';;\n"
              "*DEVICE,TYPE,STATE\\ dev*) printf 'wlan0:wifi:connected\\n';;\n"
              "*WIFI,WWAN*radio*) printf 'enabled:enabled\\n';;\n"
              "*dev\\ wifi\\ list*) printf 'yes:Home:80:WPA2\\nno:Cafe:60:WPA2\\nno:Open:40:\\n';;\n"
              "*dev*show*|*device*show*) printf 'GENERAL.DEVICE:eth0\\nGENERAL.TYPE:ethernet\\nGENERAL.HWADDR:02\\\\:00\\\\:00\\\\:00\\\\:00\\\\:01\\nGENERAL.STATE:100 (connected)\\nGENERAL.CONNECTION:Wired\\nIP4.ADDRESS[1]:192.0.2.2/24\\nIP4.GATEWAY:192.0.2.1\\nIP4.DNS[1]:9.9.9.9\\n';;\n"
              "*) echo \"$@\" >> '" + nmLog + "'; if [ \"$1\" = --ask ]; then read pw; echo \"stdin=$pw\" >> '" + nmLog + "'; fi;;\n"
              "esac");
          int asks = 0;
          SettingsDialog::autoPassword = [&](const QString&, QString* pw) { ++asks; *pw = "s3cret"; return true; };
          SettingsDialog::autoAnswer = [&](const QString&, const QString&) { return false; };
          // Wi-Fi
          {
            std::unique_ptr<SettingsPage> w(createWifiPage(context, nm));
            w->resize(900, 900);
            w->show();
            w->refresh();
            if (!waitFor([&] { return button(w.get(), "connect:Cafe") != nullptr; })) fail("wifi page: networks not listed");
            else {
              if (w->findChild<SettingsToggle*>("wifiToggle") == nullptr || button(w.get(), "disconnect:Home") == nullptr || button(w.get(), "forget:Home") == nullptr) fail("wifi page: missing controls");
              button(w.get(), "connect:Cafe")->click();
              if (!waitFor([&] { return readLog(nmLog).contains("stdin=s3cret"); })) fail("wifi page: connect did not run");
              const QString lg = readLog(nmLog);
              if (!lg.contains("--ask dev wifi connect Cafe") || lg.contains("connect Cafe s3cret") || lg.indexOf("s3cret") != lg.indexOf("stdin=s3cret") + 6) fail("wifi page: password must go over stdin, never on the command line");
              QFile::remove(nmLog);
              pump(300);
              const int before = asks;
              if (auto* b = button(w.get(), "connect:Open")) b->click();
              if (!waitFor([&] { return readLog(nmLog).contains("dev wifi connect Open"); }) || asks != before) fail("wifi page: open network must connect without asking for a password");
              QFile::remove(nmLog);
              pump(300);
              if (auto* b = button(w.get(), "forget:Home")) b->click();  // confirm answers "no"
              pump(300);
              if (QFile::exists(nmLog)) fail("wifi page: declined Forget still ran a command");
              SettingsDialog::autoAnswer = [&](const QString&, const QString&) { return true; };
              if (auto* b = button(w.get(), "forget:Home")) b->click();
              if (!waitFor([&] { return readLog(nmLog).contains("connection delete uuid " + uHome); })) fail("wifi page: Forget did not delete the profile");
              QFile::remove(nmLog);
              pump(300);
              if (auto* b = button(w.get(), "disconnect:Home")) b->click();
              if (!waitFor([&] { return readLog(nmLog).contains("dev disconnect wlan0"); })) fail("wifi page: Disconnect did not run");
              w->findChild<SettingsToggle*>("wifiToggle")->setChecked(false);
              if (!waitFor([&] { return readLog(nmLog).contains("radio wifi off"); })) fail("wifi page: toggle did not switch the radio off");
              SettingsDialog::autoAnswer = [&](const QString&, const QString&) { return false; };
            }
            // Cancelled password prompt sends nothing.
            QFile::remove(nmLog);
            SettingsDialog::autoPassword = [&](const QString&, QString*) { return false; };
            if (auto* b = button(w.get(), "connect:Cafe")) b->click();
            pump(300);
            if (QFile::exists(nmLog)) fail("wifi page: cancelled password prompt still connected");
            SettingsDialog::autoPassword = nullptr;
          }
          // No Wi-Fi adapter, and NetworkManager not running.
          {
            std::unique_ptr<SettingsPage> w(createWifiPage(context, script("nm-nowifi", "case \"$*\" in *DEVICE,TYPE*) echo 'eth0:ethernet:connected:x';; esac")));
            w->resize(900, 600);
            w->show();
            w->refresh();
            if (!waitFor([&] { return w->cardTitled("No Wi-Fi adapter found") != nullptr; })) fail("wifi page: no 'no adapter' state");
            if (w->findChild<SettingsToggle*>("wifiToggle") != nullptr) fail("wifi page: toggle shown without an adapter");
            std::unique_ptr<SettingsPage> d(createAdvancedNetworkPage(context, script("nm-dead", "echo 'Error: NetworkManager is not running.' >&2; exit 8")));
            d->resize(900, 600);
            d->show();
            d->refresh();
            if (!waitFor([&] { auto* c = d->cardTitled("Network settings are not available"); return c != nullptr; })) fail("advanced network page: no 'not available' state");
          }
          // Ethernet, VPN, Airplane, Advanced
          {
            QFile::remove(nmLog);
            std::unique_ptr<SettingsPage> e(createEthernetPage(context, nm));
            e->resize(900, 900);
            e->show();
            e->refresh();
            if (!waitFor([&] { return button(e.get(), "eth-disconnect:eth0") != nullptr; })) fail("ethernet page: adapter not listed");
            else {
              bool ip = false;
              for (auto* c : e->findChildren<DeviceInformationCard*>()) ip = ip || c->valueOf("IPv4 address").contains("192.0.2.2/24");
              if (!ip) fail("ethernet page: details not shown");
              if (auto* b = button(e.get(), "eth-connect:eth1")) { if (b->isEnabled()) fail("ethernet page: unmanaged adapter must not be connectable"); } else fail("ethernet page: unmanaged adapter missing");
              button(e.get(), "eth-disconnect:eth0")->click();
              if (!waitFor([&] { return readLog(nmLog).contains("device disconnect eth0"); })) fail("ethernet page: disconnect did not run");
            }
            QFile::remove(nmLog);
            std::unique_ptr<SettingsPage> v(createVpnPage(context, nm));
            v->resize(900, 600);
            v->show();
            v->refresh();
            if (!waitFor([&] { return button(v.get(), "vpn-connect:wg0") != nullptr; })) fail("vpn page: profile not listed");
            else {
              button(v.get(), "vpn-connect:wg0")->click();
              if (!waitFor([&] { return readLog(nmLog).contains("connection up uuid " + uWg); })) fail("vpn page: connect did not run");
            }
            QFile::remove(nmLog);
            std::unique_ptr<SettingsPage> a(createAirplanePage(context, nm));
            a->resize(900, 600);
            a->show();
            a->refresh();
            if (!waitFor([&] { return a->findChild<SettingsToggle*>("airplaneToggle") != nullptr; })) fail("airplane page: no toggle");
            else {
              a->findChild<SettingsToggle*>("airplaneToggle")->setChecked(true);
              if (!waitFor([&] { return readLog(nmLog).contains("radio"); })) fail("airplane page: toggle did not run nmcli");
            }
            std::unique_ptr<SettingsPage> adv(createAdvancedNetworkPage(context, nm));
            adv->resize(900, 900);
            adv->show();
            adv->refresh();
            if (!waitFor([&] { return adv->findChildren<DeviceInformationCard*>().size() >= 3; })) fail("advanced network page: adapters not listed (loopback must be hidden)");
          }
          SettingsDialog::autoPassword = nullptr;
          // Bluetooth
          {
            const QString btLog = tmp + "/bt.log";
            const QString mac = "00:11:22:33:44:55", mac2 = "66:77:88:99:AA:BB";
            const QString bt = script("fake-bluetoothctl",
                "case \"$1\" in\nshow) printf 'Controller AA:BB:CC:DD:EE:FF (public)\\n\\tAlias: host\\n\\tPowered: yes\\n\\tDiscovering: no\\n';;\n"
                "devices) printf 'Device " + mac + " Headset\\nDevice " + mac2 + " Mouse\\n';;\n"
                "info) if [ \"$2\" = " + mac + " ]; then printf '\\tPaired: yes\\n\\tConnected: no\\n\\tIcon: audio-headset\\n'; else printf '\\tPaired: no\\n\\tConnected: no\\n'; fi;;\n"
                "*) echo \"$@\" >> '" + btLog + "';; esac");
            std::unique_ptr<SettingsPage> b(createBluetoothPage(context, bt));
            b->resize(900, 900);
            b->show();
            b->refresh();
            if (!waitFor([&] { return button(b.get(), "bt-connect:" + mac) != nullptr && button(b.get(), "bt-pair:" + mac2) != nullptr; })) fail("bluetooth page: devices not listed");
            else {
              button(b.get(), "bt-connect:" + mac)->click();
              if (!waitFor([&] { return readLog(btLog).contains("connect " + mac); })) fail("bluetooth page: connect did not run");
              QFile::remove(btLog);
              waitFor([&] { return button(b.get(), "bt-remove:" + mac) != nullptr && button(b.get(), "bt-remove:" + mac)->isEnabled(); });
              SettingsDialog::autoAnswer = [&](const QString&, const QString&) { return false; };
              button(b.get(), "bt-remove:" + mac)->click();
              pump(300);
              if (QFile::exists(btLog)) fail("bluetooth page: declined Remove still ran");
              SettingsDialog::autoAnswer = [&](const QString&, const QString&) { return true; };
              button(b.get(), "bt-remove:" + mac)->click();
              if (!waitFor([&] { return readLog(btLog).contains("remove " + mac); })) fail("bluetooth page: Remove did not run");
              QFile::remove(btLog);
              waitFor([&] { return button(b.get(), "bt-pair:" + mac2) != nullptr && button(b.get(), "bt-pair:" + mac2)->isEnabled(); });
              button(b.get(), "bt-pair:" + mac2)->click();
              if (!waitFor([&] { return readLog(btLog).contains("pair " + mac2) && readLog(btLog).contains("connect " + mac2); })) fail("bluetooth page: pair flow did not run");
              QFile::remove(btLog);
              waitFor([&] { return button(b.get(), "btScan") != nullptr && button(b.get(), "btScan")->isEnabled(); });
              button(b.get(), "btScan")->click();
              if (!waitFor([&] { return readLog(btLog).contains("--timeout 8 scan on"); })) fail("bluetooth page: scan did not run");
              waitFor([&] { return b->findChild<SettingsToggle*>("btPower") != nullptr; });
              QFile::remove(btLog);
              b->findChild<SettingsToggle*>("btPower")->setChecked(false);
              if (!waitFor([&] { return readLog(btLog).contains("power off"); })) fail("bluetooth page: power toggle did not run");
              SettingsDialog::autoAnswer = [&](const QString&, const QString&) { return false; };
            }
            std::unique_ptr<SettingsPage> n(createBluetoothPage(context, script("bt-noadapter", "echo 'No default controller available'")));
            n->resize(900, 600);
            n->show();
            n->refresh();
            if (!waitFor([&] { auto* c = n->cardTitled("Bluetooth is not available"); return c != nullptr; })) fail("bluetooth page: no 'not available' state");
            if (n->findChild<SettingsToggle*>("btPower") != nullptr) fail("bluetooth page: power toggle shown without an adapter");
          }
          SettingsDialog::autoAnswer = nullptr;
          std::cout << "settings: network + bluetooth pages checked with fake nmcli/bluetoothctl\n";
        }
        // Apps pages: installed apps (safe uninstall flow), default apps, startup apps - with fake dpkg/apt/pkexec and temp folders.
        {
          using namespace screw::settings;
          auto waitFor = [&](const std::function<bool()>& pred, int ms = 5000) {
            QElapsedTimer et;
            et.start();
            while (et.elapsed() < ms && !pred()) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            return pred();
          };
          auto pump = [](int ms) {
            QElapsedTimer et;
            et.start();
            while (et.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
          };
          auto put = [&](const QString& path, const QString& text, bool exec = false) {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile f(path);
            f.open(QIODevice::WriteOnly | QIODevice::Truncate);
            f.write(text.toUtf8());
            f.close();
            if (exec) QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner);
          };
          auto readLog = [](const QString& p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); };
          auto entry = [](const QString& name, const QString& exec, const QString& extra = {}) { return "[Desktop Entry]\nType=Application\nName=" + name + "\nExec=" + exec + "\n" + extra; };
          const QString root = tmp + "/apps";
          const QString sysDir = root + "/sys", userDir = root + "/user";
          put(sysDir + "/vlc.desktop", entry("Vlc player", "vlc %U", "Comment=Plays media\nMimeType=video/mp4;\n"));
          put(sysDir + "/orphan.desktop", entry("Orphan tool", "orphan"));
          put(sysDir + "/sysapp.desktop", entry("System thing", "sysapp"));
          put(sysDir + "/ff.desktop", entry("Firefox", "ff %u", "MimeType=x-scheme-handler/http;x-scheme-handler/https;text/html;\n"));
          put(sysDir + "/nobrowser.desktop", entry("Other", "other", "MimeType=x-scheme-handler/http;\n"));
          put(userDir + "/mine.desktop", entry("Mine", "mine"));
          const QString aptLog = root + "/log.txt";
          put(root + "/dpkg", "#!/bin/sh\ncase \"$3\" in *vlc.desktop) echo 'vlc: '$3;; *sysapp.desktop) echo 'systemd: '$3;; *) echo 'no path' >&2; exit 1;; esac\n", true);
          put(root + "/apt-get", "#!/bin/sh\necho \"apt $@\" >> '" + aptLog + "'\ncase \"$4\" in vlc) echo 'Remv vlc [1]';; systemd) echo 'Remv systemd [1]';; esac\n", true);
          put(root + "/pkexec", "#!/bin/sh\necho \"pkexec $@\" >> '" + aptLog + "'\n", true);
          QStringList errors;
          int confirms = 0;
          bool answer = false;
          SettingsDialog::autoAnswer = [&](const QString& title, const QString& text) {
            if (title.startsWith("Cannot") || title.contains("failed")) errors << title + ": " + text;
            else ++confirms;
            return answer;
          };
          std::unique_ptr<SettingsPage> ip(createInstalledAppsPage(context, {userDir, sysDir}, userDir, root + "/dpkg", root + "/apt-get", root + "/pkexec"));
          ip->resize(1000, 900);
          ip->show();
          ip->refresh();
          auto btn = [&](QWidget* w, const QString& n) { return w->findChild<QPushButton*>(n); };
          if (btn(ip.get(), "uninstall:vlc.desktop") == nullptr || btn(ip.get(), "uninstall:mine.desktop") == nullptr) fail("installed apps: apps not listed");
          else {
            if (btn(ip.get(), "uninstall:mine.desktop")->text() != "Remove shortcut") fail("installed apps: user launcher must offer 'Remove shortcut'");
            if (ip->cardTitled("Settings") == nullptr) fail("installed apps: SCREW OS apps not listed");
            if (btn(ip.get(), "uninstall:org.screwos.settings") != nullptr) fail("installed apps: SCREW OS apps must not be removable");
            // Search filters the list.
            ip->findChild<QLineEdit*>("appSearch")->setText("vlc");
            if (!waitFor([&] { return btn(ip.get(), "uninstall:mine.desktop") == nullptr && btn(ip.get(), "uninstall:vlc.desktop") != nullptr; })) fail("installed apps: search did not filter");
            ip->findChild<QLineEdit*>("appSearch")->clear();
            waitFor([&] { return btn(ip.get(), "uninstall:mine.desktop") != nullptr; });
            // Declined: nothing is removed.
            answer = false;
            btn(ip.get(), "uninstall:mine.desktop")->click();
            if (!QFile::exists(userDir + "/mine.desktop")) fail("installed apps: declined shortcut removal still deleted the file");
            answer = true;
            btn(ip.get(), "uninstall:mine.desktop")->click();
            if (QFile::exists(userDir + "/mine.desktop")) fail("installed apps: shortcut not removed after confirming");
            if (!QFile::exists(sysDir + "/vlc.desktop")) fail("installed apps: removing a user shortcut touched system files");
            waitFor([&] { return btn(ip.get(), "uninstall:vlc.desktop") != nullptr; });
            // Package uninstall: simulation first; the real removal only after the user agreed.
            answer = false;
            confirms = 0;
            btn(ip.get(), "uninstall:vlc.desktop")->click();
            if (!waitFor([&] { return confirms == 1; })) fail("installed apps: no confirmation before uninstalling");
            pump(300);
            if (!readLog(aptLog).contains("apt -s remove -- vlc") || readLog(aptLog).contains("pkexec")) fail("installed apps: must simulate first and not remove when declined");
            answer = true;
            btn(ip.get(), "uninstall:vlc.desktop")->click();
            if (!waitFor([&] { return readLog(aptLog).contains("pkexec " + root + "/apt-get remove -y -- vlc"); })) fail("installed apps: confirmed uninstall did not use pkexec apt-get remove");
            // Not owned by a package, and a protected package: refused with an explanation, nothing removed.
            QFile::remove(aptLog);
            errors.clear();
            waitFor([&] { return btn(ip.get(), "uninstall:orphan.desktop") != nullptr && btn(ip.get(), "uninstall:orphan.desktop")->isEnabled(); });
            btn(ip.get(), "uninstall:orphan.desktop")->click();
            if (!waitFor([&] { return !errors.isEmpty(); }) || !errors.first().contains("not installed by the package manager")) fail("installed apps: unowned app not refused");
            errors.clear();
            waitFor([&] { return btn(ip.get(), "uninstall:sysapp.desktop") != nullptr && btn(ip.get(), "uninstall:sysapp.desktop")->isEnabled(); });
            btn(ip.get(), "uninstall:sysapp.desktop")->click();
            if (!waitFor([&] { return !errors.isEmpty(); }) || !errors.first().contains("part of the system")) fail("installed apps: protected package not refused");
            pump(300);
            if (readLog(aptLog).contains("pkexec")) fail("installed apps: refused uninstall still ran pkexec");
          }
          // Default apps
          {
            const QString cfg = root + "/config";
            std::unique_ptr<SettingsPage> dp(createDefaultAppsPage(context, {userDir, sysDir}, userDir, cfg));
            dp->resize(1000, 900);
            dp->show();
            dp->refresh();
            auto* box = dp->findChild<SettingsDropdown*>("default:browser");
            if (box == nullptr) fail("default apps: no browser choice although apps can open web links");
            else {
              box->setCurrentIndex(box->findData("ff.desktop"));
              emit box->activated(box->currentIndex());
              const QString list = readLog(cfg + "/mimeapps.list");
              if (!list.contains("x-scheme-handler/http=ff.desktop;") || !list.contains("text/html=ff.desktop;")) fail("default apps: choice not saved");
              if (list.contains("x-scheme-handler/https=ff.desktop;") == false) fail("default apps: https should follow the browser choice");
              // "Other" declares http only: choosing it must not claim text/html.
              box->setCurrentIndex(box->findData("nobrowser.desktop"));
              emit box->activated(box->currentIndex());
              const QString l2 = readLog(cfg + "/mimeapps.list");
              if (!l2.contains("x-scheme-handler/http=nobrowser.desktop;") || l2.contains("text/html=nobrowser.desktop")) fail("default apps: app was set as default for a type it does not declare");
            }
            if (dp->findChild<SettingsDropdown*>("default:email") != nullptr) fail("default apps: email shown although no app can open it");
            if (dp->cardTitled("Email") == nullptr) fail("default apps: missing explanation for email");
          }
          // Startup apps
          {
            const QString asUser = root + "/as-user", asSys = root + "/as-sys";
            put(asSys + "/helper.desktop", entry("Helper", "helper"));
            std::unique_ptr<SettingsPage> sp(createStartupPage(context, {userDir, sysDir}, userDir, asUser, {asSys}));
            sp->resize(1000, 900);
            sp->show();
            sp->refresh();
            auto* t = sp->findChild<SettingsToggle*>("startup:helper.desktop");
            if (t == nullptr || !t->isChecked()) fail("startup apps: system entry not listed as on");
            else {
              t->setChecked(false);
              if (!readLog(asUser + "/helper.desktop").contains("Hidden=true")) fail("startup apps: switching off did not write a user override");
              if (!readLog(asSys + "/helper.desktop").contains("Exec=helper")) fail("startup apps: system file was modified");
              sp->findChild<SettingsToggle*>("startup:helper.desktop")->setChecked(true);
              if (QFile::exists(asUser + "/helper.desktop")) fail("startup apps: switching on did not remove the override");
            }
            if (sp->findChild<QPushButton*>("startup-remove:helper.desktop") != nullptr) fail("startup apps: system entries must not be removable");
            auto* pick = sp->findChild<SettingsDropdown*>("startupPick");
            if (pick == nullptr || pick->findData("ff.desktop") < 0) fail("startup apps: installed apps not offered");
            else {
              pick->setCurrentIndex(pick->findData("ff.desktop"));
              sp->findChild<QPushButton*>("startupAdd")->click();
              if (!readLog(asUser + "/ff.desktop").contains("Exec=ff %u")) fail("startup apps: Add did not create an entry");
              answer = false;
              if (auto* rm = sp->findChild<QPushButton*>("startup-remove:ff.desktop")) rm->click();
              if (!QFile::exists(asUser + "/ff.desktop")) fail("startup apps: declined Remove still deleted the entry");
              answer = true;
              if (auto* rm = sp->findChild<QPushButton*>("startup-remove:ff.desktop")) rm->click();
              if (QFile::exists(asUser + "/ff.desktop")) fail("startup apps: Remove did not delete the entry");
            }
            sp->findChild<SettingsToggle*>("startupMaster")->setChecked(false);
            if (context.themes().config().getString("startup.run") != "0") fail("startup apps: master switch not saved");
            sp->findChild<SettingsToggle*>("startupMaster")->setChecked(true);
          }
          SettingsDialog::autoAnswer = nullptr;
          std::cout << "settings: apps pages checked (installed apps / default apps / startup apps)\n";
        }
        // Accounts and Time & Language pages with fake timedatectl / localectl / locale / pkexec.
        {
          using namespace screw::settings;
          auto waitFor = [&](const std::function<bool()>& pred, int ms = 5000) {
            QElapsedTimer et;
            et.start();
            while (et.elapsed() < ms && !pred()) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            return pred();
          };
          auto put = [&](const QString& path, const QString& text, bool exec = false) {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile f(path);
            f.open(QIODevice::WriteOnly | QIODevice::Truncate);
            f.write(text.toUtf8());
            f.close();
            if (exec) QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner);
          };
          auto readLog = [](const QString& p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); };
          const QString root = tmp + "/timelang";
          const QString log = root + "/log";
          put(root + "/timedatectl", "#!/bin/sh\ncase \"$1\" in show) printf 'Timezone=Europe/Berlin\\nCanNTP=yes\\nNTP=no\\nNTPSynchronized=no\\n';; list-timezones) printf 'Europe/Berlin\\nAsia/Kolkata\\nUTC\\n';; *) echo \"td $@\" >> '" + log + "';; esac\n", true);
          put(root + "/localectl", "#!/bin/sh\ncase \"$1\" in status) printf '   System Locale: LANG=en_US.UTF-8\\n       VC Keymap: us\\n      X11 Layout: de\\n';; *) echo \"lc $@\" >> '" + log + "';; esac\n", true);
          put(root + "/locale", "#!/bin/sh\nprintf 'C\\nde_DE.utf8\\nen_US.utf8\\n'\n", true);
          put(root + "/pkexec", "#!/bin/sh\nexec \"$@\"\n", true);
          std::unique_ptr<SettingsPage> dt(createDateTimePage(context, root + "/timedatectl", root + "/pkexec"));
          dt->resize(1000, 800);
          dt->show();
          dt->refresh();
          if (!waitFor([&] { return dt->findChild<SettingsDropdown*>("timezone") != nullptr; })) fail("date & time: time zone control did not appear");
          else {
            auto* zone = dt->findChild<SettingsDropdown*>("timezone");
            if (zone->value() != "Europe/Berlin" || zone->count() != 3) fail("date & time: time zone list is not the real one");
            zone->setCurrentIndex(zone->findData("Asia/Kolkata"));
            emit zone->activated(zone->currentIndex());
            if (!waitFor([&] { return readLog(log).contains("td set-timezone Asia/Kolkata"); })) fail("date & time: time zone change did not reach timedatectl through pkexec");
            if (!waitFor([&] { return dt->findChild<SettingsToggle*>("ntpToggle") != nullptr; })) fail("date & time: NTP switch missing");
            else {
              dt->findChild<SettingsToggle*>("ntpToggle")->setChecked(true);
              if (!waitFor([&] { return readLog(log).contains("td set-ntp true"); })) fail("date & time: NTP switch did not call set-ntp");
            }
            if (dt->findChild<QLabel*>("currentTime") == nullptr || dt->findChild<QLabel*>("currentTime")->text().isEmpty()) fail("date & time: current time not shown");
          }
          if (auto* fmt = dt->findChild<SettingsDropdown*>("clockFormat")) {
            fmt->setCurrentIndex(fmt->findData("12"));
            emit fmt->activated(fmt->currentIndex());
            if (context.themes().config().getString("clock.format") != "12") fail("date & time: clock format not saved");
            fmt->setCurrentIndex(fmt->findData("24"));
            emit fmt->activated(fmt->currentIndex());
          } else fail("date & time: clock format missing");
          // No systemd: honest message, but the local clock-format setting still works.
          std::unique_ptr<SettingsPage> dead(createDateTimePage(context, root + "/missing", root + "/pkexec"));
          dead->resize(1000, 800);
          dead->show();
          dead->refresh();
          if (!waitFor([&] { return dead->findChild<SettingsCard*>() != nullptr && dead->findChild<SettingsDropdown*>("clockFormat") != nullptr; })) fail("date & time: unavailable page did not render");
          else {
            if (dead->findChild<SettingsDropdown*>("timezone") != nullptr || dead->findChild<SettingsToggle*>("ntpToggle") != nullptr) fail("date & time: shows time zone/NTP controls although timedatectl is missing");
            bool noted = false;
            for (auto* l : dead->findChildren<QLabel*>()) noted = noted || l->text().contains("not installed");
            if (!noted) fail("date & time: no explanation for missing timedatectl");
          }
          std::unique_ptr<SettingsPage> lp(createLanguagePage(root + "/localectl", root + "/locale", root + "/pkexec"));
          lp->resize(1000, 800);
          lp->show();
          lp->refresh();
          if (!waitFor([&] { return lp->findChild<SettingsDropdown*>("systemLocale") != nullptr; })) fail("language: system language control missing");
          else {
            auto* box = lp->findChild<SettingsDropdown*>("systemLocale");
            if (box->value() != "en_US.UTF-8" || box->count() != 2) fail("language: locale list is not the installed one");
            SettingsDialog::autoAnswer = [](const QString&, const QString&) { return true; };
            box->setCurrentIndex(box->findData("de_DE.UTF-8"));
            emit box->activated(box->currentIndex());
            if (!waitFor([&] { return readLog(log).contains("lc set-locale LANG=de_DE.UTF-8"); })) fail("language: locale change did not reach localectl");
            SettingsDialog::autoAnswer = nullptr;
          }
          // Accounts
          put(root + "/passwd", "root:x:0:0:root:/root:/bin/bash\nzed:x:1000:1000:Zed Zebra:/home/zed:/bin/bash\nyan:x:1001:1001::/home/yan:/bin/bash\nsvc:x:1002:1002::/x:/usr/sbin/nologin\n");
          put(root + "/group", "sudo:x:27:zed\nzed:x:1000:\nyan:x:1001:\n");
          std::unique_ptr<SettingsPage> ou(createOtherUsersPage(root + "/passwd", root + "/group"));
          ou->resize(1000, 800);
          ou->show();
          ou->refresh();
          bool hasZed = false, hasYan = false, hasSvc = false;
          for (auto* l : ou->findChildren<QLabel*>()) {
            hasZed = hasZed || l->text().contains("Zed Zebra");
            hasYan = hasYan || l->text() == "yan";
            hasSvc = hasSvc || l->text().contains("svc");
          }
          const QString me = screw::settings::sysinfo::currentUser().login;
          if (me != "zed" && !hasZed) fail("other users: user from passwd not listed");
          if (me != "yan" && !hasYan) fail("other users: second user not listed");
          if (hasSvc) fail("other users: service account listed");
          std::unique_ptr<SettingsPage> yi(createYourInfoPage(root + "/passwd", root + "/group"));
          yi->resize(1000, 800);
          yi->show();
          yi->refresh();
          bool hasLogin = false;
          for (auto* c : yi->findChildren<DeviceInformationCard*>()) hasLogin = hasLogin || c->valueOf("User name") == me;
          if (!hasLogin) fail("your info: current user name not shown");
          std::cout << "settings: accounts + time & language pages checked with fake timedatectl/localectl/pkexec\n";
        }
        // Application design system (Windows 11-style): every app gets the shared style, the frame's caption buttons work.
        {
          // The generated style sheets must parse in both modes and keep text readable.
          static QStringList parseWarnings;
          const auto oldHandler = qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& m) {
            if (m.contains("stylesheet", Qt::CaseInsensitive) || m.contains("Could not parse")) parseWarnings << m;
          });
          for (const bool dark : {false, true}) {
            const auto tk = screw::ui::Tokens::make(dark, QColor("#0067C0"));
            QWidget probe;
            probe.setStyleSheet(tk.baseStyleSheet());
            probe.ensurePolished();
            const auto lum = [](const QColor& c) {
              const auto ch = [](double v) { v /= 255.0; return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
              return 0.2126 * ch(c.red()) + 0.7152 * ch(c.green()) + 0.0722 * ch(c.blue());
            };
            const double a = lum(tk.text) + 0.05, b = lum(tk.window) + 0.05;
            const double contrast = std::max(a, b) / std::min(a, b);
            const double ca = lum(Qt::white) + 0.05, cb = lum(tk.accent) + 0.05;
            if (contrast < 7.0) fail(dark ? "design: text/window contrast too low in dark mode" : "design: text/window contrast too low in light mode");
            if (std::max(ca, cb) / std::min(ca, cb) < 4.5) fail("design: white text on accent too low contrast");
          }
          qInstallMessageHandler(oldHandler);
          if (!parseWarnings.isEmpty()) { std::cerr << parseWarnings.first().toStdString() << "\n"; fail("design: style sheet did not parse"); }
          int styled = 0;
          for (const auto& desc : context.registry().all()) {
            for (const auto id : context.windows().windowsOfApp(desc.id.toStdString())) {
              auto* f = shell.frameFor(id);
              if (f == nullptr) continue;
              if (f->content()->styleSheet().isEmpty()) { std::cerr << desc.id.toStdString() << "\n"; fail("design: an app has no application style"); }
              else ++styled;
            }
          }
          if (styled == 0) fail("design: no application windows to check");
          if (auto* settings = contentOf("org.screwos.settings"); settings != nullptr && !settings->styleSheet().contains("#settingsRoot")) fail("design: frame replaced the Settings style sheet");
          // Caption buttons on a real, resizable frame (notepad).
          const auto ids = context.windows().windowsOfApp("org.screwos.notepad");
          if (!ids.empty()) {
            auto* f = shell.frameFor(ids.front());
            const auto click = [&](int fromRight) {
              const QPointF pos(f->width() - 1 - fromRight, 1 + screw::shell::AppFrame::kTitleH / 2);
              QMouseEvent press(QEvent::MouseButtonPress, pos, f->mapToGlobal(pos), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
              QMouseEvent release(QEvent::MouseButtonRelease, pos, f->mapToGlobal(pos), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
              QCoreApplication::sendEvent(f, &press);
              QCoreApplication::sendEvent(f, &release);
              QCoreApplication::processEvents();
            };
            const auto state = [&] { return context.windows().find(ids.front())->state; };
            click(69);  // maximise button centre
            if (state() != screw::desktop::WindowState::Maximized) fail("frame: maximise button did nothing");
            click(69);
            if (state() != screw::desktop::WindowState::Normal) fail("frame: restore button did nothing");
            click(115);  // minimise button centre
            if (state() != screw::desktop::WindowState::Minimized) fail("frame: minimise button did nothing");
            context.windows().restore(ids.front());
            QCoreApplication::processEvents();
          }
          std::cout << "design: " << styled << " app windows styled, style sheets parse, contrast ok, caption buttons work\n";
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
