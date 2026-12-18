#pragma once

#include <QString>
#include <atomic>

#include "item_model.h"

namespace screw::explorer_app {

struct LoadResult {
  QVector<Item> items;
  QVector<Col> columns;
  bool foldersFirst = true;
  Group defaultGroup = Group::None;
  QString error;         ///< Location could not be read: shown instead of the list.
  QString note;          ///< Non-fatal: "Showing the first 200000 items", ...
  QString emptyTitle, emptyHint;  ///< Text for an empty location.
  qint64 freeBytes = -1, totalBytes = -1;  ///< Folder's volume, for the status bar.
};

/// Reads one location. Blocking: call it from a worker thread. `cancel` (optional) stops long searches early.
LoadResult loadLocation(const Location& loc, bool showHidden, const std::atomic<bool>* cancel = nullptr);

/// Item for one real file system entry (lstat, symlinks resolved for "enterable").
Item itemForPath(const QString& path);
QString typeText(const QString& name, bool isDir, const QString& ext);

}  // namespace screw::explorer_app
