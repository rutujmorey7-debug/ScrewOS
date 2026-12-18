#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>

#include "clipboard_history.h"
#include "test_framework.h"

using screw::shell::ClipboardHistory;

SCREW_TEST(records_dedups_and_limits) {
  ClipboardHistory h;
  CHECK(h.add("one"));
  CHECK(h.add("two"));
  CHECK(h.add("one"));  // duplicate moves to the top
  CHECK_EQ(h.entries().size(), 2);
  CHECK(h.entries().first().text == "one");
  CHECK(!h.add("   "));
  CHECK(!h.add(QString(20001, 'x')));
  h.setMaxEntries(3);
  for (int i = 0; i < 10; ++i) h.add(QString("item %1").arg(i));
  CHECK_EQ(h.entries().size(), 3);
  CHECK(h.entries().first().text == "item 9");
  h.setMaxEntries(1);
  CHECK_EQ(h.entries().size(), 1);
  h.setMaxEntries(5000);
  CHECK_EQ(h.maxEntries(), 100);
}

SCREW_TEST(search_clear_remove_disable) {
  ClipboardHistory h;
  h.add("Meeting at noon");
  h.add("grocery list");
  h.add("meeting notes");
  CHECK_EQ(h.search("MEETING").size(), 2);
  CHECK_EQ(h.search("").size(), 3);
  h.remove(0);
  CHECK_EQ(h.entries().size(), 2);
  h.setEnabled(false);
  CHECK(!h.add("ignored while disabled"));
  CHECK_EQ(h.entries().size(), 2);  // disabling does not delete; clear does
  h.setEnabled(true);
  h.clear();
  CHECK(h.entries().isEmpty());
}

SCREW_TEST(sensitive_text_is_not_kept) {
  CHECK(ClipboardHistory::looksSensitive("Tr0ub4dor&3xYz!"));
  CHECK(ClipboardHistory::looksSensitive("aB3$kLm9#Qw2Zx"));
  CHECK(!ClipboardHistory::looksSensitive("hello world this is normal text 123!"));
  CHECK(!ClipboardHistory::looksSensitive("https://example.com/Path?x=1&Y=2"));
  CHECK(!ClipboardHistory::looksSensitive("/home/user/Documents/Report-2026.txt"));
  CHECK(!ClipboardHistory::looksSensitive("short1A!"));
  ClipboardHistory h;
  CHECK(!h.add("Tr0ub4dor&3xYz!"));
  CHECK(h.entries().isEmpty());
}

SCREW_TEST(preview_is_one_short_line) {
  const QString p = ClipboardHistory::preview("line one\n   line two\t" + QString(200, 'x'), 20);
  CHECK(!p.contains('\n'));
  CHECK(p.size() <= 20);
}

SCREW_TEST(system_clipboard_is_recorded_unless_marked_secret) {
  static int argc = 1;
  static char name[] = "test_clipboard_history";
  static char* argv[] = {name, nullptr};
  qputenv("QT_QPA_PLATFORM", "offscreen");
  static QGuiApplication* app = new QGuiApplication(argc, argv);
  (void)app;
  ClipboardHistory h;
  h.attach(QGuiApplication::clipboard());
  QGuiApplication::clipboard()->setText("copied from a test");
  QCoreApplication::processEvents();
  CHECK(!h.entries().isEmpty() && h.entries().first().text == "copied from a test");
  auto* md = new QMimeData;
  md->setText("secret from a password manager");
  md->setData("x-kde-passwordManagerHint", "secret");
  QGuiApplication::clipboard()->setMimeData(md);
  QCoreApplication::processEvents();
  for (const auto& e : h.entries()) CHECK(e.text != "secret from a password manager");
  CHECK(h.copyAgain(0));
  QCoreApplication::processEvents();
  CHECK(QGuiApplication::clipboard()->text() == "copied from a test");
}
