#include "play_queue.h"

#include <algorithm>
#include <random>

namespace screw::media {

void PlayQueue::reshuffle() {
  order_.clear();
  for (int i = 0; i < size(); ++i)
    if (i != cur_) order_.push_back(i);
  static std::mt19937 rng{std::random_device{}()};
  std::shuffle(order_.begin(), order_.end(), rng);
}

void PlayQueue::setItems(const QStringList& paths, int start) {
  items_ = paths;
  cur_ = start >= 0 && start < size() ? start : -1;
  history_.clear();
  if (shuffle_) reshuffle();
}

void PlayQueue::append(const QStringList& paths) {
  const int before = size();
  items_ += paths;
  if (shuffle_)
    for (int i = before; i < size(); ++i) order_.insert(order_.isEmpty() ? 0 : static_cast<int>(std::rand() % (order_.size() + 1)), i);
}

void PlayQueue::insertNext(const QStringList& paths) {
  const int at = cur_ + 1;
  for (int i = 0; i < paths.size(); ++i) items_.insert(at + i, paths[i]);
  for (int& o : order_)
    if (o >= at) o += static_cast<int>(paths.size());
  for (int& h : history_)
    if (h >= at) h += static_cast<int>(paths.size());
  if (shuffle_)
    for (int i = 0; i < paths.size(); ++i) order_.prepend(at + (static_cast<int>(paths.size()) - 1 - i));  // plays next, in order
}

void PlayQueue::removeAt(int index) {
  if (index < 0 || index >= size()) return;
  items_.removeAt(index);
  if (index < cur_) --cur_;
  else if (index == cur_) cur_ = -1;  // the playing entry was removed: nothing is current (playback continues until it ends)
  order_.removeAll(index);
  history_.removeAll(index);
  for (int& o : order_)
    if (o > index) --o;
  for (int& h : history_)
    if (h > index) --h;
}

void PlayQueue::move(int from, int to) {
  if (from < 0 || from >= size() || to < 0 || to >= size() || from == to) return;
  const QString cur = currentPath();
  const int curBefore = cur_;
  items_.move(from, to);
  if (curBefore == from) cur_ = to;
  else if (from < curBefore && to >= curBefore) --cur_;
  else if (from > curBefore && to <= curBefore) ++cur_;
  auto fix = [&](int& v) {
    if (v == from) v = to;
    else if (from < to && v > from && v <= to) --v;
    else if (from > to && v >= to && v < from) ++v;
  };
  for (int& o : order_) fix(o);
  for (int& h : history_) fix(h);
}

void PlayQueue::clear() {
  items_.clear();
  order_.clear();
  history_.clear();
  cur_ = -1;
}

bool PlayQueue::setCurrent(int index) {
  if (index < 0 || index >= size()) return false;
  if (cur_ >= 0 && cur_ != index) history_.push_back(cur_);
  if (history_.size() > 500) history_.removeFirst();
  cur_ = index;
  order_.removeAll(index);
  return true;
}

void PlayQueue::setShuffle(bool on) {
  shuffle_ = on;
  if (on) reshuffle();
  else order_.clear();
}

int PlayQueue::nextIndex(bool auto_) const {
  if (size() == 0) return -1;
  if (auto_ && repeat_ == Repeat::One && cur_ >= 0) return cur_;
  if (shuffle_) {
    if (!order_.isEmpty()) return order_.first();
    return repeat_ == Repeat::All ? (size() == 1 ? 0 : -2) : -1;  // -2: needs a reshuffle (done in advance())
  }
  if (cur_ < 0) return 0;
  if (cur_ + 1 < size()) return cur_ + 1;
  return repeat_ == Repeat::All ? 0 : -1;
}

int PlayQueue::advance(bool auto_) {
  int n = nextIndex(auto_);
  if (n == -2) {
    reshuffle();
    n = order_.isEmpty() ? 0 : order_.first();
  }
  if (n < 0) return -1;
  setCurrent(n);
  return n;
}

int PlayQueue::previousIndex() const {
  if (shuffle_) return history_.isEmpty() ? -1 : history_.last();
  if (cur_ > 0) return cur_ - 1;
  if (cur_ == 0 && repeat_ == Repeat::All) return size() - 1;
  return -1;
}

int PlayQueue::retreat() {
  const int p = previousIndex();
  if (p < 0) return -1;
  if (shuffle_) {
    history_.removeLast();
    if (cur_ >= 0) order_.prepend(cur_);
    cur_ = p;
    order_.removeAll(p);
  } else {
    cur_ = p;
  }
  return p;
}

}  // namespace screw::media
