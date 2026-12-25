#include "pkg_types.h"

#include <QRegularExpression>

namespace screw::pkg {

QString categoryName(Category c) {
  switch (c) {
    case Category::Internet: return "Internet";
    case Category::Development: return "Development";
    case Category::Education: return "Education";
    case Category::Graphics: return "Graphics";
    case Category::Multimedia: return "Multimedia";
    case Category::Office: return "Office";
    case Category::SystemUtilities: return "System Utilities";
    case Category::Accessories: return "Accessories";
    case Category::Other: break;
  }
  return "Other";
}

QString categoryId(Category c) {
  switch (c) {
    case Category::Internet: return "internet";
    case Category::Development: return "development";
    case Category::Education: return "education";
    case Category::Graphics: return "graphics";
    case Category::Multimedia: return "multimedia";
    case Category::Office: return "office";
    case Category::SystemUtilities: return "system";
    case Category::Accessories: return "accessories";
    case Category::Other: break;
  }
  return "other";
}

Category categoryFromId(const QString& id) {
  for (Category c : {Category::Internet, Category::Development, Category::Education, Category::Graphics, Category::Multimedia, Category::Office,
                     Category::SystemUtilities, Category::Accessories})
    if (categoryId(c) == id) return c;
  return Category::Other;
}

Category mapCategories(const QStringList& cats) {
  auto has = [&](std::initializer_list<const char*> names) {
    for (const char* n : names)
      if (cats.contains(QLatin1String(n))) return true;
    return false;
  };
  // Order is the precedence when an application lists several categories.
  if (has({"Development", "IDE", "Debugger", "WebDevelopment", "Building", "RevisionControl", "GUIDesigner", "Profiling", "Translation"})) return Category::Development;
  if (has({"Network", "WebBrowser", "Email", "Chat", "InstantMessaging", "IRCClient", "FileTransfer", "P2P", "News", "RemoteAccess", "Telephony", "VideoConference", "Feed"})) return Category::Internet;
  if (has({"AudioVideo", "Audio", "Video", "Music", "Player", "Recorder", "Midi", "Mixer", "Sequencer", "Tuner", "TV", "DiscBurning", "AudioVideoEditing"})) return Category::Multimedia;
  if (has({"Graphics", "2DGraphics", "3DGraphics", "Photography", "RasterGraphics", "VectorGraphics", "Scanning", "OCR", "Publishing"})) return Category::Graphics;
  if (has({"Office", "WordProcessor", "Spreadsheet", "Presentation", "Calendar", "ProjectManagement", "Finance", "ContactManagement", "Dictionary"})) return Category::Office;
  if (has({"Education", "Science", "Math", "Astronomy", "Chemistry", "Physics", "Biology", "Geography", "Geology", "Languages", "Literature", "Electronics", "ArtificialIntelligence", "DataVisualization", "NumericalAnalysis", "ComputerScience", "Robotics", "Engineering", "Construction", "History", "Humanities", "MedicalSoftware", "Sports"})) return Category::Education;
  if (has({"System", "Settings", "Monitor", "PackageManager", "Security", "Emulator", "FileManager", "FileSystem", "HardwareSettings", "TerminalEmulator", "Printing", "DesktopSettings", "Accessibility"})) return Category::SystemUtilities;
  if (has({"Utility", "TextEditor", "Calculator", "Archiving", "Compression", "Clock", "TextTools", "Maps", "Core", "FileTools"})) return Category::Accessories;
  return Category::Other;
}

Category mapSection(const QString& s0) {
  const QString s = s0.section('/', -1);  // "universe/web" -> "web"
  static const QStringList internet{"web", "net", "mail", "news", "comm", "hamradio"};
  static const QStringList dev{"devel", "python", "perl", "ruby", "java", "javascript", "golang", "rust", "haskell", "ocaml", "lisp", "vcs", "debug", "interpreters", "cli-mono"};
  static const QStringList edu{"science", "math", "electronics", "education", "astro"};
  static const QStringList gfx{"graphics", "tex"};
  static const QStringList mm{"sound", "video", "tex-video"};
  static const QStringList office{"editors", "doc", "gnome", "kde"};
  static const QStringList sys{"admin", "shells", "otherosfs", "kernel", "embedded"};
  static const QStringList acc{"utils", "text", "misc", "x11"};
  if (internet.contains(s)) return Category::Internet;
  if (dev.contains(s)) return Category::Development;
  if (edu.contains(s)) return Category::Education;
  if (gfx.contains(s)) return Category::Graphics;
  if (mm.contains(s)) return Category::Multimedia;
  if (s == "editors") return Category::Accessories;
  if (office.contains(s) && s != "gnome" && s != "kde") return Category::Office;
  if (sys.contains(s)) return Category::SystemUtilities;
  if (acc.contains(s)) return Category::Accessories;
  return Category::Other;
}

QString opName(Op op) {
  switch (op) {
    case Op::Install: return "install";
    case Op::Remove: return "remove";
    case Op::Upgrade: return "upgrade";
    case Op::UpgradeAll: return "upgrade-all";
  }
  return {};
}

bool opFromName(const QString& s, Op* out) {
  for (Op o : {Op::Install, Op::Remove, Op::Upgrade, Op::UpgradeAll})
    if (opName(o) == s) {
      *out = o;
      return true;
    }
  return false;
}

bool validPackageName(const QString& n) {
  static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9+.-]{1,127}$"));
  return re.match(n).hasMatch();
}

bool validVersion(const QString& v) {
  static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9.+~:-]{0,127}$"));
  return re.match(v).hasMatch();
}

}  // namespace screw::pkg
