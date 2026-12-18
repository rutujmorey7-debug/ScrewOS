#pragma once
#include <QStringList>
#include <QVector>

namespace screw::media {

enum class Repeat { Off, All, One };

/// The playback queue: ordered list, current entry, shuffle and repeat. Pure logic (no playback), so it can be tested directly.
class PlayQueue {
 public:
  const QStringList& items() const { return items_; }
  int size() const { return static_cast<int>(items_.size()); }
  int current() const { return cur_; }
  QString currentPath() const { return cur_ >= 0 && cur_ < size() ? items_[cur_] : QString(); }

  /// Replaces the queue and makes `start` the current entry (-1 = nothing current).
  void setItems(const QStringList& paths, int start);
  void append(const QStringList& paths);
  /// Inserts directly after the current entry ("Play next").
  void insertNext(const QStringList& paths);
  void removeAt(int index);
  void move(int from, int to);
  void clear();
  bool setCurrent(int index);

  void setShuffle(bool on);
  bool shuffle() const { return shuffle_; }
  void setRepeat(Repeat r) { repeat_ = r; }
  Repeat repeat() const { return repeat_; }

  /// Entry that follows the current one given shuffle/repeat; -1 when the queue ends (Repeat::Off). `auto_` is true when the
  /// previous entry finished by itself (Repeat::One then replays it); manual "Next" skips to the next entry instead.
  int nextIndex(bool auto_) const;
  /// Previous entry; -1 when at the start and not repeating.
  int previousIndex() const;
  /// Advances to nextIndex(); returns the new current index or -1 (queue unchanged at the end).
  int advance(bool auto_);
  int retreat();

 private:
  QStringList items_;
  int cur_ = -1;
  bool shuffle_ = false;
  Repeat repeat_ = Repeat::Off;
  QVector<int> order_;   ///< play order when shuffled (a permutation of item indices)
  QVector<int> history_; ///< shuffled entries already played, for "Previous"
  void reshuffle();
};

}  // namespace screw::media
