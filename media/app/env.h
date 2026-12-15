#pragma once
// What every page of the media player shares. Owned by MediaWindow.
#include <QWidget>

#include <functional>

#include "library.h"
#include "media_common.h"
#include "player.h"

namespace screw::media_ui {

struct Env {
  media::Library* lib = nullptr;
  Player* player = nullptr;
  Thumbnailer* thumbs = nullptr;
  bool dark = false;
  std::function<void(const QString&, bool)> toast;       ///< message, isError
  std::function<void()> addFiles;                         ///< open a file dialog and add to the library
  std::function<void()> addFolder;
  std::function<void()> openFiles;                        ///< "Open file(s)" dialog: play without adding
  std::function<void(const QString&)> showPage;           ///< home|music|videos|playlists|settings|now
  QColor icon() const { return dark ? QColor("#e6e8ec") : QColor("#3a3f47"); }
};

class Page : public QWidget {
  Q_OBJECT
 public:
  Page(Env& e, QWidget* parent = nullptr) : QWidget(parent), env(e) {}
  virtual void refresh() {}
  virtual void onShown() { refresh(); }
 protected:
  Env& env;
};

/// Right-click menu for media entries (shared by Home, Music, Videos, Playlists). `extra` actions are added at the top.
void showItemMenu(Env& env, QWidget* parent, const QPoint& globalPos, const QStringList& paths, const QList<QAction*>& extra = {});

}  // namespace screw::media_ui
