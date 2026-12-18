#include "app_grid.h"

#include <QApplication>
#include <QClipboard>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>

#include "screw/packaging/manifest.h"

namespace screw::store_ui {

void AppModel::setItems(const QJsonArray& a) {
  beginResetModel();
  items_ = a;
  endResetModel();
}

QString AppModel::state(const QJsonObject& o) const {
  const QString id = o["app_id"].toString(), av = o["availability"].toString();
  if (av == "system") return "Part of SCREW OS";
  if (av == "unavailable") return "Not available yet";
  const QString v = ctx_.installer ? ctx_.installer->installedVersion(id) : QString();
  if (!v.isEmpty()) {
    const QString latest = o["version"].toString();
    if (!latest.isEmpty() && packaging::compareVersions(latest.toStdString(), v.toStdString()) > 0) return "Update available";
    return "Installed";
  }
  return {};
}

QVariant AppModel::data(const QModelIndex& i, int role) const {
  if (!i.isValid() || i.row() >= items_.size()) return {};
  const QJsonObject o = items_.at(i.row()).toObject();
  if (role == Qt::DisplayRole) return o["name"].toString();
  if (role == Qt::ToolTipRole) return o["summary"].toString();
  return {};
}

static void drawStar(QPainter* p, QPointF c, qreal r, const QColor& col) {
  QPolygonF poly;
  for (int k = 0; k < 10; ++k) {
    const qreal a = -M_PI / 2 + k * M_PI / 5, rr = k % 2 == 0 ? r : r * 0.45;
    poly << QPointF(c.x() + rr * std::cos(a), c.y() + rr * std::sin(a));
  }
  p->setBrush(col);
  p->setPen(Qt::NoPen);
  p->drawPolygon(poly);
}

void CardDelegate::paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const {
  const QJsonObject a = model_->at(i.row());
  p->save();
  p->setRenderHint(QPainter::Antialiasing);
  const QRectF r = QRectF(o.rect).adjusted(5, 5, -5, -5);
  const bool hot = o.state & QStyle::State_MouseOver, sel = o.state & QStyle::State_Selected;
  p->setPen(QPen(sel ? QColor("#2563eb") : (dark ? QColor("#3a3c42") : QColor("#e1e4e8")), sel ? 1.6 : 1));
  p->setBrush(hot || sel ? (dark ? QColor("#34363c") : QColor("#f5f8ff")) : (dark ? QColor("#2b2c30") : QColor("#ffffff")));
  p->drawRoundedRect(r, 12, 12);
  const QRect ir(static_cast<int>(r.left()) + 12, static_cast<int>(r.top()) + 12, 56, 56);
  const QPixmap px = appIconPixmap(model_->ctx(), a["app_id"].toString(), a["icon"].toString(), 56, qApp->devicePixelRatio(), [this] {
    if (auto* v = qobject_cast<QWidget*>(parent())) v->update();
  });
  p->drawPixmap(ir.topLeft(), px);
  const QColor fg = dark ? QColor("#f1f3f4") : QColor("#1f2328"), sub = dark ? QColor("#a0a4ab") : QColor("#5f6670");
  QFont f = o.font;
  f.setBold(true);
  f.setPixelSize(14);
  p->setFont(f);
  p->setPen(fg);
  const QRect tr(ir.right() + 12, ir.top() - 2, static_cast<int>(r.right()) - ir.right() - 22, 20);
  p->drawText(tr, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(f).elidedText(a["name"].toString(), Qt::ElideRight, tr.width()));
  f.setBold(false);
  f.setPixelSize(12);
  p->setFont(f);
  p->setPen(sub);
  p->drawText(tr.translated(0, 20), Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(f).elidedText(a["developer"].toString(), Qt::ElideRight, tr.width()));
  const QJsonObject rt = a["rating"].toObject();
  const qreal avg = rt["average"].toDouble(-1);
  if (avg > 0) {
    for (int s = 0; s < 5; ++s) drawStar(p, QPointF(tr.left() + 6 + s * 13, tr.top() + 51), 5.2, s < qRound(avg) ? QColor("#f59e0b") : (dark ? QColor("#4a4d55") : QColor("#d4d7dc")));
    p->setPen(sub);
    p->drawText(QRect(tr.left() + 70, tr.top() + 42, 70, 18), Qt::AlignVCenter, QString::number(avg, 'f', 1));
  } else {
    p->setPen(sub);
    p->drawText(QRect(tr.left(), tr.top() + 42, tr.width(), 18), Qt::AlignVCenter, "No ratings yet");
  }
  const QString st = model_->state(a);
  QString line = a["category"].toString();
  if (a["size_bytes"].isDouble()) line += (line.isEmpty() ? "" : "  -  ") + humanSize(static_cast<qint64>(a["size_bytes"].toDouble()));
  p->setPen(sub);
  QFont pf = f;
  pf.setBold(true);
  pf.setPixelSize(11);
  const int pillW = st.isEmpty() ? 0 : QFontMetrics(pf).horizontalAdvance(st) + 14;
  p->drawText(QRect(static_cast<int>(r.left()) + 12, static_cast<int>(r.bottom()) - 26, static_cast<int>(r.width()) - 24 - (pillW ? pillW + 8 : 0), 18), Qt::AlignVCenter,
              QFontMetrics(f).elidedText(line, Qt::ElideRight, static_cast<int>(r.width()) - 24 - (pillW ? pillW + 8 : 0)));
  if (!st.isEmpty()) {
    const QColor c = st == "Update available" ? QColor("#d97706") : st == "Installed" ? QColor("#16a34a") : QColor("#6b7280");
    f.setBold(true);
    f.setPixelSize(11);
    p->setFont(f);
    const int tw = QFontMetrics(f).horizontalAdvance(st) + 14;
    const QRectF pill(r.right() - tw - 10, r.bottom() - 27, tw, 18);
    p->setPen(Qt::NoPen);
    p->setBrush(QColor(c.red(), c.green(), c.blue(), 38));
    p->drawRoundedRect(pill, 9, 9);
    p->setPen(c);
    p->drawText(pill, Qt::AlignCenter, st);
  }
  p->restore();
}

AppGrid::AppGrid(Ctx& c, QWidget* parent) : QListView(parent), ctx_(c) {
  setObjectName("grid");
  model_ = new AppModel(c, this);
  setModel(model_);
  auto* d = new CardDelegate(model_, this);
  setItemDelegate(d);
  setViewMode(QListView::IconMode);
  setResizeMode(QListView::Adjust);
  setMovement(QListView::Static);
  setUniformItemSizes(true);
  setSpacing(2);
  setMouseTracking(true);
  setEditTriggers(NoEditTriggers);
  setSelectionMode(SingleSelection);
  setVerticalScrollMode(ScrollPerPixel);
  setContextMenuPolicy(Qt::CustomContextMenu);
  setFrameShape(QFrame::NoFrame);
  setAccessibleName("Applications");
  connect(this, &QListView::activated, this, [this](const QModelIndex& i) { ctx_.openApp(model_->at(i.row())["app_id"].toString()); });
  connect(this, &QListView::clicked, this, [this](const QModelIndex& i) { ctx_.openApp(model_->at(i.row())["app_id"].toString()); });
  connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint& pt) {
    const QModelIndex i = indexAt(pt);
    if (!i.isValid()) return;
    const QJsonObject a = model_->at(i.row());
    QMenu m(this);
    m.addAction("View details", [this, a] { ctx_.openApp(a["app_id"].toString()); });
    if (a["installable"].toBool() && model_->state(a).isEmpty()) m.addAction("Install", [this, a] { ctx_.downloads->enqueue(a["app_id"].toString(), a["name"].toString(), false); ctx_.navigate("downloads"); });
    m.addAction("Copy application id", [a] { QApplication::clipboard()->setText(a["app_id"].toString()); });
    m.exec(viewport()->mapToGlobal(pt));
  });
}

void AppGrid::setItems(const QJsonArray& a) {
  static_cast<CardDelegate*>(itemDelegate())->dark = ctx_.dark;
  model_->setItems(a);
  if (fit_) fitHeight();
}

void AppGrid::fitHeight() {
  fit_ = true;
  const int perRow = std::max(1, (viewport()->width() - 4) / 234);
  const int rows = (model_->rowCount() + perRow - 1) / perRow;
  setFixedHeight(std::max(1, rows) * 116 + 8);
  setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

void AppGrid::resizeEvent(QResizeEvent* e) {
  QListView::resizeEvent(e);
  if (fit_) fitHeight();
}

}  // namespace screw::store_ui
