#include "subtitles.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringDecoder>

namespace screw::media {
namespace {

// "00:01:02,345" or "01:02.345" or "1:02:03.4"
bool parseTs(const QString& s, qint64* ms) {
  static const QRegularExpression re(R"(^\s*(?:(\d+):)?(\d{1,2}):(\d{1,2})[.,](\d{1,3})\s*$)");
  const auto m = re.match(s);
  if (!m.hasMatch()) return false;
  QString frac = m.captured(4);
  while (frac.size() < 3) frac += '0';
  *ms = ((m.captured(1).toLongLong() * 60 + m.captured(2).toLongLong()) * 60 + m.captured(3).toLongLong()) * 1000 + frac.toLongLong();
  return true;
}

QString stripMarkup(QString t) {
  static const QRegularExpression tags(R"(<[^>]*>|\{\\[^}]*\})");
  t.remove(tags);
  t.replace("&amp;", "&").replace("&lt;", "<").replace("&gt;", ">").replace("&nbsp;", " ");
  return t.trimmed();
}

}  // namespace

bool Subtitles::parse(const QString& textIn, bool vtt) {
  cues_.clear();
  QString text = textIn;
  text.replace("\r\n", "\n").replace('\r', '\n');
  if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
  const QStringList lines = text.split('\n');
  int i = 0;
  const int n = static_cast<int>(lines.size());
  while (i < n) {
    const int arrow = static_cast<int>(lines[i].indexOf("-->"));
    if (arrow < 0) {
      ++i;
      continue;
    }
    qint64 a = 0, b = 0;
    const QString left = lines[i].left(arrow);
    QString right = lines[i].mid(arrow + 3).trimmed();
    right = right.section(' ', 0, 0);  // drop cue settings ("align:start ...")
    if (!parseTs(left, &a) || !parseTs(right, &b) || b < a) {
      ++i;
      continue;
    }
    ++i;
    QStringList body;
    while (i < n && !lines[i].trimmed().isEmpty()) body << lines[i++];
    const QString t = stripMarkup(body.join('\n'));
    if (!t.isEmpty()) cues_.push_back({a, b, t});
  }
  (void)vtt;
  std::sort(cues_.begin(), cues_.end(), [](const SubtitleCue& x, const SubtitleCue& y) { return x.startMs < y.startMs; });
  return !cues_.isEmpty();
}

bool Subtitles::load(const QString& path, QString* error) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    if (error) *error = "Cannot read " + QFileInfo(path).fileName() + ": " + f.errorString();
    return false;
  }
  const QByteArray raw = f.read(8 * 1024 * 1024);  // subtitle files are tiny; refuse to slurp anything absurd
  QString text;
  if (raw.startsWith("\xFF\xFE") || raw.startsWith("\xFE\xFF")) {
    QStringDecoder dec(QStringDecoder::Utf16);
    text = dec(raw);
  } else {
    QStringDecoder dec(QStringDecoder::Utf8);
    text = dec(raw);
    if (dec.hasError()) text = QString::fromLatin1(raw);  // legacy single-byte files
  }
  const bool vtt = QFileInfo(path).suffix().compare("vtt", Qt::CaseInsensitive) == 0;
  if (!parse(text, vtt)) {
    if (error) *error = "No subtitle cues found in " + QFileInfo(path).fileName();
    return false;
  }
  return true;
}

QString Subtitles::textAt(qint64 ms, qint64 delayMs) const {
  const qint64 t = ms - delayMs;
  // Cues are sorted by start; overlapping cues are rare, so scan back a few entries from the insertion point.
  auto it = std::upper_bound(cues_.begin(), cues_.end(), t, [](qint64 v, const SubtitleCue& c) { return v < c.startMs; });
  QStringList out;
  int back = 0;
  while (it != cues_.begin() && back < 4) {
    --it;
    ++back;
    if (t >= it->startMs && t < it->endMs) out.prepend(it->text);
  }
  return out.join('\n');
}

QString Subtitles::findFor(const QString& video) {
  const QFileInfo fi(video);
  const QStringList cand = fi.absoluteDir().entryList({fi.completeBaseName() + ".srt", fi.completeBaseName() + ".vtt", fi.completeBaseName() + ".*.srt", fi.completeBaseName() + ".*.vtt"}, QDir::Files, QDir::Name);
  return cand.isEmpty() ? QString() : fi.absoluteDir().filePath(cand.first());
}

}  // namespace screw::media
