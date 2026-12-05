#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

namespace screw::shell {
class ShellContext;
}

namespace screw::settings {

class SettingsPage;

/// One searchable option inside a page (shown as "Do not disturb  -  System > Notifications").
struct SettingEntry {
  QString title;
  QStringList keywords;
};

/// A Settings page. Only pages that are fully implemented are registered, so the sidebar never lists an empty page.
struct PageInfo {
  QString id;        ///< Stable id, e.g. "system.about".
  QString category;  ///< Sidebar group, e.g. "System".
  QString title;
  QString description;
  QStringList keywords;
  std::vector<SettingEntry> settings;
  std::function<SettingsPage*(shell::ShellContext&)> create;
};

class Catalog {
 public:
  void add(PageInfo page) { pages_.push_back(std::move(page)); }
  const std::vector<PageInfo>& pages() const noexcept { return pages_; }
  QStringList categories() const;  ///< In registration order.
  const PageInfo* find(const QString& id) const;
  std::vector<const PageInfo*> pagesIn(const QString& category) const;

 private:
  std::vector<PageInfo> pages_;
};

struct SearchHit {
  enum class Kind { Category, Page, Setting };
  Kind kind = Kind::Page;
  QString pageId;
  QString title;
  QString subtitle;       ///< "System > Notifications".
  QString settingTitle;   ///< Set for Kind::Setting: the card to highlight on arrival.
  int score = 0;
};

/// Matches categories, pages, individual settings and their keywords. Best matches first, at most `limit`.
QList<SearchHit> searchCatalog(const Catalog& catalog, const QString& query, int limit = 12);

/// Back/forward history over page ids (like a browser).
class NavigationHistory {
 public:
  void visit(const QString& id);  ///< Drops the forward history. Visiting the current page again is ignored.
  bool canBack() const noexcept { return index_ > 0; }
  bool canForward() const noexcept { return index_ + 1 < static_cast<int>(entries_.size()); }
  QString back();     ///< Returns the new current id (empty if none).
  QString forward();
  QString current() const { return index_ >= 0 ? entries_[static_cast<size_t>(index_)] : QString(); }
  int size() const noexcept { return static_cast<int>(entries_.size()); }

 private:
  std::vector<QString> entries_;
  int index_ = -1;
};

}  // namespace screw::settings
