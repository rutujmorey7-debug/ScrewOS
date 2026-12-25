#pragma once
// URL classification for the address bar: internal kry:// page, website address, or search query. Pure QtCore.
#include <QString>
#include <QUrl>

namespace screwb {

struct Classified {
  enum Kind { Internal, Website, Search } kind = Search;
  QUrl url;  // the URL to load (for Search: the search-engine URL)
};

/// Pages that exist behind kry://. Unknown kry:// hosts still classify as Internal (the scheme handler shows a 404 page).
const QStringList& internalHosts();

/// "https://duckduckgo.com/?q=%s" style template; %s is replaced by the percent-encoded query.
bool isValidSearchTemplate(const QString& tmpl);
QUrl searchUrl(const QString& tmpl, const QString& query);

/// Decides what the user meant. Never returns a javascript:/data:/vbscript: URL: those are treated as search text.
Classified classify(const QString& input, const QString& searchTemplate);

/// Only http(s) links may be stored in history / news / bookmarks.
bool isWebUrl(const QUrl& u);
/// Short text for the address bar ("kry://history", "example.org/path"); full URL when it has a non-default form.
QString displayText(const QUrl& u);

}  // namespace screwb
