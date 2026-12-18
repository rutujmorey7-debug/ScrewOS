#include <QDateTime>

#include "notification_model.h"
#include "test_framework.h"

using screw::shell::NotificationModel;

SCREW_TEST(add_remove_clear_and_group) {
  NotificationModel m;
  int changes = 0;
  QObject::connect(&m, &NotificationModel::changed, [&] { ++changes; });
  const auto a = m.add("Files", "Copied", "3 files");
  m.add("AI", "Done", "task finished");
  m.add("Files", "Deleted", "1 file");
  CHECK_EQ(m.count(), 3);
  CHECK_EQ(changes, 3);
  CHECK(m.items().first().title == "Deleted");  // newest first
  CHECK(m.apps() == QStringList({"Files", "AI"}));
  CHECK(m.remove(a));
  CHECK(!m.remove(a));
  m.clearApp("Files");
  CHECK_EQ(m.count(), 1);
  CHECK(m.items().first().app == "AI");
  m.clear();
  CHECK_EQ(m.count(), 0);
  const int before = changes;
  m.clear();  // already empty: no signal
  CHECK_EQ(changes, before);
}

SCREW_TEST(keeps_only_the_newest_fifty) {
  NotificationModel m;
  for (int i = 0; i < 60; ++i) m.add("A", QString::number(i), "");
  CHECK_EQ(m.count(), 50);
  CHECK(m.items().first().title == "59");
  CHECK(m.items().last().title == "10");
}

SCREW_TEST(empty_app_name_gets_default) {
  NotificationModel m;
  m.add("", "t", "b");
  CHECK(m.items().first().app == "SCREW OS");
}

SCREW_TEST(time_text) {
  const QDateTime now(QDate(2026, 12, 4), QTime(15, 30, 0));
  CHECK(NotificationModel::timeText(now.addSecs(-20), now, false) == "now");
  CHECK(NotificationModel::timeText(now.addSecs(-5 * 60), now, false) == "5 min ago");
  CHECK(NotificationModel::timeText(QDateTime(QDate(2026, 12, 4), QTime(9, 5)), now, false) == "09:05");
  CHECK(NotificationModel::timeText(QDateTime(QDate(2026, 12, 4), QTime(9, 5)), now, true) == "9:05 AM");
  CHECK(NotificationModel::timeText(QDateTime(QDate(2026, 12, 2), QTime(14, 32)), now, false) == "Wed 14:32");
  CHECK(NotificationModel::timeText(QDateTime(QDate(2026, 11, 20), QTime(8, 0)), now, false) == "20 Nov");
}
