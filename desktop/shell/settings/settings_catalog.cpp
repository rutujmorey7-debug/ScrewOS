#include "settings_catalog.h"

#include <algorithm>

#include "../search_engine.h"

namespace screw::settings {

QStringList Catalog::categories() const {
  QStringList out;
  for (const PageInfo& p : pages_) {
    if (!out.contains(p.category)) out << p.category;
  }
  return out;
}

const PageInfo* Catalog::find(const QString& id) const {
  for (const PageInfo& p : pages_) {
    if (p.id == id) return &p;
  }
  return nullptr;
}

std::vector<const PageInfo*> Catalog::pagesIn(const QString& category) const {
  std::vector<const PageInfo*> out;
  for (const PageInfo& p : pages_) {
    if (p.category == category) out.push_back(&p);
  }
  return out;
}

QList<SearchHit> searchCatalog(const Catalog& catalog, const QString& query, int limit) {
  using shell::search::matchScore;
  QList<SearchHit> hits;
  const QString q = query.trimmed();
  if (q.isEmpty()) return hits;
  auto keywordScore = [&](const QStringList& kws) {
    int s = 0;
    for (const QString& k : kws) s = std::max(s, matchScore(k, q) / 2);
    return s;
  };
  for (const QString& cat : catalog.categories()) {
    const int s = matchScore(cat, q);
    const auto pages = catalog.pagesIn(cat);
    if (s > 0 && !pages.empty()) hits.push_back({SearchHit::Kind::Category, pages.front()->id, cat, "Category", {}, s});
  }
  for (const PageInfo& p : catalog.pages()) {
    const QString where = p.category + " > " + p.title;
    const int ps = std::max({matchScore(p.title, q), matchScore(p.description, q) / 4, keywordScore(p.keywords)});
    if (ps > 0) hits.push_back({SearchHit::Kind::Page, p.id, p.title, p.category, {}, ps + 5});
    for (const SettingEntry& s : p.settings) {
      const int ss = std::max(matchScore(s.title, q), keywordScore(s.keywords));
      if (ss > 0) hits.push_back({SearchHit::Kind::Setting, p.id, s.title, where, s.title, ss});
    }
  }
  std::stable_sort(hits.begin(), hits.end(), [](const SearchHit& a, const SearchHit& b) { return a.score > b.score; });
  if (hits.size() > limit) hits.erase(hits.begin() + limit, hits.end());
  return hits;
}

void NavigationHistory::visit(const QString& id) {
  if (id == current()) return;
  entries_.resize(static_cast<size_t>(index_ + 1));
  entries_.push_back(id);
  index_ = static_cast<int>(entries_.size()) - 1;
}

QString NavigationHistory::back() {
  if (!canBack()) return {};
  return entries_[static_cast<size_t>(--index_)];
}

QString NavigationHistory::forward() {
  if (!canForward()) return {};
  return entries_[static_cast<size_t>(++index_)];
}

}  // namespace screw::settings
