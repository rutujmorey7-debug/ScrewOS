// SCREW desktop shell.
//
//   screw-shell [--config FILE] [--windowed WxH] [--open APP_ID]... [--smoke] [--screenshot FILE.png] [--version]
//
// Full screen by default. --smoke opens the given apps (default: Finder, Appearance, Task Manager),
// lets the animations finish, checks that the windows are really on screen and exits (0 = ok).

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QPixmap>
#include <QScreen>
#include <QStyleFactory>
#include <QTimer>

#include <iostream>

#include "builtin_apps.h"
#include "shell_context.h"
#include "dock.h"
#include "top_bar.h"
#include "ai_panel.h"
#include "ai_service.h"
#include "shell_window.h"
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
  QStringList open;
  QString aiSmokeModel;
  bool openAi = false;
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
    } else if (a == "--ai") {
      openAi = true;
    } else if (a == "--smoke-ai") {
      aiSmokeModel = next();
      openAi = true;
    } else if (a == "--smoke") {
      smoke = true;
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

  if (openAi) shell.setAiOpen(true);
  int aiExit = -1;
  if (!aiSmokeModel.isEmpty()) {
    // Real end-to-end check of the AI panel: load a model, send a message, wait for the streamed reply.
    auto* svc = shell.aiService();
    auto* panel = shell.aiPanel();
    svc->setMaxTokens(40);
    svc->setTemperature(0.0);
    svc->setSystemPrompt("Be brief.");  // the tiny test model only has a 256-token context
    QObject::connect(svc, &screw::shell::AiService::failed, &app, [&](const QString& m) {
      std::cerr << "AI SMOKE FAILED: " << m.toStdString() << "\n";
      aiExit = 1;
      app.exit(1);
    });
    QObject::connect(svc, &screw::shell::AiService::modelLoaded, &app, [&] { panel->submit("hello from the smoke test"); });
    int stage = 0;
    auto fail = [&](const char* why) {
      std::cout << "AI SMOKE FAILED: " << why << "\n";
      app.exit(1);
    };
    QObject::connect(svc, &screw::shell::AiService::turnFinished, &app, [&](const screw::ai::Conversation& c, bool ok, const QString& summary) {
      std::cout << "ai turn " << stage << ": ok=" << ok << " messages=" << c.messages.size() << " (" << summary.toStdString() << ")\n";
      if (stage == 0) {
        const bool saved = !svc->conversations().list().empty();
        const bool shown = panel->transcriptText().contains("hello from the smoke test");
        if (!(ok && c.messages.size() == 2 && saved && shown)) return fail("first turn");
        // Resize: the panel's strip must leave the work area.
        const int before = context.windows().workArea().w;
        panel->setPanelWidth(500);
        QMetaObject::invokeMethod(panel, "layoutPreferenceChanged");  // what dragging the grip emits
        const int after = context.windows().workArea().w;
        std::cout << "work area width " << before << " -> " << after << "\n";
        if (panel->panelWidth() != 500 || after != shell.width() - 500) return fail("resize / work area");
        // Dock to the other side.
        panel->setSide(screw::shell::AiPanel::Side::Left);
        QMetaObject::invokeMethod(panel, "layoutPreferenceChanged");
        std::cout << "after dock left: work.x=" << context.windows().workArea().x << " panel.x=" << panel->x() << " w=" << panel->width() << "\n";
        if (context.windows().workArea().x != 500 || panel->x() != 0) return fail("dock left");
        // Attachments: binary refused, text accepted.
        if (panel->attachFile("/bin/sh").isEmpty()) return fail("binary attachment accepted");
        if (!panel->attachFile("/nonexistent/file").size()) return fail("missing attachment accepted");
        const QString txt = QDir::tempPath() + "/screw-smoke-attach.txt";
        QFile f(txt);
        if (!f.open(QIODevice::WriteOnly) || f.write("line one\nline two\n") < 0) return fail("temp file");
        f.close();
        if (!panel->attachFile(txt).isEmpty()) return fail("text attachment refused");
        stage = 1;
        panel->submit("what is in the file?");
        // Stop immediately: the turn must end cleanly as a cancelled reply.
        panel->submit("");
        return;
      }
      if (stage == 1) {
        const bool attached = panel->conversation().messages.size() >= 2 && panel->conversation().messages[panel->conversation().messages.size() - 2].content.find("line two") != std::string::npos;
        const bool cancelled = summary.contains("cancelled", Qt::CaseInsensitive);
        std::cout << "attachment in prompt=" << attached << " cancelled=" << cancelled << "\n";
        if (!ok || !attached || !cancelled) return fail("attachment / cancel turn");
        std::cout << "AI SMOKE OK\n";
        QTimer::singleShot(300, [&] {
          if (!shot.isEmpty() && !shell.grab().save(shot)) std::cout << "cannot save screenshot\n";
          app.exit(0);
        });
      }
    });
    QTimer::singleShot(100, [svc, aiSmokeModel] { svc->loadModel(aiSmokeModel); });
    QTimer::singleShot(30000, &app, [&] {
      std::cerr << "AI SMOKE FAILED: timed out\n";
      app.exit(1);
    });
    return app.exec();
  }
  if (smoke && open.isEmpty()) open << "org.screwos.finder" << "org.screwos.appearance" << "org.screwos.taskmanager";
  QTimer::singleShot(0, [&] {
    for (const QString& id : open) shell.openApp(id);
  });
  if (smoke || !shot.isEmpty()) {
    QTimer::singleShot(1200, [&] {
      int code = 0;
      if (!shot.isEmpty()) {
        if (!shell.grab().save(shot)) {
          std::cerr << "cannot write " << shot.toStdString() << "\n";
          code = 1;
        }
      }
      if (smoke) {
        const int visible = shell.visibleFrameCount();
        std::cout << "windows: " << context.windows().all().size() << " visible: " << visible << " dock entries: " << shell.dock()->entries().size()
                  << " clock: " << shell.topBar()->clockText().toStdString() << "\n";
        if (static_cast<qsizetype>(visible) != open.size() || shell.topBar()->clockText().isEmpty()) {
          std::cerr << "SMOKE FAILED\n";
          code = 1;
        } else {
          std::cout << "SMOKE OK\n";
        }
      }
      app.exit(code);
    });
  }
  return app.exec();
}
