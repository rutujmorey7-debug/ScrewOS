#include "notification_center.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include "notification_model.h"
#include "shell_context.h"
#include "shell_style.h"
#include "theme_manager.h"

namespace screw::shell {

NotificationCenter::NotificationCenter(NotificationModel& model, ShellContext& ctx, QWidget* shell)
    : Flyout(shell, ctx.themes().effective().reducedGraphics), model_(model), ctx_(ctx) {
  setObjectName("notificationCenter");
  setStyleSheet(style::flyoutStyleSheet());
  setFixedWidth(380);
  auto* col = new QVBoxLayout(this);
  col->setContentsMargins(16, 14, 16, 14);
  col->setSpacing(8);

  auto* head = new QHBoxLayout();
  auto* title = new QLabel("Notifications", this);
  title->setFont(style::uiFont(11, true));
  auto* dnd = new QPushButton(this);
  dnd->setObjectName("ncDnd");
  dnd->setCheckable(true);
  auto* clearAll = new QPushButton("Clear all", this);
  clearAll->setObjectName("ncClearAll");
  head->addWidget(title);
  head->addStretch(1);
  head->addWidget(dnd);
  head->addWidget(clearAll);
  col->addLayout(head);

  auto* area = new QScrollArea(this);
  area->setWidgetResizable(true);
  area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  area->viewport()->setAutoFillBackground(false);
  host_ = new QWidget();
  list_ = new QVBoxLayout(host_);
  list_->setContentsMargins(0, 0, 4, 0);
  list_->setSpacing(4);
  area->setWidget(host_);
  col->addWidget(area, 1);

  auto updateDnd = [this, dnd] {
    const bool on = doNotDisturb();
    QSignalBlocker b(dnd);
    dnd->setChecked(on);
    dnd->setText(on ? "Do not disturb: on" : "Do not disturb: off");
  };
  updateDnd();
  connect(dnd, &QPushButton::clicked, this, [this, updateDnd] {
    ctx_.themes().setSetting("notify.dnd", doNotDisturb() ? "0" : "1");
    updateDnd();
  });
  connect(clearAll, &QPushButton::clicked, this, [this] { model_.clear(); });
  connect(&model_, &NotificationModel::changed, this, [this] {
    if (isVisible()) rebuild();
  });
}

bool NotificationCenter::doNotDisturb() const { return ctx_.themes().config().getString("notify.dnd") == "1"; }

void NotificationCenter::rebuild() {
  while (QLayoutItem* it = list_->takeAt(0)) {
    if (QWidget* w = it->widget()) {
      w->hide();
      w->deleteLater();
    }
    delete it;
  }
  const bool twelve = ctx_.themes().config().getString("clock.format") == "12";
  const QDateTime now = QDateTime::currentDateTime();
  if (model_.items().isEmpty()) {
    auto* l = new QLabel("No new notifications", host_);
    l->setObjectName("muted");
    l->setContentsMargins(0, 12, 0, 0);
    list_->addWidget(l);
  }
  for (const QString& app : model_.apps()) {
    auto* gh = new QHBoxLayout();
    auto* gl = new QLabel(app, host_);
    gl->setObjectName("muted");
    auto* gc = new QPushButton("Clear", host_);
    gc->setObjectName("ncClearGroup:" + app);
    connect(gc, &QPushButton::clicked, this, [this, app] { model_.clearApp(app); });
    gh->addWidget(gl);
    gh->addStretch(1);
    gh->addWidget(gc);
    list_->addLayout(gh);
    for (const auto& n : model_.items()) {
      if (n.app != app) continue;
      auto* card = new QWidget(host_);
      card->setObjectName("ncCard");
      card->setStyleSheet(style::themed("QWidget#ncCard{background:#1B2A4A;border-radius:8px;}"));
      auto* cl = new QHBoxLayout(card);
      cl->setContentsMargins(10, 8, 6, 8);
      auto* text = new QVBoxLayout();
      text->setSpacing(1);
      auto* t = new QLabel(n.title, card);
      t->setFont(style::uiFont(9, true));
      t->setWordWrap(true);
      auto* b = new QLabel(n.body, card);
      b->setWordWrap(true);
      auto* ts = new QLabel(NotificationModel::timeText(n.time, now, twelve), card);
      ts->setObjectName("muted");
      ts->setFont(style::uiFont(8));
      text->addWidget(t);
      if (!n.body.isEmpty()) text->addWidget(b);
      text->addWidget(ts);
      auto* x = new QPushButton("x", card);
      x->setObjectName("ncDismiss");
      x->setFixedSize(26, 26);
      x->setToolTip("Dismiss");
      x->setStyleSheet("text-align:center;padding:0;");
      const qint64 id = n.id;
      connect(x, &QPushButton::clicked, this, [this, id] { model_.remove(id); });
      cl->addLayout(text, 1);
      cl->addWidget(x, 0, Qt::AlignTop);
      list_->addWidget(card);
    }
  }
  list_->addStretch(1);
}

void NotificationCenter::openMenu(const QRect& anchor, bool below, int barThickness) {
  setStyleSheet(style::flyoutStyleSheet());
  rebuild();
  setFixedHeight(qMax(260, qMin(560, parentWidget()->height() - barThickness - 24)));
  openNear(anchor, 1, below);
}

}  // namespace screw::shell
