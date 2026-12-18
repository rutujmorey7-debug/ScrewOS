#pragma once

#include <QSize>
#include <QString>
#include <QWidget>

#include <functional>
#include <vector>

namespace screw::shell {

class ShellContext;

/// Optional interface for an app's content widget: lets the app refuse to be closed (e.g. unsaved
/// changes) and ask the user first. Return false to keep the window open.
class ClosableApp {
 public:
  virtual ~ClosableApp() = default;
  virtual bool canClose() = 0;
};

/// A built-in application the shell can open in a window.
struct AppDescriptor {
  QString id;      ///< e.g. "org.screwos.finder".
  QString name;    ///< Shown in the dock, title bar and top bar.
  QString glyph;   ///< One or two characters drawn on the dock tile (no icon theme is shipped yet).
  QSize defaultSize{860, 560};
  QSize minimumSize{360, 240};
  bool resizable = true;
  bool singleInstance = false;  ///< Opening again focuses the existing window.
  bool pinnedByDefault = true;
  std::function<QWidget*(ShellContext&)> create;
};

class AppRegistry {
 public:
  void add(AppDescriptor app) { apps_.push_back(std::move(app)); }
  const std::vector<AppDescriptor>& all() const noexcept { return apps_; }
  const AppDescriptor* find(const QString& id) const {
    for (const auto& a : apps_) {
      if (a.id == id) return &a;
    }
    return nullptr;
  }

 private:
  std::vector<AppDescriptor> apps_;
};

}  // namespace screw::shell
