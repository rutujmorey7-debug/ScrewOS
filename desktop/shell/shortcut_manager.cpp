#include "shortcut_manager.h"

#include <QShortcut>
#include <QWidget>

#include "theme_manager.h"

namespace screw::shell {

using desktop::Snap;
using desktop::WindowState;

ShortcutManager::ShortcutManager(ThemeManager& themes, QObject* parent) : QObject(parent), themes_(themes) {}

void ShortcutManager::declare(ShortcutAction a) {
  for (auto& e : actions_) {
    if (e.id == a.id) {
      e.handler = std::move(a.handler);
      return;
    }
  }
  QStringList norm;
  for (const QString& k : a.defaults) {
    const QString n = normalize(k);
    if (!n.isEmpty()) norm << n;
  }
  a.defaults = norm;
  actions_.push_back(std::move(a));
}

bool ShortcutManager::bind(const QString& id, std::function<void()> handler) {
  for (auto& e : actions_) {
    if (e.id == id) {
      e.handler = std::move(handler);
      return true;
    }
  }
  return false;
}

const ShortcutAction* ShortcutManager::find(const QString& id) const {
  for (const auto& a : actions_)
    if (a.id == id) return &a;
  return nullptr;
}

QStringList ShortcutManager::defaultKeys(const QString& id) const {
  const ShortcutAction* a = find(id);
  return a ? a->defaults : QStringList{};
}

QStringList ShortcutManager::keys(const QString& id) const {
  const ShortcutAction* a = find(id);
  if (a == nullptr) return {};
  const QString v = QString::fromStdString(themes_.config().getString(settingKey(id).toStdString()));
  if (v.isEmpty()) return a->defaults;
  if (v == "none") return {};
  QStringList out;
  for (const QString& part : v.split('|', Qt::SkipEmptyParts)) {
    const QString n = normalize(part);
    if (!n.isEmpty()) out << n;
  }
  return out;
}

bool ShortcutManager::isCustomized(const QString& id) const {
  return !themes_.config().getString(settingKey(id).toStdString()).empty();
}

QString ShortcutManager::pretty(const QString& sequence) {
  QString s = QKeySequence(sequence, QKeySequence::PortableText).toString(QKeySequence::PortableText);
  s.replace("Meta+", "Win+");
  if (s == "Meta") s = "Win";
  return s;
}

QString ShortcutManager::displayKeys(const QString& id) const {
  QStringList out;
  for (const QString& k : keys(id)) out << pretty(k);
  return out.isEmpty() ? QString("Not set") : out.join(", ");
}

QString ShortcutManager::normalize(const QString& sequence) {
  const QString t = sequence.trimmed();
  if (t.isEmpty()) return {};
  const QKeySequence ks(t, QKeySequence::PortableText);
  if (ks.isEmpty() || ks.count() != 1) return {};
  return ks.toString(QKeySequence::PortableText);
}

ShortcutManager::Result ShortcutManager::validate(const QString& sequence) {
  const QString n = normalize(sequence);
  if (n.isEmpty()) return Result::Invalid;
  const QKeySequence ks(n, QKeySequence::PortableText);
  const int k = ks[0].toCombined();
  const int key = k & ~static_cast<int>(Qt::KeyboardModifierMask);
  const auto mods = static_cast<unsigned>(k) & static_cast<unsigned>(Qt::KeyboardModifierMask);
  if (key == Qt::Key_Meta || key == Qt::Key_Control || key == Qt::Key_Alt || key == Qt::Key_Shift) return Result::Reserved;
  const bool functionKey = key >= Qt::Key_F1 && key <= Qt::Key_F35;
  const bool strong = (mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0;
  if (!strong && !functionKey) return Result::Invalid;  // a bare letter or Shift+letter would steal typing in every app
  // Editing keys every application relies on.
  if (mods == Qt::ControlModifier) {
    switch (key) {
      case Qt::Key_C: case Qt::Key_V: case Qt::Key_X: case Qt::Key_Z: case Qt::Key_Y: case Qt::Key_A: return Result::Reserved;
      default: break;
    }
  }
  if (mods == Qt::ShiftModifier && (key == Qt::Key_Insert || key == Qt::Key_Delete)) return Result::Reserved;
  if (mods == 0 && (key == Qt::Key_F1 || key == Qt::Key_F2)) return Result::Reserved;  // help and rename keep their meaning in apps
  return Result::Ok;
}

QString ShortcutManager::ownerOf(const QString& sequence) const {
  const QString n = normalize(sequence);
  if (n.isEmpty()) return {};
  for (const auto& a : actions_)
    if (keys(a.id).contains(n)) return a.id;
  return {};
}

QString ShortcutManager::conflictFor(const QString& id, const QString& sequence) const {
  const QString n = normalize(sequence);
  if (n.isEmpty()) return {};
  for (const auto& a : actions_)
    if (a.id != id && keys(a.id).contains(n)) return a.id;
  return {};
}

void ShortcutManager::store(const QString& id, const QString& value) {
  themes_.setSetting(settingKey(id).toStdString(), value.toStdString());
}

ShortcutManager::Result ShortcutManager::setKeys(const QString& id, const QString& sequence, bool takeOver, QString* conflictId) {
  if (find(id) == nullptr) return Result::Unknown;
  const Result v = validate(sequence);
  if (v != Result::Ok) return v;
  const QString n = normalize(sequence);
  const QString other = conflictFor(id, n);
  if (!other.isEmpty()) {
    if (conflictId != nullptr) *conflictId = other;
    if (!takeOver) return Result::Conflict;
    QStringList rest = keys(other);
    rest.removeAll(n);
    store(other, rest.isEmpty() ? QString("none") : rest.join('|'));
  }
  store(id, n == defaultKeys(id).join('|') ? QString() : n);
  rebuild();
  emit changed();
  return Result::Ok;
}

bool ShortcutManager::disable(const QString& id) {
  if (find(id) == nullptr) return false;
  store(id, defaultKeys(id).isEmpty() ? QString() : QString("none"));
  rebuild();
  emit changed();
  return true;
}

bool ShortcutManager::reset(const QString& id) {
  if (find(id) == nullptr) return false;
  store(id, QString());
  // A default may now collide with a key the user moved elsewhere: the user's explicit choice wins, the default is dropped.
  rebuild();
  emit changed();
  return true;
}

void ShortcutManager::resetAll() {
  for (const auto& a : actions_) store(a.id, QString());
  rebuild();
  emit changed();
}

bool ShortcutManager::trigger(const QString& id) {
  if (suspended_) return false;
  const ShortcutAction* a = find(id);
  if (a == nullptr || !a->handler) return false;
  a->handler();
  return true;
}

int ShortcutManager::liveShortcutCount() const noexcept { return static_cast<int>(live_.size()); }

void ShortcutManager::attach(QWidget* owner) {
  owner_ = owner;
  rebuild();
}

void ShortcutManager::rebuild() {
  for (QShortcut* s : live_) {
    s->setEnabled(false);
    s->deleteLater();
  }
  live_.clear();
  if (owner_ == nullptr) return;
  QStringList taken;  // first owner of a sequence wins, so one key never fires two actions
  for (const auto& a : actions_) {
    if (!a.handler) continue;
    for (const QString& k : keys(a.id)) {
      if (taken.contains(k)) continue;
      taken << k;
      auto* sc = new QShortcut(QKeySequence(k, QKeySequence::PortableText), owner_);
      sc->setContext(Qt::ApplicationShortcut);
      connect(sc, &QShortcut::activated, this, [this, id = a.id] { trigger(id); });
      live_.push_back(sc);
    }
  }
}

ShortcutManager::ArrowResult ShortcutManager::arrowAction(WindowState state, Snap snap, Arrow arrow) {
  using R = ArrowResult;
  auto S = [](Snap s) { R r; r.kind = R::Snap; r.snap = s; return r; };
  auto K = [](R::Kind k) { R r; r.kind = k; return r; };
  if (state == WindowState::Fullscreen) return K(R::Nothing);
  if (state == WindowState::Minimized) return arrow == Arrow::Up ? K(R::Restore) : K(R::Nothing);
  if (state == WindowState::Maximized) {
    switch (arrow) {
      case Arrow::Left: return S(Snap::Left);
      case Arrow::Right: return S(Snap::Right);
      case Arrow::Down: return K(R::Restore);
      case Arrow::Up: return K(R::Nothing);
    }
  }
  switch (snap) {
    case Snap::None: case Snap::Top:
      switch (arrow) {
        case Arrow::Left: return S(Snap::Left);
        case Arrow::Right: return S(Snap::Right);
        case Arrow::Up: return K(R::Maximize);
        case Arrow::Down: return K(R::Minimize);
      }
      break;
    case Snap::Left:
      switch (arrow) {
        case Arrow::Left: return K(R::Nothing);
        case Arrow::Right: return K(R::Restore);
        case Arrow::Up: return S(Snap::TopLeft);
        case Arrow::Down: return S(Snap::BottomLeft);
      }
      break;
    case Snap::Right:
      switch (arrow) {
        case Arrow::Left: return K(R::Restore);
        case Arrow::Right: return K(R::Nothing);
        case Arrow::Up: return S(Snap::TopRight);
        case Arrow::Down: return S(Snap::BottomRight);
      }
      break;
    case Snap::TopLeft:
      switch (arrow) {
        case Arrow::Left: return K(R::Nothing);
        case Arrow::Right: return S(Snap::TopRight);
        case Arrow::Up: return K(R::Maximize);
        case Arrow::Down: return S(Snap::Left);
      }
      break;
    case Snap::TopRight:
      switch (arrow) {
        case Arrow::Left: return S(Snap::TopLeft);
        case Arrow::Right: return K(R::Nothing);
        case Arrow::Up: return K(R::Maximize);
        case Arrow::Down: return S(Snap::Right);
      }
      break;
    case Snap::BottomLeft:
      switch (arrow) {
        case Arrow::Left: return K(R::Nothing);
        case Arrow::Right: return S(Snap::BottomRight);
        case Arrow::Up: return S(Snap::Left);
        case Arrow::Down: return K(R::Minimize);
      }
      break;
    case Snap::BottomRight:
      switch (arrow) {
        case Arrow::Left: return S(Snap::BottomLeft);
        case Arrow::Right: return K(R::Nothing);
        case Arrow::Up: return S(Snap::Right);
        case Arrow::Down: return K(R::Minimize);
      }
      break;
  }
  return K(R::Nothing);
}

void declareDefaultShortcuts(ShortcutManager& m) {
  auto d = [&m](const char* id, const char* cat, const char* title, std::initializer_list<const char*> keys, const char* desc = "") {
    ShortcutAction a;
    a.id = id;
    a.category = cat;
    a.title = title;
    a.description = desc;
    for (const char* k : keys) a.defaults << k;
    m.declare(std::move(a));
  };
  const char* sys = "System";
  d("start.toggle", sys, "Open or close the Start menu", {"Meta", "Ctrl+Esc"});
  d("search.open", sys, "Search", {"Meta+S", "Meta+Q"}, "Opens the Start menu with the search box focused");
  d("run", sys, "Run…", {"Meta+R"}, "Open a program, folder or document by name");
  d("lock", sys, "Lock the screen", {"Meta+L"}, "Needs a screen locker (swaylock, gtklock or waylock) to be installed");
  d("explorer", sys, "Open File Explorer", {"Meta+E"});
  d("settings", sys, "Open Settings", {"Meta+I"});
  d("quickmenu", sys, "Quick link menu", {"Meta+X"}, "Power user menu above the Start button");
  d("taskmanager", sys, "Open Task Manager", {"Ctrl+Shift+Esc"});
  d("terminal", sys, "Open Terminal", {"Ctrl+Alt+T"});
  d("notifications", sys, "Notification center", {"Meta+N", "Meta+A"});
  d("clipboard", sys, "Clipboard history", {"Meta+V"});
  d("display", sys, "Display settings", {"Meta+P"}, "Opens Settings > Display (there is no projector mode)");
  d("accessibility", sys, "Accessibility settings", {"Meta+U"});
  d("about", sys, "About this computer", {"Meta+Pause"});
  d("ai.stop", sys, "Stop the AI controlling the desktop", {"Ctrl+Alt+Esc"}, "Emergency stop");
  const char* win = "Windows";
  d("desktop.show", win, "Show the desktop", {"Meta+D"}, "Press again to bring the windows back");
  d("window.minimizeAll", win, "Minimize all windows", {"Meta+M"});
  d("window.restoreAll", win, "Restore minimized windows", {"Meta+Shift+M"});
  d("window.switch", win, "Switch windows (App Switcher)", {"Alt+Tab"}, "Hold Alt and press Tab to move, release Alt to switch");
  d("window.switchBack", win, "Switch windows backwards", {"Alt+Shift+Tab"});
  d("taskview", win, "Task View", {"Meta+Tab"});
  d("window.close", win, "Close the active window", {"Alt+F4"});
  d("window.fullscreen", win, "Full screen on or off", {"F11"});
  d("window.snap.left", win, "Snap window left", {"Meta+Left"}, "Also moves between the quarters of the screen");
  d("window.snap.right", win, "Snap window right", {"Meta+Right"});
  d("window.snap.up", win, "Maximize / snap up", {"Meta+Up"});
  d("window.snap.down", win, "Restore / minimize / snap down", {"Meta+Down"});
  const char* vd = "Virtual desktops";
  d("vdesktop.new", vd, "New desktop", {"Meta+Ctrl+D"});
  d("vdesktop.close", vd, "Close the current desktop", {"Meta+Ctrl+F4"}, "Its windows move to the previous desktop");
  d("vdesktop.next", vd, "Next desktop", {"Meta+Ctrl+Right", "Ctrl+Alt+Right"});
  d("vdesktop.prev", vd, "Previous desktop", {"Meta+Ctrl+Left", "Ctrl+Alt+Left"});
  d("vdesktop.moveNext", vd, "Move window to the next desktop", {"Meta+Ctrl+Shift+Right"});
  d("vdesktop.movePrev", vd, "Move window to the previous desktop", {"Meta+Ctrl+Shift+Left"});
  const char* tb = "Taskbar";
  static const char* const ids[9] = {"taskbar.app.1", "taskbar.app.2", "taskbar.app.3", "taskbar.app.4", "taskbar.app.5", "taskbar.app.6", "taskbar.app.7", "taskbar.app.8", "taskbar.app.9"};
  static const char* const keysN[9] = {"Meta+1", "Meta+2", "Meta+3", "Meta+4", "Meta+5", "Meta+6", "Meta+7", "Meta+8", "Meta+9"};
  static const char* const titles[9] = {"Taskbar app 1", "Taskbar app 2", "Taskbar app 3", "Taskbar app 4", "Taskbar app 5", "Taskbar app 6", "Taskbar app 7", "Taskbar app 8", "Taskbar app 9"};
  for (int i = 0; i < 9; ++i) d(ids[i], tb, titles[i], {keysN[i]}, "Starts the app, or switches to it if it is running");
}

}  // namespace screw::shell
