#include "app_switcher.h"

#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include "shell_context.h"
#include "shell_style.h"

namespace screw::shell {
namespace {
constexpr int kTileW = 150, kTileH = 124, kGap = 10, kPad = 16, kPerRow = 6;
}

AppSwitcher::AppSwitcher(ShellContext& ctx, QWidget* shell) : QWidget(shell), ctx_(ctx) {
  setObjectName("appSwitcher");
  setFocusPolicy(Qt::StrongFocus);
  hide();
}

std::vector<desktop::WindowId> AppSwitcher::order(const desktop::WindowManager& wm) {
  std::vector<desktop::WindowId> out;
  const auto stack = wm.stack();  // bottom to top
  for (auto it = stack.rbegin(); it != stack.rend(); ++it) out.push_back(*it);
  for (const desktop::WindowId id : wm.all()) {
    const desktop::Window* w = wm.find(id);
    if (w != nullptr && w->workspace == wm.currentWorkspace() && w->state == desktop::WindowState::Minimized) out.push_back(id);
  }
  return out;
}

void AppSwitcher::open(bool forward) {
  ids_ = order(ctx_.windows());
  if (ids_.empty()) return;
  // Selection starts on the previous window (index 1), like Windows; Shift+Alt+Tab starts on the last one.
  index_ = forward ? (ids_.size() > 1 ? 1 : 0) : static_cast<int>(ids_.size()) - 1;
  layoutStrip();
  raise();
  show();
  setFocus(Qt::ShortcutFocusReason);
  update();
  // A quick tap: Alt is already up, so there will be no release event to wait for.
  if (!(QGuiApplication::queryKeyboardModifiers() & Qt::AltModifier) && qEnvironmentVariableIsEmpty("SCREW_SWITCHER_HOLD")) commit();
}

void AppSwitcher::step(bool forward) {
  if (!isVisible()) {
    open(forward);
    return;
  }
  const int n = static_cast<int>(ids_.size());
  if (n == 0) return;
  index_ = (index_ + (forward ? 1 : n - 1)) % n;
  update();
}

desktop::WindowId AppSwitcher::selected() const {
  return index_ >= 0 && index_ < static_cast<int>(ids_.size()) ? ids_[static_cast<std::size_t>(index_)] : desktop::kNoWindow;
}

QStringList AppSwitcher::titles() const {
  QStringList out;
  for (const desktop::WindowId id : ids_) {
    const desktop::Window* w = ctx_.windows().find(id);
    out << (w ? QString::fromStdString(w->title) : QString());
  }
  return out;
}

void AppSwitcher::commit() {
  const desktop::WindowId id = selected();
  hide();
  if (id != desktop::kNoWindow && ctx_.windows().find(id) != nullptr) {
    ctx_.windows().focus(id);
    emit windowChosen(id);
  }
}

void AppSwitcher::cancel() { hide(); }

void AppSwitcher::layoutStrip() {
  const int n = static_cast<int>(ids_.size());
  const int cols = qMin(n, kPerRow);
  const int rows = (n + kPerRow - 1) / kPerRow;
  const QSize s(kPad * 2 + cols * kTileW + (cols - 1) * kGap, kPad * 2 + rows * kTileH + (rows - 1) * kGap + 30);
  const QWidget* p = parentWidget();
  setGeometry((p->width() - s.width()) / 2, (p->height() - s.height()) / 2, s.width(), s.height());
}

QRect AppSwitcher::tileRect(int i) const {
  return QRect(kPad + (i % kPerRow) * (kTileW + kGap), kPad + (i / kPerRow) * (kTileH + kGap), kTileW, kTileH);
}

void AppSwitcher::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(QPen(style::panelBorder(), 1));
  p.setBrush(style::panel(true));
  p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), style::kRadius, style::kRadius);
  for (int i = 0; i < static_cast<int>(ids_.size()); ++i) {
    const desktop::Window* w = ctx_.windows().find(ids_[static_cast<std::size_t>(i)]);
    if (w == nullptr) continue;
    const QRect r = tileRect(i);
    const bool sel = i == index_;
    p.setPen(QPen(sel ? style::accent() : style::panelBorder(), sel ? 2 : 1));
    p.setBrush(sel ? style::hover() : style::panel(false));
    p.drawRoundedRect(QRectF(r).adjusted(1, 1, -1, -1), style::kItemRadius, style::kItemRadius);
    const QString app = QString::fromStdString(w->appId);
    const AppDescriptor* d = ctx_.registry().find(app);
    const QRect tile(r.center().x() - 24, r.top() + 14, 48, 48);
    p.setPen(Qt::NoPen);
    if (!style::drawLogo(p, tile, app, devicePixelRatioF())) {
      p.setBrush(style::tileColor(d ? d->name : app));
      p.drawRoundedRect(tile, 12, 12);
      p.setPen(Qt::white);
      p.setFont(style::uiFont(14, true));
      p.drawText(tile, Qt::AlignCenter, style::glyphFor(d ? d->glyph : QString(), d ? d->name : app));
    }
    p.setPen(style::text());
    p.setFont(style::uiFont(9));
    const QString title = QString::fromStdString(w->title);
    p.drawText(QRect(r.left() + 8, r.top() + 72, r.width() - 16, 22), Qt::AlignCenter, QFontMetrics(p.font()).elidedText(title, Qt::ElideRight, r.width() - 16));
    if (w->state == desktop::WindowState::Minimized) {
      p.setPen(style::muted());
      p.drawText(QRect(r.left() + 8, r.top() + 94, r.width() - 16, 20), Qt::AlignCenter, "Minimized");
    }
  }
  p.setPen(style::muted());
  p.setFont(style::uiFont(9));
  if (index_ >= 0 && index_ < static_cast<int>(ids_.size())) {
    const desktop::Window* w = ctx_.windows().find(ids_[static_cast<std::size_t>(index_)]);
    if (w != nullptr) p.drawText(QRect(kPad, height() - 30, width() - 2 * kPad, 24), Qt::AlignCenter, QString::fromStdString(w->title));
  }
}

void AppSwitcher::keyPressEvent(QKeyEvent* e) {
  switch (e->key()) {
    case Qt::Key_Tab: step(!(e->modifiers() & Qt::ShiftModifier)); break;
    case Qt::Key_Backtab: step(false); break;
    case Qt::Key_Right: case Qt::Key_Down: step(true); break;
    case Qt::Key_Left: case Qt::Key_Up: step(false); break;
    case Qt::Key_Return: case Qt::Key_Enter: commit(); break;
    case Qt::Key_Escape: cancel(); break;
    default: QWidget::keyPressEvent(e);
  }
}

void AppSwitcher::keyReleaseEvent(QKeyEvent* e) {
  if (e->key() == Qt::Key_Alt && !e->isAutoRepeat()) commit();
  else QWidget::keyReleaseEvent(e);
}

void AppSwitcher::mousePressEvent(QMouseEvent* e) {
  for (int i = 0; i < static_cast<int>(ids_.size()); ++i) {
    if (tileRect(i).contains(e->position().toPoint())) {
      index_ = i;
      commit();
      return;
    }
  }
}

void AppSwitcher::focusOutEvent(QFocusEvent*) {
  // Another window took the keyboard (for example a dialog): nothing is left to release, so just go away.
  if (isVisible()) hide();
}

}  // namespace screw::shell
