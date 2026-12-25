#include "appstream_index.h"

#include <zlib.h>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <cstring>

namespace screw::pkg {
namespace {

QString yamlScalar(QString v) {
  v = v.trimmed();
  if (v.size() >= 2 && ((v.startsWith('\'') && v.endsWith('\'')) || (v.startsWith('"') && v.endsWith('"')))) {
    const QChar q = v[0];
    v = v.mid(1, v.size() - 2);
    if (q == '\'') v.replace("''", "'");
  }
  return v;
}

struct Doc {
  QString type, package, name, summary, iconCached, iconStock;
  QString nameLocale, summaryLocale;
  QStringList categories;
};

}  // namespace

int AppStreamIndex::parse(const QByteArray& yaml, const QString& locale) {
  int added = 0;
  Doc d;
  bool inDoc = false;
  QString section;  // current top-level key
  bool iconCachedSeen = false;

  auto flush = [&] {
    if (inDoc && d.type == "desktop-application" && !d.package.isEmpty()) {
      AppStreamEntry e;
      e.package = d.package;
      e.name = !d.nameLocale.isEmpty() ? d.nameLocale : d.name;
      e.summary = !d.summaryLocale.isEmpty() ? d.summaryLocale : d.summary;
      e.categories = d.categories;
      if (!d.iconCached.isEmpty()) {
        e.icon = d.iconCached;
      } else if (!d.iconStock.isEmpty()) {
        e.icon = d.iconStock;
        e.iconIsStock = true;
      }
      if (!e.name.isEmpty() && !entries_.contains(e.package)) {
        entries_.insert(e.package, e);
        ++added;
      }
    }
    d = Doc();
    section.clear();
    iconCachedSeen = false;
  };

  const char* base = yaml.constData();
  const qsizetype total = yaml.size();
  qsizetype pos = 0;
  while (pos < total) {
    const char* nl = static_cast<const char*>(memchr(base + pos, '\n', static_cast<size_t>(total - pos)));
    const qsizetype end = nl ? nl - base : total;
    const QByteArrayView raw(base + pos, end - pos);
    pos = end + 1;
    if (raw.startsWith("---")) {
      flush();
      inDoc = true;
      continue;
    }
    if (!inDoc || raw.isEmpty()) continue;
    const bool indented = raw[0] == ' ' || raw[0] == '-';
    if (!indented) {
      const qsizetype c = raw.indexOf(':');
      if (c <= 0) continue;
      const QByteArrayView key = raw.first(c);
      iconCachedSeen = false;
      if (key == "Type" || key == "Package") {
        const QString rest = yamlScalar(QString::fromUtf8(raw.sliced(c + 1)));
        (key == "Type" ? d.type : d.package) = rest;
        section.clear();
      } else if (key == "Name" || key == "Summary" || key == "Categories" || key == "Icon") {
        section = QString::fromLatin1(key);
      } else {
        section.clear();  // Description, Screenshots, ... : skipped without decoding the lines below
      }
      continue;
    }
    if (section.isEmpty()) continue;
    const QString t = QString::fromUtf8(raw).trimmed();
    if (section == "Name" || section == "Summary") {
      const int c = t.indexOf(':');
      if (c <= 0) continue;
      const QString lc = t.left(c);
      if (lc != "C" && lc != locale) continue;
      const QString val = yamlScalar(t.mid(c + 1));
      QString& baseStr = section == "Name" ? d.name : d.summary;
      QString& loc = section == "Name" ? d.nameLocale : d.summaryLocale;
      if (lc == "C") baseStr = val;
      else if (locale != "C") loc = val;
    } else if (section == "Categories") {
      if (t.startsWith("- ")) d.categories << yamlScalar(t.mid(2));
    } else if (section == "Icon") {
      if (t.startsWith("cached:")) {
        iconCachedSeen = true;
      } else if (t.startsWith("stock:")) {
        iconCachedSeen = false;
        d.iconStock = yamlScalar(t.mid(6));
      } else if (iconCachedSeen && d.iconCached.isEmpty()) {
        const QString item = t.startsWith("- ") ? t.mid(2) : t;
        if (item.startsWith("name:")) d.iconCached = yamlScalar(item.mid(5));
      } else if (t.startsWith("remote:") || t.startsWith("local:")) {
        iconCachedSeen = false;
      }
    }
  }
  flush();
  return added;
}

int AppStreamIndex::loadFile(const QString& path, const QString& locale) {
  QByteArray all;
  if (path.endsWith(".gz")) {
    gzFile f = gzopen(QFile::encodeName(path).constData(), "rb");
    if (!f) return 0;
    char buf[1 << 16];
    int n;
    while ((n = gzread(f, buf, sizeof buf)) > 0) {
      all.append(buf, n);
      if (all.size() > (512LL << 20)) break;  // sanity cap: no legitimate index is this large
    }
    gzclose(f);
  } else {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return 0;
    all = f.read(512LL << 20);
  }
  return parse(all, locale);
}

int AppStreamIndex::loadDirectory(const QString& dir, const QString& archFilter, const QString& locale) {
  int n = 0;
  QDir d(dir);
  const QStringList files = d.entryList({"*dep11*Components-*.yml*", "*.yml.gz"}, QDir::Files, QDir::Name);
  for (const QString& f : files)
    if (f.contains(archFilter) && f.contains("Components")) n += loadFile(d.filePath(f), locale);
  return n;
}

const AppStreamEntry* AppStreamIndex::find(const QString& package) const {
  auto it = entries_.constFind(package);
  return it == entries_.constEnd() ? nullptr : &it.value();
}

QString findCachedIcon(const QString& fileName, const QStringList& roots) {
  if (fileName.isEmpty() || fileName.contains('/') || fileName.contains("..")) return {};
  for (const QString& root : roots) {
    if (!QFileInfo(root).isDir()) continue;
    // layout: <root>/<origin>/<size>/<file>; prefer the largest size
    QString best;
    int bestSize = -1;
    QDirIterator it(root, {fileName}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
      const QString p = it.next();
      const int sz = QFileInfo(p).dir().dirName().section('x', 0, 0).toInt();
      if (sz > bestSize) {
        bestSize = sz;
        best = p;
      }
    }
    if (!best.isEmpty()) return best;
  }
  return {};
}

}  // namespace screw::pkg
