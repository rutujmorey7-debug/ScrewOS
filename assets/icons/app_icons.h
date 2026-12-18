#pragma once

#include <QIcon>
#include <QPixmap>
#include <QString>
#include <QStringList>

namespace screw::appicons {

/// Normalises an application id, desktop-entry Icon= value or short name ("org.screwos.explorer", "screw-explorer",
/// "explorer", "kryoffice-writer", "wine") to a bundled logo name, or "" when SCREW OS ships no logo for it.
QString resolve(const QString& key);

/// True when a bundled logo exists for the key.
bool has(const QString& key);

/// Sharp logo for a device-independent size and pixel ratio (null pixmap when unknown, so callers may draw a fallback).
QPixmap pixmap(const QString& key, int logicalSize, qreal dpr = 1.0);

/// Multi-size icon (16..256) for widgets that take a QIcon (null icon when unknown).
QIcon icon(const QString& key);

/// Every bundled logo name (used by the audit test).
QStringList allNames();

/// The logo for a file-system search result category: "folder", "file", "setting", "command".
QString categoryLogo(const QString& category);

}  // namespace screw::appicons
