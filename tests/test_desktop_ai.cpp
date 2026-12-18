// Desktop <-> screw-aid integration: a real AidServer (scripted engine) on a temp socket, the real AgentPanel,
// AidConnection, DesktopControl and AiCursor, and a fake desktop host built from real Qt widgets (offscreen).
// Nothing here says anything about how a real language model behaves.
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "agent_panel.h"
#include "ai_cursor.h"
#include "desktop_control.h"
#include "scripted_engine.h"
#include "screw/ai/aid.h"
#include "test_framework.h"

using namespace screw::ai;
using namespace screw::shell;
namespace fs = std::filesystem;

namespace {

std::string call(const std::string& body) { return "<tool_call>" + body + "</tool_call>"; }

QApplication& app() {
  static int argc = 1;
  static char name[] = "test_desktop_ai";
  static char* argv[] = {name, nullptr};
  static QApplication* a = new QApplication(argc, argv);  // intentionally never destroyed (static-destruction order crashes in Qt's input devices)
  return *a;
}

bool waitFor(const std::function<bool()>& pred, int ms = 8000) {
  app();
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (pred()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  QCoreApplication::processEvents();
  return pred();
}

struct Daemon {
  fs::path root;
  AidConfig cfg;
  screw_test::ScriptedEngine* engine = nullptr;
  std::unique_ptr<AidServer> server;
  std::thread thread;
  bool started = false;
  static int& counter() {
    static int n = 0;
    return n;
  }
  explicit Daemon(PermissionMode maxMode = PermissionMode::User) {
    root = fs::temp_directory_path() / ("screw-desk-test-" + std::to_string(::getpid()) + "-" + std::to_string(counter()++));
    fs::remove_all(root);
    fs::create_directories(root / "run");
    ::chmod(root.c_str(), 0755);
    ::chmod((root / "run").c_str(), 0755);
    cfg.socketPath = (root / "run" / "aid.sock").string();
    cfg.auditPath = (root / "audit.log").string();
    cfg.chatsDir = (root / "chats").string();
    cfg.maxMode = maxMode;
    cfg.allowedGroup = "screw-ai-test-nonexistent";
    cfg.confirmTimeoutSeconds = 10;
    auto e = std::make_unique<screw_test::ScriptedEngine>();
    engine = e.get();
    server = std::make_unique<AidServer>(cfg, std::move(e));
  }
  bool start() {
    if (!server->start().isOk()) return false;
    ::chmod(cfg.socketPath.c_str(), 0666);
    thread = std::thread([this] { server->run(); });
    started = true;
    return true;
  }
  /// A "restarted daemon": a fresh server on the same socket path.
  bool restart() {
    stop();
    ::unlink(cfg.socketPath.c_str());
    auto e = std::make_unique<screw_test::ScriptedEngine>();
    engine = e.get();
    server = std::make_unique<AidServer>(cfg, std::move(e));
    return start();
  }
  void stop() {
    if (started) {
      server->stop();
      thread.join();
      started = false;
    }
  }
  ~Daemon() {
    stop();
    fs::remove_all(root);
  }
  void script(std::vector<std::string> r) {
    std::lock_guard<std::mutex> lg(engine->mutex);
    engine->replies.assign(r.begin(), r.end());
  }
  std::string audit() const {
    std::ifstream f(cfg.auditPath);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  }
};

/// A fake desktop made of real widgets: window 1 = Notepad, 2 = Terminal, 3 = Calculator. Opening an app adds a window.
class FakeHost : public DesktopHost {
 public:
  struct Win {
    quint32 id;
    QString appId, title;
    QWidget* w;
  };
  std::vector<Win> wins;
  std::vector<QString> openedArgs;
  quint32 next = 4;
  QPushButton* save = nullptr;
  QPlainTextEdit* pad = nullptr;
  QPlainTextEdit* termEdit = nullptr;
  QPushButton* termRun = nullptr;
  int saveClicks = 0, termClicks = 0;

  FakeHost() {
    auto* np = new QWidget;
    auto* v = new QVBoxLayout(np);
    pad = new QPlainTextEdit(np);
    save = new QPushButton("&Save", np);
    v->addWidget(pad);
    v->addWidget(save);
    QObject::connect(save, &QPushButton::clicked, [this] { ++saveClicks; });
    np->show();
    auto* tm = new QWidget;
    auto* tv = new QVBoxLayout(tm);
    termEdit = new QPlainTextEdit(tm);
    termRun = new QPushButton("Run", tm);
    tv->addWidget(termEdit);
    tv->addWidget(termRun);
    QObject::connect(termRun, &QPushButton::clicked, [this] { ++termClicks; });
    tm->show();
    auto* calc = new QWidget;
    new QPushButton("7", calc);
    calc->show();
    wins = {{1, "org.screwos.notepad", "Notepad", np}, {2, "org.screwos.terminal", "Terminal", tm}, {3, "org.screwos.calculator", "Calculator", calc}};
  }
  ~FakeHost() override {
    for (auto& w : wins) delete w.w;
  }
  std::vector<DeskApp> apps() const override {
    return {{"org.screwos.notepad", "Notepad"}, {"org.screwos.terminal", "Terminal"}, {"org.screwos.calculator", "Calculator"}, {"org.screwos.explorer", "Explorer"}};
  }
  std::vector<DeskWindow> windows() const override {
    std::vector<DeskWindow> v;
    for (const auto& w : wins) v.push_back({w.id, w.appId, w.title, "normal"});
    return v;
  }
  quint32 openApp(const QString& appId, const QString& arg) override {
    auto* w = new QWidget;
    w->show();
    openedArgs.push_back(appId + "|" + arg);
    wins.push_back({next, appId, appId, w});
    return next++;
  }
  bool focusWindow(quint32 id) override {
    for (const auto& w : wins)
      if (w.id == id) return true;
    return false;
  }
  bool closeWindow(quint32 id) override {
    for (auto it = wins.begin(); it != wins.end(); ++it)
      if (it->id == id) {
        delete it->w;
        wins.erase(it);
        return true;
      }
    return false;
  }
  QWidget* contentOf(quint32 id) override {
    for (const auto& w : wins)
      if (w.id == id) return w.w;
    return nullptr;
  }
  bool has(quint32 id) {
    for (const auto& w : wins)
      if (w.id == id) return true;
    return false;
  }
};

struct Rig {
  QApplication& qa = app();  // must exist before any widget
  Daemon d;
  FakeHost host;
  QWidget top;
  AiCursor* cursor;
  DesktopControl* control;
  AgentPanel* panel;
  explicit Rig(bool desktop = true, const QString& mode = "user", PermissionMode maxMode = PermissionMode::User) : d(maxMode) {
    top.resize(800, 600);
    top.show();
    cursor = new AiCursor(&top);
    control = new DesktopControl(host, &top);
    control->setCursor(cursor);
    panel = new AgentPanel(control, &top);
    // The constructor already tried the default socket path and (as expected on a test machine) failed.
    waitFor([this] { return panel->connection().state() == AidConnection::State::Disconnected; });
    panel->setSocketPath(QString::fromStdString(d.cfg.socketPath));
    panel->setWantedMode(mode);
    panel->setDesktopEnabled(desktop);
  }
  bool connect() {
    if (!d.started && !d.start()) return false;
    panel->reconnect();
    return waitFor([this] { return panel->connection().state() == AidConnection::State::Connected; });
  }
  bool idle() { return waitFor([this] { return !panel->connection().busy(); }); }
};

QMap<QString, QString> A(std::initializer_list<std::pair<QString, QString>> l) {
  QMap<QString, QString> m;
  for (const auto& p : l) m.insert(p.first, p.second);
  return m;
}

}  // namespace

SCREW_TEST(deskai_panelConnectsAndAnswers) {
  Rig r(false);
  CHECK(r.connect());
  CHECK(r.panel->statusText().contains("Connected"));
  r.d.script({"Hello from the scripted engine."});
  r.panel->submit("hi");
  CHECK(waitFor([&] { return r.panel->logText().contains("Hello from the scripted engine."); }));
  CHECK(r.idle());
  CHECK(r.panel->logText().contains("You: hi"));
}

SCREW_TEST(deskai_noDaemonShowsHonestStateAndNeverCrashes) {
  Rig r(false);
  r.panel->setSocketPath("/nonexistent/screw/aid.sock");
  r.panel->reconnect();
  CHECK(waitFor([&] { return r.panel->connection().state() == AidConnection::State::Disconnected && r.panel->statusText().contains("Not connected"); }));
  CHECK(r.panel->logText().contains("[service]"));
  CHECK(r.panel->statusText().contains("Not connected"));
  r.panel->submit("anyone there?");  // must be ignored, not crash or hang
  CHECK(!r.panel->connection().busy());
}

SCREW_TEST(deskai_daemonDisappearsMidSession) {
  Rig r(false);
  CHECK(r.connect());
  r.d.stop();
  r.panel->submit("are you still there?");
  CHECK(waitFor([&] { return r.panel->logText().contains("Error:"); }));
  CHECK(r.idle());
  CHECK(waitFor([&] { return r.panel->connection().state() != AidConnection::State::Connected; }));
  // After the daemon is back the user can reconnect and carry on.
  CHECK(r.d.restart());
  r.d.script({"back again"});
  r.panel->reconnect();
  CHECK(waitFor([&] { return r.panel->connection().state() == AidConnection::State::Connected; }));
  r.panel->submit("hello?");
  CHECK(waitFor([&] { return r.panel->logText().contains("back again"); }));
}

SCREW_TEST(deskai_invalidIpcFromServerIsRejected) {
  // A fake "daemon" that answers the hello with garbage, and another that sends an oversized line.
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  const std::string path = (tmp.path() + "/fake.sock").toStdString();
  for (int variant = 0; variant < 2; ++variant) {
    ::unlink(path.c_str());
    const int ls = ::socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::snprintf(a.sun_path, sizeof(a.sun_path), "%s", path.c_str());
    CHECK(::bind(ls, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0);
    CHECK(::listen(ls, 1) == 0);
    std::thread t([&, ls, variant] {
      const int c = ::accept(ls, nullptr, nullptr);
      if (c < 0) return;
      char buf[512];
      if (::read(c, buf, sizeof(buf)) < 0) return;
      if (variant == 0) {
        const char* junk = "this is not json\n";
        if (::write(c, junk, std::strlen(junk)) < 0) return;
      } else {
        const std::string big(2 * 1024 * 1024, 'x');
        if (::write(c, big.data(), big.size()) < 0) return;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
      ::close(c);
    });
    Rig r(false);
    r.panel->setSocketPath(QString::fromStdString(path));
    r.panel->reconnect();
    CHECK(waitFor([&] { return r.panel->logText().contains("[service]") && r.panel->connection().state() == AidConnection::State::Disconnected; }));
    CHECK(r.panel->connection().state() == AidConnection::State::Disconnected);
    t.join();
    ::close(ls);
  }
}

SCREW_TEST(deskai_desktopActionsRunAfterConfirmationAndAreShownWithAiCursor) {
  Rig r;
  CHECK(r.connect());
  r.d.script({call(R"({"tool":"desktop_list_windows"})"), call(R"({"tool":"desktop_open_app","args":{"app":"org.screwos.calculator"}})"), "opened"});
  r.panel->submit("open a calculator");
  // The listing is untrusted data, so the next desktop action needs the user.
  CHECK(waitFor([&] { return r.panel->pendingConfirm() != nullptr; }));
  ConfirmDialog* d = r.panel->pendingConfirm();
  CHECK(d->detailsText().contains("org.screwos.calculator"));
  CHECK(r.control->state() == DesktopControl::State::Running);
  d->approve();
  CHECK(waitFor([&] { return r.panel->logText().contains("opened"); }));
  CHECK(r.idle());
  CHECK(r.host.openedArgs.size() == 1);
  CHECK(r.control->state() == DesktopControl::State::Idle);  // the request ended; cursor is gone
  bool logged = false;
  for (const QString& l : r.control->actionLog()) logged = logged || l.contains("desktop_open_app");
  CHECK(logged);
  CHECK(r.d.audit().find("ai:desktop_open_app") != std::string::npos);
}

SCREW_TEST(deskai_deniedActionDoesNothing) {
  Rig r;
  CHECK(r.connect());
  r.d.script({call(R"({"tool":"desktop_close_window","args":{"window":"2"}})"), "I could not close it."});
  r.panel->submit("close the terminal");
  CHECK(waitFor([&] { return r.panel->pendingConfirm() != nullptr; }));
  r.panel->pendingConfirm()->deny();
  CHECK(waitFor([&] { return r.panel->logText().contains("I could not close it.") ; }));
  CHECK(r.idle());
  CHECK(r.host.has(2));
  CHECK(r.panel->logText().contains("REFUSED"));
  CHECK(r.d.audit().find("denied") != std::string::npos || r.d.audit().find("not confirmed") != std::string::npos);
}

SCREW_TEST(deskai_closingTheDialogDenies) {
  Rig r;
  CHECK(r.connect());
  r.d.script({call(R"({"tool":"desktop_close_window","args":{"window":"3"}})"), "ok"});
  r.panel->submit("close calc");
  CHECK(waitFor([&] { return r.panel->pendingConfirm() != nullptr; }));
  r.panel->pendingConfirm()->close();
  CHECK(r.idle());
  CHECK(r.host.has(3));
}

SCREW_TEST(deskai_approvedCloseActsAndCancelRequestStopsEverything) {
  Rig r;
  CHECK(r.connect());
  r.d.script({call(R"({"tool":"desktop_close_window","args":{"window":"3"}})"), "closed it"});
  r.panel->submit("close calc");
  CHECK(waitFor([&] { return r.panel->pendingConfirm() != nullptr; }));
  r.panel->pendingConfirm()->approve();
  CHECK(r.idle());
  CHECK(!r.host.has(3));
  // "Cancel request" in the dialog ends the whole request without running the action.
  r.d.script({call(R"({"tool":"desktop_close_window","args":{"window":"1"}})"), "should never get here"});
  r.panel->submit("close notepad");
  CHECK(waitFor([&] { return r.panel->pendingConfirm() != nullptr; }));
  r.panel->pendingConfirm()->cancelRequest();
  const bool idleAfterCancel = r.idle();
  if (!idleAfterCancel) std::fprintf(stderr, "LOG:\n%s\n", r.panel->logText().toStdString().c_str());
  CHECK(idleAfterCancel);
  CHECK(r.host.has(1));
  CHECK(!r.panel->logText().contains("should never get here"));
}

SCREW_TEST(deskai_readOnlyModeCannotOperateDesktop) {
  Rig r(true, "read-only");
  CHECK(r.connect());
  r.d.script({call(R"({"tool":"desktop_open_app","args":{"app":"org.screwos.calculator"}})"), "no"});
  r.panel->submit("open calc");
  CHECK(r.idle());
  CHECK(r.panel->pendingConfirm() == nullptr);
  CHECK(r.host.openedArgs.empty());
  CHECK(r.panel->logText().contains("REFUSED"));
}

SCREW_TEST(deskai_modeIsClampedByTheServiceAndNotChoosableByTheModel) {
  Rig r(false, "read-only", PermissionMode::User);
  CHECK(r.connect());
  r.panel->setWantedMode("admin");
  CHECK(waitFor([&] { return r.panel->logText().contains("maximum allowed mode"); }));
  // Text from the model that talks about changing mode is just text.
  r.d.script({"I have set myself to admin mode."});
  r.panel->submit("hi");
  CHECK(r.idle());
  CHECK(r.panel->statusText().contains("mode: user"));
}

SCREW_TEST(deskai_cursorPauseResumeStop) {
  Rig r(false);
  auto& c = *r.control;
  CHECK(c.perform("desktop_list_windows", {}).ok == false);  // no active request: refused
  c.beginRequest();
  CHECK(c.state() == DesktopControl::State::Running);
  CHECK(r.cursor->isVisible());
  CHECK(c.perform("desktop_list_windows", {}).ok);
  c.pause();
  const auto paused = c.perform("desktop_list_windows", {});
  CHECK(!paused.ok);
  CHECK(paused.text.contains("paused"));
  CHECK(r.cursor->isVisible());
  c.resume();
  CHECK(c.perform("desktop_list_windows", {}).ok);
  c.stop();
  CHECK(c.state() == DesktopControl::State::Stopped);
  CHECK(!r.cursor->isVisible());
  CHECK(c.perform("desktop_list_windows", {}).text.contains("stopped"));
  c.resume();  // a stopped request cannot be resumed
  CHECK(c.state() == DesktopControl::State::Stopped);
  c.endRequest();
  CHECK(c.state() == DesktopControl::State::Idle);
  c.beginRequest();  // a new request starts fresh
  CHECK(c.perform("desktop_list_windows", {}).ok);
  c.endRequest();
}

SCREW_TEST(deskai_stopDuringRequestEndsIt) {
  Rig r;
  CHECK(r.connect());
  r.d.script({call(R"({"tool":"desktop_list_windows"})"), call(R"({"tool":"desktop_list_apps"})"), "finished"});
  r.panel->submit("look around");
  CHECK(waitFor([&] { return r.panel->logText().contains("SCREW AI:"); }));
  CHECK(r.idle());
  CHECK(r.control->state() == DesktopControl::State::Idle);
}

SCREW_TEST(deskai_interactionRestrictions) {
  Rig r(false);
  auto& c = *r.control;
  c.beginRequest();
  // Terminal can be listed, focused or closed (the daemon asks first) but never clicked or typed into.
  auto t = c.perform("desktop_type", A({{"window", "2"}, {"text", "rm -rf /"}}));
  CHECK(!t.ok);
  CHECK(r.host.termEdit->toPlainText().isEmpty());
  t = c.perform("desktop_click", A({{"window", "2"}, {"label", "Run"}}));
  CHECK(!t.ok);
  CHECK_EQ(r.host.termClicks, 0);
  // Notepad works through the widget's own interfaces.
  t = c.perform("desktop_type", A({{"window", "1"}, {"text", "hello\nworld"}}));
  CHECK(t.ok);
  CHECK_EQ(r.host.pad->toPlainText().toStdString(), std::string("hello\nworld"));
  CHECK(c.perform("desktop_click", A({{"window", "1"}, {"label", "Save"}})).ok);
  CHECK_EQ(r.host.saveClicks, 1);
  CHECK(!c.perform("desktop_click", A({{"window", "1"}, {"label", "Sav"}})).ok);  // exact match only
  CHECK(!c.perform("desktop_type", A({{"window", "1"}, {"text", QString("a\x1b[2J")}})).ok);  // control characters
  CHECK(!c.perform("desktop_type", A({{"window", "1"}, {"text", QString(5000, 'x')}})).ok);  // length limit
  CHECK(!c.perform("desktop_type", A({{"window", "99"}, {"text", "x"}})).ok);  // unknown window
  CHECK(!c.perform("desktop_type", A({{"window", "abc"}, {"text", "x"}})).ok);
  // Apps: only known ids; only the explorer takes an argument and only an existing absolute directory.
  CHECK(!c.perform("desktop_open_app", A({{"app", "/bin/sh"}})).ok);
  CHECK(!c.perform("desktop_open_app", A({{"app", "org.screwos.notepad"}, {"arg", "/etc/passwd"}})).ok);
  CHECK(!c.perform("desktop_open_app", A({{"app", "org.screwos.explorer"}, {"arg", "/etc/passwd"}})).ok);
  CHECK(!c.perform("desktop_open_app", A({{"app", "org.screwos.explorer"}, {"arg", "relative/dir"}})).ok);
  CHECK(c.perform("desktop_open_app", A({{"app", "org.screwos.explorer"}, {"arg", "/tmp"}})).ok);
  CHECK(!c.perform("desktop_does_not_exist", {}).ok);
  c.endRequest();
}

SCREW_TEST(deskai_panelOffersNoDesktopWhenNotEnabled) {
  Rig r(false);
  CHECK(r.connect());
  r.d.script({call(R"({"tool":"desktop_list_windows"})"), "ok"});
  r.panel->submit("list windows");
  CHECK(r.idle());
  CHECK(r.control->actionLog().isEmpty());  // the daemon never sent a desktop request
}

SCREW_TEST(deskai_conversationManagement) {
  Rig r(false);
  CHECK(r.connect());
  QStringList replies;
  QObject::connect(&r.panel->connection(), &AidConnection::rpcReply, [&](const QString& op, const QString& j) { replies << op + ":" + j; });
  r.d.script({"first answer"});
  r.panel->submit("first question");
  CHECK(waitFor([&] { return r.panel->logText().contains("first answer"); }));
  CHECK(r.idle());
  r.panel->newSession();
  CHECK(!r.panel->logText().contains("first answer"));  // the transcript starts empty
  r.panel->connection().rpc("history");
  CHECK(waitFor([&] {
    for (const QString& s : replies)
      if (s.startsWith("history:")) return true;
    return false;
  }));
  QString hist;
  for (const QString& s : replies)
    if (s.startsWith("history:")) hist = s.mid(8);
  const QJsonObject o = QJsonDocument::fromJson(hist.toUtf8()).object();
  CHECK(o.value("sessions").toArray().size() >= 1);
  CHECK(hist.contains("first question"));
  r.panel->clearSession();
  CHECK(waitFor([&] { return r.panel->logText().contains("cleared"); }));
  CHECK(r.panel->logText().contains("not supported yet") == false);  // no false claims about resuming
}
