#pragma once

#include <QString>
#include <QStringList>
#include <vector>

#include <vector>

#include "flyout.h"
#include "search_engine.h"

class QAbstractButton;
class QScrollArea;
class QLineEdit;
class QStackedWidget;
class QVBoxLayout;
class QGridLayout;
class QWidget;

namespace screw::shell {

class ShellContext;

/// The Start menu: search box, pinned applications, an All apps list, the user profile and Settings/Power buttons.
/// It is a lightweight child panel (see Flyout). It lists the built-in applications and the applications installed in
/// ScrewAppFS; every entry opens through the shell's normal application launcher.
class StartMenu : public Flyout {
  Q_OBJECT
 public:
  struct Entry {
    QString id;
    QString name;
    QString glyph;
    QString logo;  ///< Icon key for the bundled artwork; empty = use the id.
  };

  StartMenu(ShellContext& context, QWidget* shell);

  /// Rebuilds the entry list and pinned grid, resets to the home page and shows the menu above the Start button.
  void openMenu(const QRect& startRect, bool below = false, int barThickness = 48);

  // Introspection for tests.
  QString page() const;  ///< "home", "all" or "search".
  QStringList pinnedIds() const;
  QStringList allAppIds() const;     ///< Alphabetical, as listed on the All apps page.
  QStringList resultIds() const;     ///< Ids of the current search results, in display order.
  QStringList resultCategories() const;
  int selectedIndex() const noexcept { return selected_; }
  void moveSelection(int delta);     ///< Up/Down arrows in the search box.
  void activateSelected();           ///< Enter in the search box.
  QString userDisplayName() const { return userName_; }
  bool powerPanelVisible() const;
  QLineEdit* searchField() const noexcept { return search_; }
  void showAllApps();
  void showHome();
  void launch(const QString& appId);
  void pinToStart(const QString& appId, bool pin);
  void pinToTaskbar(const QString& appId, bool pin);

 signals:
  void appRequested(const QString& appId);
  void powerRequested(const QString& action);  ///< "exit", "restart" or "shutdown".
  void commandRequested(const QString& commandId);  ///< A fixed command such as "cmd:darkmode".
  void pathRequested(const QString& path, bool isDir);  ///< A file or folder search result.

 protected:
  bool eventFilter(QObject* watched, QEvent* e) override;

 private:
  void sortResults();
  void renderResults();
  void activate(const SearchResult& r);
  void loadEntries();
  void rebuildPinned();
  void rebuildRecommended();
  void restyle();
  void rebuildAll();
  void search(const QString& text);
  void entryContextMenu(const QString& appId, const QPoint& globalPos);
  void togglePower();
  const Entry* entryFor(const QString& id) const;

  ShellContext& ctx_;
  std::vector<Entry> entries_;  ///< Sorted by name.
  QLineEdit* search_;
  QStackedWidget* pages_;
  QWidget* pinnedHost_;
  QWidget* recHeader_ = nullptr;
  QWidget* recHost_ = nullptr;
  QGridLayout* pinnedGrid_;
  QWidget* allHost_;
  QVBoxLayout* allCol_;
  QWidget* resultsHost_;
  QVBoxLayout* resultsCol_;
  QWidget* powerPanel_;
  std::vector<SearchResult> results_;
  std::vector<QAbstractButton*> rows_;
  int selected_ = 0;
  FileSearch* files_ = nullptr;
  QScrollArea* resultsScroll_ = nullptr;
  QString userName_;
};

}  // namespace screw::shell
