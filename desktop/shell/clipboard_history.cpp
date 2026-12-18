#include "clipboard_history.h"

#include <QClipboard>
#include <QMimeData>

namespace screw::shell {

bool ClipboardHistory::looksSensitive(const QString& text) {
  const QString t = text.trimmed();
  if (t.size() < 12 || t.size() > 128 || t.contains(QChar(' ')) || t.contains(QChar('\n'))) return false;
  bool lower = false, upper = false, digit = false, symbol = false;
  for (const QChar c : t) {
    if (c.isLower()) lower = true;
    else if (c.isUpper()) upper = true;
    else if (c.isDigit()) digit = true;
    else if (!c.isLetter()) symbol = true;
  }
  // A URL or a path is not a secret; a long mixed token usually is.
  if (t.contains("://") || t.startsWith('/') || t.startsWith('~')) return false;
  return lower && upper && digit && symbol;
}

QString ClipboardHistory::preview(const QString& text, int maxChars) {
  QString s = text.simplified();
  if (s.size() > maxChars) s = s.left(maxChars - 1) + QChar(0x2026);
  return s;
}

void ClipboardHistory::attach(QClipboard* clipboard) {
  clipboard_ = clipboard;
  connect(clipboard, &QClipboard::dataChanged, this, [this] {
    if (!enabled_ || clipboard_ == nullptr) return;
    const QMimeData* md = clipboard_->mimeData();
    if (md == nullptr || !md->hasText()) return;
    if (md->hasFormat("x-kde-passwordManagerHint") && md->data("x-kde-passwordManagerHint") == "secret") return;
    add(md->text());
  });
}

void ClipboardHistory::setEnabled(bool on) {
  enabled_ = on;
  emit changed();
}

void ClipboardHistory::setMaxEntries(int n) {
  max_ = qBound(1, n, 100);
  while (entries_.size() > max_) entries_.removeLast();
  emit changed();
}

bool ClipboardHistory::add(const QString& text) {
  if (!enabled_ || text.trimmed().isEmpty() || text.size() > 20000 || looksSensitive(text)) return false;
  for (int i = 0; i < entries_.size(); ++i) {
    if (entries_[i].text == text) {  // duplicate: move to the top with a fresh time
      entries_.removeAt(i);
      break;
    }
  }
  entries_.prepend({text, QDateTime::currentDateTime()});
  while (entries_.size() > max_) entries_.removeLast();
  emit changed();
  return true;
}

QList<int> ClipboardHistory::search(const QString& query) const {
  QList<int> out;
  const QString q = query.trimmed();
  for (int i = 0; i < entries_.size(); ++i) {
    if (q.isEmpty() || entries_[i].text.contains(q, Qt::CaseInsensitive)) out << i;
  }
  return out;
}

void ClipboardHistory::remove(int index) {
  if (index < 0 || index >= entries_.size()) return;
  entries_.removeAt(index);
  emit changed();
}

void ClipboardHistory::clear() {
  if (entries_.isEmpty()) return;
  entries_.clear();
  emit changed();
}

bool ClipboardHistory::copyAgain(int index) {
  if (index < 0 || index >= entries_.size() || clipboard_ == nullptr) return false;
  const QString text = entries_[index].text;
  clipboard_->setText(text);  // dataChanged moves it to the top
  add(text);
  return true;
}

}  // namespace screw::shell
