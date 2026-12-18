#include "desktop_control.h"

#include <QAbstractButton>
#include <QDir>
#include <QFileInfo>
#include <QPlainTextEdit>

#include "ai_cursor.h"

namespace screw::shell {

namespace {
QString stripMnemonic(QString s) {
  s.replace("&&", "\x01");
  s.remove('&');
  s.replace('\x01', '&');
  return s.trimmed();
}
QPoint centerOnScreen(QWidget* w) { return w->mapToGlobal(w->rect().center()); }
}  // namespace

bool DesktopControl::controllableApp(const QString& appId) { return appId == "org.screwos.notepad" || appId == "org.screwos.calculator"; }

void DesktopControl::setState(State s) {
  if (state_ == s) return;
  state_ = s;
  if (cursor_ != nullptr) cursor_->setActive(s == State::Running || s == State::Paused);
  emit stateChanged(s);
}

void DesktopControl::beginRequest() { setState(State::Running); }
void DesktopControl::endRequest() { setState(State::Idle); }
void DesktopControl::pause() {
  if (state_ == State::Running) setState(State::Paused);
}
void DesktopControl::resume() {
  if (state_ == State::Paused) setState(State::Running);
}
void DesktopControl::stop() {
  if (state_ == State::Running || state_ == State::Paused) setState(State::Stopped);
}

QString DesktopControl::describeWindow(quint32 id) const {
  for (const auto& w : host_.windows())
    if (w.id == id) return w.title + " (" + w.appId + ")";
  return {};
}

DesktopControl::Outcome DesktopControl::refuse(const QString& tool, const QString& why) {
  const QString line = "refused " + tool + ": " + why;
  log_ << line;
  emit actionLogged(line);
  return {false, why};
}

DesktopControl::Outcome DesktopControl::done(const QString& tool, const QString& what, const QString& text) {
  const QString line = tool + " " + what;
  log_ << line;
  while (log_.size() > 200) log_.removeFirst();
  emit actionLogged(line);
  return {true, text};
}

bool DesktopControl::parseWindow(const QMap<QString, QString>& args, quint32* id) const {
  bool ok = false;
  const uint v = args.value("window").toUInt(&ok);
  if (!ok || v == 0) return false;
  *id = v;
  return true;
}

DesktopControl::Outcome DesktopControl::perform(const QString& tool, const QMap<QString, QString>& args) {
  if (state_ == State::Stopped) return refuse(tool, "the user stopped AI desktop control");
  if (state_ == State::Paused) return refuse(tool, "the user paused AI desktop control; wait or tell the user");
  if (state_ != State::Running) return refuse(tool, "no AI request is active");

  if (tool == "desktop_list_apps") {
    QString out;
    for (const auto& a : host_.apps()) out += a.id + " | " + a.name + "\n";
    return done(tool, "", out);
  }
  if (tool == "desktop_list_windows") {
    QString out;
    for (const auto& w : host_.windows()) out += QString("%1 | %2 | %3 | %4\n").arg(w.id).arg(w.appId, w.title, w.state);
    return done(tool, "", out.isEmpty() ? QString("(no windows open)") : out);
  }
  if (tool == "desktop_open_app") {
    const QString app = args.value("app");
    bool known = false;
    for (const auto& a : host_.apps())
      if (a.id == app) known = true;
    if (!known) return refuse(tool, "unknown app '" + app.left(60) + "'");
    QString arg = args.value("arg");
    if (!arg.isEmpty()) {
      if (app != "org.screwos.explorer") return refuse(tool, "only the file explorer takes an argument");
      const QFileInfo fi(arg);
      if (!fi.isAbsolute() || !fi.isDir()) return refuse(tool, "the folder must be an existing absolute path");
      arg = fi.canonicalFilePath();
    }
    const quint32 id = host_.openApp(app, arg);
    if (id == 0) return refuse(tool, "the app could not be opened");
    if (cursor_ != nullptr)
      if (QWidget* c = host_.contentOf(id)) cursor_->moveToGlobal(centerOnScreen(c));
    return done(tool, app + (arg.isEmpty() ? "" : " " + arg), QString("opened window %1").arg(id));
  }
  quint32 id = 0;
  if (!parseWindow(args, &id)) return refuse(tool, "'window' must be a window id from desktop_list_windows");
  QWidget* content = host_.contentOf(id);
  QString appId;
  for (const auto& w : host_.windows())
    if (w.id == id) appId = w.appId;
  if (content == nullptr || appId.isEmpty()) return refuse(tool, "no such window");

  if (tool == "desktop_focus_window") {
    if (!host_.focusWindow(id)) return refuse(tool, "cannot focus that window");
    if (cursor_ != nullptr) cursor_->moveToGlobal(centerOnScreen(content));
    return done(tool, QString("window %1").arg(id), "focused");
  }
  if (tool == "desktop_close_window") {
    if (cursor_ != nullptr) cursor_->moveToGlobal(centerOnScreen(content));
    if (!host_.closeWindow(id)) return refuse(tool, "the window did not close (the app may have asked the user about unsaved work)");
    return done(tool, QString("window %1 (%2)").arg(id).arg(appId), "closed");
  }
  if (tool == "desktop_click" || tool == "desktop_type") {
    if (!controllableApp(appId)) return refuse(tool, "the AI may only click or type in Notepad and Calculator (this is " + appId + ")");
    if (tool == "desktop_click") {
      const QString label = args.value("label").trimmed();
      if (label.isEmpty()) return refuse(tool, "'label' is empty");
      QAbstractButton* hit = nullptr;
      int matches = 0;
      for (QAbstractButton* b : content->findChildren<QAbstractButton*>()) {
        if (!b->isVisible() || !b->isEnabled() || stripMnemonic(b->text()) != label) continue;
        hit = b;
        ++matches;
      }
      if (matches == 0) return refuse(tool, "no enabled button labelled '" + label.left(40) + "' in that window");
      if (matches > 1) return refuse(tool, "more than one button is labelled '" + label.left(40) + "'");
      if (cursor_ != nullptr) cursor_->moveToGlobal(centerOnScreen(hit));
      hit->click();  // the widget's own click handler: no synthetic input events
      return done(tool, QString("window %1 button '%2'").arg(id).arg(label.left(40)), "clicked");
    }
    QString text = args.value("text");
    if (text.size() > kMaxTypeChars) return refuse(tool, QString("text is longer than %1 characters").arg(kMaxTypeChars));
    for (const QChar ch : text)
      if (ch.unicode() < 0x20 && ch != '\n' && ch != '\t') return refuse(tool, "text contains control characters");
    QPlainTextEdit* edit = content->findChild<QPlainTextEdit*>();
    if (edit == nullptr || edit->isReadOnly()) return refuse(tool, "that window has no editable text area");
    if (cursor_ != nullptr) cursor_->moveToGlobal(centerOnScreen(edit));
    edit->insertPlainText(text);
    return done(tool, QString("window %1, %2 characters").arg(id).arg(text.size()), "typed");
  }
  return refuse(tool, "unknown desktop action");
}

}  // namespace screw::shell
