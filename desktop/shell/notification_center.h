#pragma once

#include "flyout.h"

class QVBoxLayout;
class QWidget;

namespace screw::shell {

class NotificationModel;
class ShellContext;

/// The notification center panel: notifications grouped by source with timestamps, dismiss one / clear a group / clear
/// all, and the Do-not-disturb switch. Reads from the NotificationModel and updates live while open.
class NotificationCenter : public Flyout {
  Q_OBJECT
 public:
  NotificationCenter(NotificationModel& model, ShellContext& ctx, QWidget* shell);
  void openMenu(const QRect& anchor, bool below = false, int barThickness = 48);
  bool doNotDisturb() const;

 private:
  void rebuild();
  NotificationModel& model_;
  ShellContext& ctx_;
  QWidget* host_;
  QVBoxLayout* list_;
};

}  // namespace screw::shell
