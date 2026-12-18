#pragma once

#include <QAbstractItemView>
#include <QObject>
#include <QPersistentModelIndex>
#include <QVariantAnimation>

namespace screw::explorer_app {

/// Duration in ms for a UI animation, 0 when the user switched animations off (Settings > File Explorer) or the desktop's reduced-motion.
int animMs(int ms);
/// The desktop's motion switch (Settings > Motion): when false every Explorer animation snaps.
void setMotionAllowed(bool on);

/// Fades the hover highlight of an item view in and out. Delegates ask alpha(index) (0..1) while painting.
class HoverFader : public QObject {
  Q_OBJECT
 public:
  explicit HoverFader(QAbstractItemView* view);
  qreal alpha(const QModelIndex& idx) const;
  QModelIndex hovered() const { return cur_; }

 protected:
  bool eventFilter(QObject* o, QEvent* e) override;

 private:
  void setHover(const QModelIndex& idx);
  QAbstractItemView* view_;
  QPersistentModelIndex cur_, prev_;
  QVariantAnimation anim_;
};

}  // namespace screw::explorer_app
