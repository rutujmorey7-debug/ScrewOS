#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>

namespace screw::shell {

/// The desktop's notification history: what the bell counts and the notification center lists. In memory only
/// (cleared when the desktop restarts); the newest 50 are kept.
class NotificationModel : public QObject {
  Q_OBJECT
 public:
  struct Item {
    qint64 id = 0;
    QString app;  ///< Source, used for grouping.
    QString title;
    QString body;
    QDateTime time;
  };
  explicit NotificationModel(QObject* parent = nullptr) : QObject(parent) {}

  qint64 add(const QString& app, const QString& title, const QString& body, const QDateTime& when = QDateTime::currentDateTime());
  bool remove(qint64 id);
  void clearApp(const QString& app);
  void clear();
  const QList<Item>& items() const noexcept { return items_; }  ///< Newest first.
  int count() const noexcept { return static_cast<int>(items_.size()); }
  QStringList apps() const;  ///< Distinct sources, ordered by their newest notification.

  /// "now", "5 min ago", "14:32" (today), "Mon 14:32" (this week) or "3 Dec" - relative to `now`.
  static QString timeText(const QDateTime& t, const QDateTime& now, bool twelveHour);

 signals:
  void changed();

 private:
  QList<Item> items_;
  qint64 nextId_ = 1;
};

}  // namespace screw::shell
