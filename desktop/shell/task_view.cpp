#include "task_view.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include "app_registry.h"
#include "shell_context.h"
#include "shell_style.h"
#include "theme_manager.h"

namespace screw::shell {

namespace {
constexpr int kCardW = 250, kCardH = 190, kThumbH = 120;

QStringList storedNames(const ThemeManager& tm) {
  QStringList out;
  const QJsonDocument d = QJsonDocument::fromJson(QByteArray::fromStdString(tm.config().getString("desktop.names")));
  if (d.isArray())
    for (const QJsonValue v : d.array()) out << v.toString();
  return out;
}

/// A card for one window: picture or app tile, title, close button. Click activates, right-click offers "Move to".
class WindowCard : public QPushButton {
 public:
  void setLogo(const QString& k) { logo_ = k; }
  WindowCard(const QString& title, const QString& app, const QString& glyph, const QPixmap& shot, bool minimized, QWidget* parent) : QPushButton(parent), title_(title), shot_(shot), glyph_(glyph), app_(app), minimized_(minimized) {
    setFixedSize(kCardW, kCardH);
    setStyleSheet("QPushButton{min-height:0;min-width:0;padding:0;border:none;background:transparent;}");
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setToolTip(title + (minimized ? " (minimized)" : QString()));
  }
  QString title() const { return title_; }
  // The application style sheet's min-height rule overrides setFixedSize, so the size is also stated through the size hints.
  QSize sizeHint() const override { return {kCardW, kCardH}; }
  QSize minimumSizeHint() const override { return {kCardW, kCardH}; }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(underMouse() ? style::accent() : style::panelBorder(), underMouse() ? 2 : 1));
    p.setBrush(underMouse() ? style::hover() : style::panel(false));
    p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), style::kRadius, style::kRadius);
    const QRect thumb(10, 34, width() - 20, kThumbH);
    p.setPen(Qt::NoPen);
    p.setBrush(style::field());
    p.drawRoundedRect(thumb, 6, 6);
    if (!shot_.isNull()) {
      const QPixmap sc = shot_.scaled(thumb.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
      p.drawPixmap(thumb.center() - QPoint(sc.width() / 2, sc.height() / 2), sc);
    } else {
      const QRectF lr(thumb.center().x() - 24, thumb.center().y() - 24, 48, 48);
      if (!style::drawLogo(p, lr, logo_, devicePixelRatioF())) {
        p.setBrush(style::tileColor(app_));
        p.drawRoundedRect(lr, 12, 12);
        p.setPen(Qt::white);
        p.setFont(style::uiFont(14, true));
        p.drawText(lr, Qt::AlignCenter, style::glyphFor(glyph_, app_));
      }
    }
    p.setPen(style::text());
    p.setFont(style::uiFont(9));
    p.drawText(QRect(12, 6, width() - 48, 24), Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(p.font()).elidedText(title_, Qt::ElideRight, width() - 48));
    p.setPen(style::muted());
    p.drawText(QRect(12, 34 + kThumbH + 4, width() - 24, 22), Qt::AlignVCenter | Qt::AlignLeft, minimized_ ? "Minimized" : app_);
  }

 private:
  QString title_;
  QPixmap shot_;
  QString glyph_, app_, logo_;
  bool minimized_;
};

/// A card for one virtual desktop (name and number of windows); double-click renames, the x closes it.
class DesktopCard : public QPushButton {
 public:
  DesktopCard(const QString& name, int windows, bool current, QWidget* parent) : QPushButton(parent), name_(name), windows_(windows), current_(current) {
    setFixedSize(168, 64);
    setStyleSheet("QPushButton{min-height:0;min-width:0;padding:0;border:none;background:transparent;}");
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setToolTip("Click to switch. Double-click to rename.");
  }
  std::function<void()> onRename;
  QSize sizeHint() const override { return {168, 64}; }
  QSize minimumSizeHint() const override { return {168, 64}; }

 protected:
  void mouseDoubleClickEvent(QMouseEvent*) override {
    if (onRename) onRename();
  }
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(current_ ? style::accent() : style::panelBorder(), current_ ? 2 : 1));
    p.setBrush(underMouse() ? style::hover() : style::panel(false));
    p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), style::kItemRadius, style::kItemRadius);
    p.setPen(style::text());
    p.setFont(style::uiFont(10, current_));
    p.drawText(QRect(12, 8, width() - 40, 26), Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(p.font()).elidedText(name_, Qt::ElideRight, width() - 44));
    p.setPen(style::muted());
    p.setFont(style::uiFont(8));
    p.drawText(QRect(12, 34, width() - 24, 20), Qt::AlignVCenter | Qt::AlignLeft, windows_ == 1 ? "1 window" : QString::number(windows_) + " windows");
  }

 private:
  QString name_;
  int windows_;
  bool current_;
};
}  // namespace

TaskView::TaskView(ShellContext& ctx, QWidget* parent) : QWidget(parent), ctx_(ctx) {
  setObjectName("taskView");
  setFocusPolicy(Qt::StrongFocus);
  auto* col = new QVBoxLayout(this);
  col->setContentsMargins(48, 36, 48, 72);
  col->setSpacing(18);
  setStyleSheet(style::flyoutStyleSheet());
  auto* deskRow = new QWidget(this);
  deskRow->setStyleSheet("background:transparent;");
  desktops_ = new QHBoxLayout(deskRow);
  desktops_->setContentsMargins(0, 0, 0, 0);
  desktops_->setSpacing(10);
  col->addWidget(deskRow);
  auto* scroll = new QScrollArea(this);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setStyleSheet("QScrollArea{background:transparent;}");
  gridHost_ = new QWidget();
  gridHost_->setStyleSheet("background:transparent;");
  grid_ = new QGridLayout(gridHost_);
  grid_->setSpacing(16);
  grid_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
  scroll->setWidget(gridHost_);
  scroll->viewport()->setStyleSheet("background:transparent;");
  col->addWidget(scroll, 1);
}

QString TaskView::desktopName(int index) const {
  const QStringList names = storedNames(ctx_.themes());
  if (index >= 0 && index < names.size() && !names[index].trimmed().isEmpty()) return names[index];
  return "Desktop " + QString::number(index + 1);
}

bool TaskView::renameDesktop(int index, const QString& name) {
  const int n = ctx_.windows().workspaceCount();
  if (index < 0 || index >= n) return false;
  QStringList names = storedNames(ctx_.themes());
  while (names.size() < n) names << QString();
  names[index] = name.trimmed().left(40).remove(QRegularExpression("[\\x00-\\x1f]"));
  QJsonArray a;
  for (const QString& s : names) a.append(s);
  const bool ok = ctx_.themes().setSetting("desktop.names", QJsonDocument(a).toJson(QJsonDocument::Compact).toStdString());
  refresh();
  return ok;
}

void TaskView::open() {
  setStyleSheet(style::flyoutStyleSheet());  // pick up a light/dark change
  refresh();
  show();
  raise();
  setFocus();
}

void TaskView::close() {
  if (!isVisible()) return;
  hide();
  emit closed();
}

void TaskView::refresh() {
  auto& wm = ctx_.windows();
  auto clear = [](QLayout* l) {
    while (QLayoutItem* it = l->takeAt(0)) {
      if (QWidget* w = it->widget()) {
        w->setProperty("dead", true);  // still a child until the event loop deletes it; lookups skip it
        w->hide();
        w->deleteLater();
      }
      delete it;
    }
  };
  clear(desktops_);
  clear(grid_);
  editor_ = nullptr;
  const int count = wm.workspaceCount();
  for (int i = 0; i < count; ++i) {
    int n = 0;
    for (const desktop::WindowId id : wm.all()) {
      const desktop::Window* w = wm.find(id);
      if (w != nullptr && w->workspace == i) ++n;
    }
    auto* card = new DesktopCard(desktopName(i), n, i == wm.currentWorkspace(), this);
    card->setObjectName("desktopCard");
    connect(card, &QPushButton::clicked, this, [this, i] { ctx_.windows().switchWorkspace(i); refresh(); });
    card->onRename = [this, i] { beginRename(i); };
    desktops_->addWidget(card);
    if (count > 1) {
      auto* x = new QPushButton("×", this);
      x->setObjectName("closeDesktop");
      x->setFixedSize(26, 26);
      x->setToolTip("Close this desktop; its windows move to the previous one");
      x->setStyleSheet(style::themed("QPushButton{background:#1B2A4A;color:#E6EAF2;border-radius:13px;text-align:center;padding:0;}QPushButton:hover{background:#B91C1C;color:white;}"));
      connect(x, &QPushButton::clicked, this, [this, i] {
        // Names after the removed desktop shift down with it.
        QStringList names = storedNames(ctx_.themes());
        if (i < names.size()) names.removeAt(i);
        QJsonArray a;
        for (const QString& s : names) a.append(s);
        ctx_.windows().removeWorkspace(i);
        ctx_.themes().setSetting("desktop.names", QJsonDocument(a).toJson(QJsonDocument::Compact).toStdString());
        refresh();
      });
      desktops_->addWidget(x);
    }
  }
  auto* add = new QPushButton("+  New desktop", this);
  add->setObjectName("newDesktop");
  add->setFixedHeight(64);
  add->setEnabled(count < desktop::WindowManager::kMaxWorkspaces);
  add->setStyleSheet(style::themed("QPushButton{background:#1B2A4A;color:#E6EAF2;border-radius:8px;padding:0 16px;min-height:48px;text-align:center;}QPushButton:hover{background:#243150;}QPushButton:disabled{color:#64748B;}"));
  connect(add, &QPushButton::clicked, this, [this] {
    if (ctx_.windows().addWorkspace()) ctx_.windows().switchWorkspace(ctx_.windows().workspaceCount() - 1);
    refresh();
  });
  newDesktop_ = add;
  desktops_->addWidget(add);
  desktops_->addStretch(1);

  int idx = 0;
  const int perRow = std::max(1, (width() - 96) / (kCardW + 16));
  for (const desktop::WindowId id : wm.all()) {
    const desktop::Window* w = wm.find(id);
    if (w == nullptr || w->workspace != wm.currentWorkspace()) continue;
    const AppDescriptor* d = ctx_.registry().find(QString::fromStdString(w->appId));
    const QString app = d != nullptr ? d->name : QString::fromStdString(w->appId).section('.', -1);
    const bool min = w->state == desktop::WindowState::Minimized;
    auto* c = new WindowCard(QString::fromStdString(w->title), app, d != nullptr ? d->glyph : QString(), thumbnail && !min ? thumbnail(id) : QPixmap(), min, gridHost_);
    c->setLogo(QString::fromStdString(w->appId));
    c->setObjectName("windowCard");
    c->setProperty("title", QString::fromStdString(w->title));
    connect(c, &QPushButton::clicked, this, [this, id] {
      ctx_.windows().focus(id);
      close();
    });
    c->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(c, &QWidget::customContextMenuRequested, this, [this, id, c](const QPoint& pt) {
      QMenu m(this);
      QMenu* mv = m.addMenu("Move to desktop");
      for (int i = 0; i < ctx_.windows().workspaceCount(); ++i) {
        QAction* a = mv->addAction(desktopName(i), this, [this, id, i] { ctx_.windows().moveToWorkspace(id, i); refresh(); });
        a->setEnabled(i != ctx_.windows().currentWorkspace());
      }
      m.addAction("Close window", this, [this, id] { emit closeWindowRequested(id); });
      m.exec(c->mapToGlobal(pt));
    });
    auto* x = new QPushButton("×", c);
    x->setObjectName("closeWindowCard");
    x->setFixedSize(24, 24);
    x->move(kCardW - 30, 5);
    x->setToolTip("Close window");
    x->setStyleSheet("QPushButton{background:transparent;color:#94A3B8;border-radius:12px;text-align:center;padding:0;}QPushButton:hover{background:#B91C1C;color:white;}");
    connect(x, &QPushButton::clicked, this, [this, id] { emit closeWindowRequested(id); });
    grid_->addWidget(c, idx / perRow, idx % perRow);
    ++idx;
  }
  if (idx == 0) {
    auto* l = new QLabel("No windows on this desktop", gridHost_);
    l->setStyleSheet(style::themed("color:#94A3B8;font-size:14px;"));
    grid_->addWidget(l, 0, 0);
  }
}

void TaskView::beginRename(int index) {
  if (editor_ != nullptr) editor_->deleteLater();
  QWidget* card = desktopCard(index);
  if (card == nullptr) return;
  editor_ = new QLineEdit(this);
  editor_->setObjectName("renameEditor");
  editor_->setText(desktopName(index));
  editor_->setMaxLength(40);
  editor_->setGeometry(card->geometry().adjusted(2, 14, -2, -14));
  editor_->selectAll();
  editor_->show();
  editor_->setFocus();
  QLineEdit* ed = editor_;
  auto commit = [this, index, ed] {
    if (editor_ != ed) return;
    editor_ = nullptr;
    const QString t = ed->text();
    ed->deleteLater();
    renameDesktop(index, t == desktopName(index) ? QString(storedNames(ctx_.themes()).value(index)) : t);
  };
  connect(ed, &QLineEdit::returnPressed, this, commit);
  connect(ed, &QLineEdit::editingFinished, this, commit);
}

namespace {
/// Visible buttons with an object name (cards waiting for deletion are marked dead and skipped).
QList<QPushButton*> visibleByName(const QWidget* root, const QString& name) {
  QList<QPushButton*> out;
  for (QPushButton* b : root->findChildren<QPushButton*>(name))
    if (!b->property("dead").toBool()) out << b;
  return out;
}
}  // namespace

QStringList TaskView::cardTitles() const {
  QStringList out;
  for (QPushButton* c : visibleByName(gridHost_, "windowCard")) out << c->property("title").toString();
  return out;
}
int TaskView::desktopCardCount() const { return static_cast<int>(visibleByName(this, "desktopCard").size()); }
QWidget* TaskView::windowCard(int i) const {
  const auto cards = visibleByName(gridHost_, "windowCard");
  return i >= 0 && i < cards.size() ? cards[i] : nullptr;
}
QWidget* TaskView::desktopCard(int i) const {
  const auto cards = visibleByName(this, "desktopCard");
  return i >= 0 && i < cards.size() ? cards[i] : nullptr;
}

void TaskView::paintEvent(QPaintEvent*) {
  QPainter p(this);
  QColor scrim = style::light() ? QColor(235, 240, 248, 232) : QColor(8, 13, 26, 226);
  if (ctx_.themes().effective().reducedGraphics) scrim.setAlpha(255);
  p.fillRect(rect(), scrim);
}

void TaskView::keyPressEvent(QKeyEvent* e) {
  if (e->key() == Qt::Key_Escape) {
    close();
    e->accept();
    return;
  }
  QWidget::keyPressEvent(e);
}

void TaskView::mousePressEvent(QMouseEvent* e) {
  // A click on empty background dismisses the overview, like Windows.
  QWidget* hit = childAt(e->position().toPoint());
  if (hit == nullptr || hit == gridHost_ || hit->objectName() == "qt_scrollarea_viewport") close();
  else QWidget::mousePressEvent(e);
}

}  // namespace screw::shell
