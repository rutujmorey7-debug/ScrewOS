#pragma once
#include <QString>
#include <QVector>

namespace screw::media {

struct SubtitleCue {
  qint64 startMs = 0, endMs = 0;
  QString text;  ///< plain text with line breaks; markup tags are stripped
};

class Subtitles {
 public:
  /// Loads SRT or WebVTT. Returns false and sets *error if the file cannot be read or contains no cues.
  bool load(const QString& path, QString* error = nullptr);
  /// Parses already-loaded text (UTF-8/UTF-16 decoded by the caller). Used by load() and tests.
  bool parse(const QString& text, bool vtt);
  void clear() { cues_.clear(); }
  bool isEmpty() const { return cues_.isEmpty(); }
  int count() const { return static_cast<int>(cues_.size()); }
  /// The text shown at `ms` (shifted by `delayMs`), empty if no cue is active.
  QString textAt(qint64 ms, qint64 delayMs = 0) const;
  /// First file next to `video` with the same base name and a .srt/.vtt extension (also "<name>.<lang>.srt"), or empty.
  static QString findFor(const QString& video);

 private:
  QVector<SubtitleCue> cues_;  ///< sorted by start time
};

}  // namespace screw::media
