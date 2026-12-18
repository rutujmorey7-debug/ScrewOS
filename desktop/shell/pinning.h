#pragma once

#include <QString>
#include <QStringList>

#include "app_registry.h"
#include "shell_context.h"
#include "theme_manager.h"

namespace screw::shell {

/// The applications pinned to the taskbar ("dock.pinned") and to the Start menu ("start.pinned").
/// Nothing stored means "use the defaults"; an explicitly empty list is stored as "none".
/// Ids that no longer exist (an uninstalled app) are skipped when reading.
inline QStringList defaultPinned(const AppRegistry& reg, bool forTaskbar) {
  const QStringList taskbar = {"org.screwos.explorer", "org.screwos.ai", "org.screwos.terminal", "org.screwos.settings"};
  const QStringList start = {"org.screwos.explorer", "org.screwos.ai",     "org.screwos.settings",    "org.screwos.terminal",
                             "org.screwos.notepad",  "org.screwos.paint",  "org.screwos.calculator",  "org.screwos.taskmanager"};
  QStringList out;
  for (const QString& id : forTaskbar ? taskbar : start) {
    if (reg.find(id) != nullptr) out << id;
  }
  return out;
}

inline QStringList readPinned(ShellContext& ctx, const char* key) {
  const QString raw = QString::fromStdString(ctx.themes().config().getString(key)).trimmed();
  const bool forTaskbar = QString(key) == "dock.pinned";
  if (raw.isEmpty()) return defaultPinned(ctx.registry(), forTaskbar);
  QStringList out;
  if (raw == "none") return out;
  for (const QString& id : raw.split(',', Qt::SkipEmptyParts)) {
    const QString t = id.trimmed();
    if (ctx.registry().find(t) != nullptr || (ctx.appfs() != nullptr && ctx.appfs()->app_exists(t.toStdString()))) out << t;
  }
  return out;
}

inline bool writePinned(ShellContext& ctx, const char* key, const QStringList& ids) {
  const QString v = ids.isEmpty() ? QString("none") : ids.join(',');
  if (QString(key) == "dock.pinned") return ctx.themes().setDockPinned(v == "none" ? QStringList{"none"} : ids);
  return ctx.themes().setSetting(key, v.toStdString());
}

}  // namespace screw::shell
