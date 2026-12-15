#pragma once
// Registers SCREW Media Player as the user's default music/video handler by editing ~/.config/mimeapps.list directly.
#include <QString>
#include <QStringList>

namespace screw::media_ui {

const QStringList& handledMimeTypes();
/// Path of the user's mimeapps.list ($XDG_CONFIG_HOME/mimeapps.list).
QString userMimeAppsFile();
/// Desktop entry currently chosen for `mime` (user file first, then the system defaults), empty if none.
QString currentDefault(const QString& mime, const QString& systemFile = "/etc/xdg/mimeapps.list");
bool isDefaultPlayer(const QString& desktopId = "screw-media.desktop");
/// Writes [Default Applications] entries for every handled type. Other content of the file is preserved. Returns false + error on failure.
bool makeDefaultPlayer(const QString& desktopId, QString* error);

}  // namespace screw::media_ui
