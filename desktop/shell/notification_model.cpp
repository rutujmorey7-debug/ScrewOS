#include "notification_model.h"

#include <algorithm>

namespace screw::shell {

qint64 NotificationModel::add(const QString& app, const QString& title, const QString& body, const QDateTime& when) {
  Item it;
  it.id = nextId_++;
  it.app = app.isEmpty() ? QString("SCREW OS") : app;
  it.title = title;
  it.body = body;
  it.time = when;
  items_.prepend(it);
  while (items_.size() > 50) items_.removeLast();
  emit changed();
  return it.id;
}

bool NotificationModel::remove(qint64 id) {
  for (int i = 0; i < items_.size(); ++i) {
    if (items_[i].id == id) {
      items_.removeAt(i);
      emit changed();
      return true;
    }
  }
  return false;
}

void NotificationModel::clearApp(const QString& app) {
  const auto before = items_.size();
  items_.erase(std::remove_if(items_.begin(), items_.end(), [&](const Item& i) { return i.app == app; }), items_.end());
  if (items_.size() != before) emit changed();
}

void NotificationModel::clear() {
  if (items_.isEmpty()) return;
  items_.clear();
  emit changed();
}

QStringList NotificationModel::apps() const {
  QStringList out;
  for (const Item& i : items_) {
    if (!out.contains(i.app)) out << i.app;
  }
  return out;
}

QString NotificationModel::timeText(const QDateTime& t, const QDateTime& now, bool twelveHour) {
  const QString fmt = twelveHour ? "h:mm AP" : "HH:mm";
  const qint64 secs = t.secsTo(now);
  if (secs < 60) return "now";
  if (secs < 3600) return QString("%1 min ago").arg(secs / 60);
  if (t.date() == now.date()) return t.toString(fmt);
  if (t.date().daysTo(now.date()) < 7) return t.toString("ddd ") + t.toString(fmt);
  return t.toString("d MMM");
}

}  // namespace screw::shell
