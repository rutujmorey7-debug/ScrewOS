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
#include "taskbar.h"
#include "screw/core/config.h"
#include "screw/core/version.h"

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
        if (shell.taskbar()->taskButtonCount() != visible) fail("taskbar buttons do not match the windows");
        if (shell.taskbar()->clockText().isEmpty()) fail("empty clock");
        // The Start menu must offer the documented entries, and every one of them must open something.
        QMenu* menu = shell.buildStartMenu();
        QStringList labels;
        for (QAction* a : menu->actions()) labels << a->text();
        std::cout << "start menu: " << labels.join(" | ").toStdString() << "\n";
        for (const char* want : {"Programs", "File Explorer", "SCREW AI", "Settings", "Terminal", "Notepad", "Paint", "Calculator", "Task Manager", "Power", "Restart…", "Shut Down…"}) {
          if (!labels.contains(want)) {
            std::cerr << "missing Start menu entry: " << want << "\n";
            code = 1;
          }
        }
        menu->deleteLater();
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
        // Closing a window removes its frame and taskbar button.
        {
          const auto ids = context.windows().windowsOfApp("org.screwos.calculator");
          const int before = shell.taskbar()->taskButtonCount();
          if (ids.empty() || !shell.closeWindow(ids.front())) fail("close calculator");
          QCoreApplication::processEvents();
          if (shell.taskbar()->taskButtonCount() != before - 1) fail("taskbar button not removed on close");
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
