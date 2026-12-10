#pragma once
// Linux package handling for SCREW OS: identification, read-only inspection and the safe, non-executing install steps.
// Nothing in here ever runs a downloaded file. Running is a separate, explicit call (runExecutable) the UI makes after confirmation.
#include <QString>
#include <QStringList>
#include <QList>
#include <QPair>

namespace screw::linuxpkg {

enum class Kind { Deb, AppImage, FlatpakBundle, FlatpakRef, Snap, SourceTarball, Elf, Unknown };

QString kindName(Kind k);

struct Inspection {
  Kind kind = Kind::Unknown;
  QString path;                          ///< absolute, canonical
  qint64 size = 0;
  QString sha256;                        ///< hex, of the whole file
  QString name, version, arch, summary;  ///< whatever the format provides
  QList<QPair<QString, QString>> details;  ///< label/value rows (maintainer, dependencies, entries ...)
  QStringList warnings;                  ///< things the user should know before confirming (install scripts, root, unsigned ...)
  QStringList blockers;                  ///< reasons this file cannot be handled here (wrong architecture, tool missing, ...)
  bool executable = false;               ///< file has the user-execute bit
  QString error;                         ///< non-empty when the file could not be read at all
};

/// Identifies by content (magic numbers) first and by extension second. Reads at most a few bytes; never executes anything.
Kind detectKind(const QString& path);

/// Full read-only inspection. Uses dpkg-deb / tar / flatpak only with fixed arguments (never a shell).
Inspection inspect(const QString& path);

/// Hex SHA-256 of a file ("" on error).
QString sha256File(const QString& path);

/// ELF header facts without executing: arch ("x86-64", "aarch64", "i386" ...), bits, type. false if not ELF.
struct ElfInfo { bool valid = false; int bits = 0; QString arch; QString type; bool appImageMagic = false; };
ElfInfo readElf(const QString& path);

/// "amd64" for this machine (dpkg naming), via QSysInfo.
QString hostDebArch();

// ---- install steps ----------------------------------------------------------------------------------------------------------------
struct StepResult { bool ok = false; QString message; QString path; };

/// Copies an AppImage to `appsDir` (default ~/Applications), sets mode 0755 and writes a launcher in `dataHome`/applications.
/// Never overwrites an existing file or launcher (a numeric suffix is added). The AppImage is NOT executed.
StepResult installAppImage(const QString& file, const QString& appsDir, const QString& dataHome);

/// Writes a launcher that points at an existing executable in place (no copy, no chmod).
StepResult addExecutableLauncher(const QString& file, const QString& displayName, const QString& dataHome);

/// Makes the file executable for its owner only (u+x). Used only after the user confirmed.
StepResult makeExecutable(const QString& file);

/// Lists the archive and refuses absolute paths, "..", and device/special entries. Returns the entry list in `entries`.
bool checkTarballSafe(const QString& file, QStringList* entries, QString* why);
/// Extracts into a NEW sub-folder of `destParent` (never into an existing folder). Does not build anything.
StepResult extractTarball(const QString& file, const QString& destParent);

/// Name of the .desktop launcher text for an executable (exposed for tests). Exec is quoted per the Desktop Entry spec.
/// .desktop text for an executable (exposed for tests). Empty if the path has characters that cannot be quoted safely.
QString launcherText(const QString& name, const QString& execPath, const QString& comment);

/// Starts the program detached, with no arguments, in its own directory. Only the UI calls this, after confirmation.
StepResult runExecutable(const QString& file);

QString safeSlug(const QString& s);

}  // namespace screw::linuxpkg
