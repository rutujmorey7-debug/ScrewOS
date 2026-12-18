#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>

class QClipboard;

namespace screw::shell {

/// Local clipboard history for the taskbar. Text only, kept in memory only (never written to disk, gone when the desktop
/// restarts). Not recorded: empty text, text over 20,000 characters, anything a password manager marks as secret
/// (`x-kde-passwordManagerHint: secret`), and text that looks like a password or key (one long token mixing letters,
/// digits and symbols). Limits and on/off are user settings; `clear()` forgets everything.
/// Note: on Wayland a normal client only sees clipboard changes while it has focus, so copies made in other windows may
/// be missed unless the compositor offers a data-control protocol.
class ClipboardHistory : public QObject {
  Q_OBJECT
 public:
  struct Entry {
    QString text;
    QDateTime time;
  };
  explicit ClipboardHistory(QObject* parent = nullptr) : QObject(parent) {}

  void attach(QClipboard* clipboard);  ///< Starts recording what is copied to this clipboard.
  bool enabled() const noexcept { return enabled_; }
  void setEnabled(bool on);
  int maxEntries() const noexcept { return max_; }
  void setMaxEntries(int n);  ///< 1..100.

  /// Returns false if the text was not recorded (disabled, empty, too long, or looks sensitive).
  bool add(const QString& text);
  const QList<Entry>& entries() const noexcept { return entries_; }  ///< Newest first.
  QList<int> search(const QString& query) const;                     ///< Indexes into entries().
  void remove(int index);
  void clear();
  /// Puts entry `index` back on the system clipboard and moves it to the top.
  bool copyAgain(int index);

  static bool looksSensitive(const QString& text);
  static QString preview(const QString& text, int maxChars = 80);  ///< One line, shortened.

 signals:
  void changed();

 private:
  QClipboard* clipboard_ = nullptr;
  QList<Entry> entries_;
  bool enabled_ = true;
  int max_ = 25;
};

}  // namespace screw::shell
