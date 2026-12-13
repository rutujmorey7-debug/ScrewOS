// SCREW OS File Explorer: file operations, clipboard, dialogs.
#include <QApplication>
#include <QHeaderView>
#include <QStackedWidget>
#include <QToolButton>
#include <QLineEdit>
#include <QClipboard>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QMimeData>
#include <QMimeDatabase>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>
#include <sys/stat.h>

#include "properties_dialog.h"
#include "screw/explorer/directory_listing.h"
#include "screw/explorer/path_utils.h"
#include "screw/explorer/trash_bin.h"
#include "settings/app_entries.h"
#include "explorer_window.h"

#include <app_icons.h>

namespace screw::explorer_app {
namespace ex = screw::explorer;

namespace {
QString q(const std::string& s) { return QString::fromStdString(s); }
QString plural(qsizetype n, const QString& one, const QString& many) { return QString::number(n) + " " + (n == 1 ? one : many); }
}  // namespace

int ExplorerWindow::ask(const QString& title, const QString& text, const QStringList& buttons, int def) {
  if (askHook) return askHook(title, text, buttons, def);
  QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, this);
  box.setStyleSheet(theme_.styleSheet());
  QList<QPushButton*> btns;
  for (int i = 0; i < buttons.size(); ++i) btns << box.addButton(buttons[i], i == buttons.size() - 1 ? QMessageBox::RejectRole : QMessageBox::AcceptRole);
  if (def >= 0 && def < btns.size()) box.setDefaultButton(btns[def]);
  box.exec();
  const int i = static_cast<int>(btns.indexOf(static_cast<QPushButton*>(box.clickedButton())));
  return i < 0 ? static_cast<int>(buttons.size()) - 1 : i;
}

QString ExplorerWindow::askText(const QString& title, const QString& label, const QString& def) {
  if (inputHook) return inputHook(title, label, def);
  QInputDialog d(this);
  d.setStyleSheet(theme_.styleSheet());
  d.setWindowTitle(title);
  d.setLabelText(label);
  d.setTextValue(def);
  d.resize(460, d.height());
  return d.exec() == QDialog::Accepted ? d.textValue().trimmed() : QString();
}

QString ExplorerWindow::uniqueName(const QString& dir, const QString& base, const QString& ext) const {
  const QString suffix = ext.isEmpty() ? QString() : "." + ext;
  QString name = base + suffix;
  for (int i = 2; QFileInfo::exists(dir + "/" + name) || QFileInfo(dir + "/" + name).isSymLink(); ++i) name = QString("%1 (%2)%3").arg(base).arg(i).arg(suffix);
  return name;
}

// ---------------------------------------------------------------- clipboard
void ExplorerWindow::writeClipboard(const QStringList& paths, bool cut) {
  auto* m = new QMimeData;
  QList<QUrl> urls;
  QByteArray gnome = cut ? "cut" : "copy";
  QStringList plain;
  for (const QString& p : paths) {
    urls << QUrl::fromLocalFile(p);
    gnome += "\n" + QUrl::fromLocalFile(p).toEncoded();
    plain << p;
  }
  m->setUrls(urls);
  m->setData("x-special/gnome-copied-files", gnome);
  if (cut) m->setData("application/x-kde-cutselection", "1");
  m->setText(plain.join('\n'));
  QApplication::clipboard()->setMimeData(m);
}

bool ExplorerWindow::readClipboard(QStringList* paths, bool* cut) const {
  const QMimeData* m = QApplication::clipboard()->mimeData();
  if (!m) return false;
  QStringList out;
  bool isCut = false;
  if (m->hasFormat("x-special/gnome-copied-files")) {
    const QList<QByteArray> lines = m->data("x-special/gnome-copied-files").split('\n');
    isCut = !lines.isEmpty() && lines.first().trimmed() == "cut";
    for (int i = 1; i < lines.size(); ++i) {
      const QUrl u = QUrl::fromEncoded(lines[i].trimmed());
      if (u.isLocalFile()) out << u.toLocalFile();
    }
  } else if (m->hasUrls()) {
    for (const QUrl& u : m->urls())
      if (u.isLocalFile()) out << u.toLocalFile();
    isCut = m->data("application/x-kde-cutselection").trimmed() == "1";
  }
  if (out.isEmpty()) return false;
  if (paths) *paths = out;
  if (cut) *cut = isCut;
  return true;
}

void ExplorerWindow::copySelection(bool cut) {
  QStringList paths;
  for (const Item& i : selectedItems())
    if (i.isRealFile()) paths << i.path;
  if (paths.isEmpty()) return;
  if (cut && !canWriteHere()) return;
  writeClipboard(paths, cut);
  model_->setCutPaths(cut ? QSet<QString>(paths.begin(), paths.end()) : QSet<QString>());
  notify(QString(cut ? "Cut " : "Copied ") + plural(paths.size(), "item", "items"));
  updateCommands();
}

void ExplorerWindow::copyPathText(bool asUrl) {
  QStringList l;
  for (const Item& i : selectedItems())
    if (i.isRealFile()) l << (asUrl ? QUrl::fromLocalFile(i.path).toString() : i.path);
  if (l.isEmpty()) return;
  auto* m = new QMimeData;
  m->setText(l.join('\n'));
  if (asUrl) {
    QList<QUrl> urls;
    for (const QString& s : l) urls << QUrl(s);
    m->setUrls(urls);
  }
  QApplication::clipboard()->setMimeData(m);
  notify(asUrl ? "Copied the file link" : "Copied the path");
}

void ExplorerWindow::sendByEmail() {
  const QString exe = QStandardPaths::findExecutable("xdg-email");
  if (exe.isEmpty()) {
    notify("Sending by email needs xdg-email, which is not installed.", true);
    return;
  }
  QStringList args;
  int n = 0;
  for (const Item& i : selectedItems())
    if (i.kind == ItemKind::File) {
      args << "--attach" << i.path;
      ++n;
    }
  if (n == 0) {
    notify("Select one or more files to send. Folders must be compressed to ZIP first.", true);
    return;
  }
  args << "--subject" << (n == 1 ? QFileInfo(args[1]).fileName() : QString("%1 files").arg(n));
  if (QProcess::startDetached(exe, args)) notify("Opening your email program…");
  else notify("Could not start the email program.", true);
}

// ---------------------------------------------------------------- transfers
bool ExplorerWindow::resolveConflicts(const QStringList& sources, const QString& dest, bool move, ex::ConflictPolicy* policy, QStringList* effective) {
  QStringList todo, clashes;
  bool allSameFolderCopies = true;
  for (const QString& s : sources) {
    const QFileInfo fi(s);
    const QString parent = QDir::cleanPath(fi.absolutePath());
    if (move && parent == QDir::cleanPath(dest)) continue;  // already there
    todo << s;
    const QString target = dest + "/" + fi.fileName();
    if (QFileInfo::exists(target) || QFileInfo(target).isSymLink()) {
      clashes << fi.fileName();
      if (move || parent != QDir::cleanPath(dest)) allSameFolderCopies = false;
    }
  }
  *effective = todo;
  *policy = ex::ConflictPolicy::Fail;
  if (todo.isEmpty() || clashes.isEmpty()) return true;
  if (allSameFolderCopies) {
    *policy = ex::ConflictPolicy::KeepBoth;  // copying into the same folder makes "name (copy)"
    return true;
  }
  const QString text = QString("%1 with the same name already exist%2 in \"%3\":\n\n%4%5")
                           .arg(plural(clashes.size(), "item", "items"), clashes.size() == 1 ? "s" : "", QFileInfo(dest).fileName().isEmpty() ? dest : QFileInfo(dest).fileName(),
                                clashes.mid(0, 5).join('\n'), clashes.size() > 5 ? "\n…" : "");
  const int a = ask("Items already exist", text, {"Replace the items in the destination", "Skip these items", "Keep both", "Cancel"}, 3);
  switch (a) {
    case 0: *policy = ex::ConflictPolicy::Overwrite; return true;
    case 1: *policy = ex::ConflictPolicy::Skip; return true;
    case 2: *policy = ex::ConflictPolicy::KeepBoth; return true;
    default: return false;
  }
}

void ExplorerWindow::transferTo(const QStringList& paths, const QString& destination, Qt::DropAction action) {
  const QFileInfo di(destination);
  if (!di.isDir() || !di.isWritable()) {
    notify("You cannot put items into \"" + (di.fileName().isEmpty() ? destination : di.fileName()) + "\".", true);
    return;
  }
  QStringList existing;
  for (const QString& p : paths)
    if (QFileInfo::exists(p) || QFileInfo(p).isSymLink()) existing << p;
  if (existing.isEmpty()) {
    notify("The items you wanted to move no longer exist.", true);
    return;
  }
  const bool move = action == Qt::MoveAction;
  ex::ConflictPolicy policy;
  QStringList todo;
  if (!resolveConflicts(existing, destination, move, &policy, &todo)) return;
  if (todo.isEmpty()) {
    notify("The items are already in that folder.");
    return;
  }
  TransferJob j;
  j.kind = move ? TransferJob::Move : TransferJob::Copy;
  j.sources = todo;
  j.destination = destination;
  j.conflict = policy;
  const QString dn = di.fileName().isEmpty() ? destination : di.fileName();
  j.title = QString(move ? "Moving %1 to %2" : "Copying %1 to %2").arg(plural(todo.size(), "item", "items"), dn);
  startJob(j);
}

void ExplorerWindow::paste() {
  QStringList paths;
  bool cut = false;
  if (!readClipboard(&paths, &cut)) return;
  const QString dest = currentFolder();
  if (dest.isEmpty() || !canWriteHere()) {
    notify("You cannot paste here.", true);
    return;
  }
  transferTo(paths, dest, cut ? Qt::MoveAction : Qt::CopyAction);
  if (cut) {
    QApplication::clipboard()->clear();  // a cut can be pasted once
    model_->setCutPaths({});
  }
}

void ExplorerWindow::startJob(TransferJob job) { transfers_->start(job); }

bool ExplorerWindow::waitForIdle(int ms) {
  const bool a = transfers_->waitIdle(ms);
  waitForLoad(ms);
  return a;
}

void ExplorerWindow::onJobFinished(const TransferResult& r) {
  const TransferJob& j = r.job;
  const QString dir = currentFolder();
  if (!r.created.isEmpty() && j.kind != TransferJob::Trash) {
    const QString first = r.created.front();
    if (QFileInfo(first).absolutePath() == dir) pendingSelect_ = first;
  }
  load(true);
  if (j.kind == TransferJob::Restore || j.kind == TransferJob::EmptyTrash || j.kind == TransferJob::DeleteFromTrash || j.kind == TransferJob::Trash) sidebar_->reload();
  sidebar_->setCurrentLocation(location());

  if (j.kind == TransferJob::Trash && !r.errors.isEmpty() && !r.cancelled) {
    QStringList stuck;
    for (const QString& s : j.sources)
      if (QFileInfo::exists(s) || QFileInfo(s).isSymLink()) stuck << s;
    if (!stuck.isEmpty()) {
      const int a = ask("Cannot move to the Recycle Bin",
                        plural(stuck.size(), "item", "items") + " could not be moved to the Recycle Bin:\n\n" + r.errors.mid(0, 3).join('\n') +
                            "\n\nDelete " + (stuck.size() == 1 ? "it" : "them") + " permanently instead? This cannot be undone.",
                        {"Delete permanently", "Keep"}, 1);
      if (a == 0) {
        TransferJob d;
        d.kind = TransferJob::Delete;
        d.sources = stuck;
        d.title = "Deleting " + plural(stuck.size(), "item", "items");
        startJob(d);
      }
      return;
    }
  }
  if (r.cancelled) {
    notify("Cancelled. Items already processed stay where they are.");
    return;
  }
  if (!r.errors.isEmpty()) {
    if (r.errors.size() == 1) {
      notify(r.errors.front(), true);
    } else {
      notify(plural(r.errors.size(), "problem", "problems") + " (first: " + r.errors.front() + ")", true);
      ask("Some items could not be processed", r.errors.mid(0, 12).join('\n') + (r.errors.size() > 12 ? "\n…" : ""), {"OK"}, 0);
    }
    return;
  }
  QString msg;
  switch (j.kind) {
    case TransferJob::Copy: msg = "Copied " + plural(r.done, "item", "items"); break;
    case TransferJob::Move: msg = "Moved " + plural(r.done, "item", "items"); break;
    case TransferJob::Trash: msg = "Moved " + plural(r.done, "item", "items") + " to the Recycle Bin"; break;
    case TransferJob::Delete: case TransferJob::DeleteFromTrash: msg = "Deleted " + plural(r.done, "item", "items") + " permanently"; break;
    case TransferJob::Extract: msg = "Extracted " + plural(r.done, "file", "files") + " to " + j.destination; break;
    case TransferJob::Compress: msg = "Created " + QFileInfo(j.destination).fileName(); break;
    case TransferJob::Restore: msg = "Restored " + plural(r.done, "item", "items"); break;
    case TransferJob::EmptyTrash: msg = "The Recycle Bin is empty"; break;
  }
  if (r.skipped) msg += ", " + QString::number(r.skipped) + " skipped";
  notify(msg);
}

// ---------------------------------------------------------------- create, rename, delete
void ExplorerWindow::newFolder() {
  const QString dir = currentFolder();
  if (dir.isEmpty() || !canWriteHere()) {
    notify("You cannot create items here.", true);
    return;
  }
  const QString name = uniqueName(dir, "New folder");
  const auto r = ex::makeDirectory(dir.toStdString(), name.toStdString());
  if (!r.ok()) {
    notify(r.errors.empty() ? QString("Could not create the folder.") : q(r.errors.front()), true);
    return;
  }
  pendingSelect_ = pendingEdit_ = dir + "/" + name;
  load(true);
}

void ExplorerWindow::newFile() {
  const QString dir = currentFolder();
  if (dir.isEmpty() || !canWriteHere()) {
    notify("You cannot create items here.", true);
    return;
  }
  const QString name = uniqueName(dir, "New Text Document", "txt");
  const auto r = ex::makeFile(dir.toStdString(), name.toStdString());
  if (!r.ok()) {
    notify(r.errors.empty() ? QString("Could not create the file.") : q(r.errors.front()), true);
    return;
  }
  pendingSelect_ = pendingEdit_ = dir + "/" + name;
  load(true);
}

void ExplorerWindow::renameSelected() {
  const QVector<Item> sel = selectedItems();
  if (sel.size() != 1 || !sel.front().isRealFile() || !canWriteHere()) return;
  const int row = model_->rowOfPath(sel.front().path);
  if (row < 0) return;
  QAbstractItemView* v = activeView();
  v->setCurrentIndex(model_->index(row, 0));
  v->edit(model_->index(row, 0));
}

bool ExplorerWindow::renameItem(const QString& path, const QString& newName) {
  const QString name = newName.trimmed();
  if (name.isEmpty()) return false;
  const auto r = ex::renameItem(path.toStdString(), name.toStdString());
  if (!r.ok()) {
    notify(r.errors.empty() ? QString("Could not rename.") : q(r.errors.front()), true);
    return false;
  }
  pendingSelect_ = QFileInfo(path).absolutePath() + "/" + name;
  load(true);
  return true;
}

void ExplorerWindow::deleteSelected(bool permanent) {
  const QVector<Item> sel = selectedItems();
  if (sel.isEmpty()) return;
  const Location loc = location();
  if (loc.kind == Location::Trash) {
    QStringList stored;
    for (const Item& i : sel) stored << i.storedName;
    const QString what = sel.size() == 1 ? "\"" + sel.front().name + "\"" : plural(sel.size(), "item", "items");
    if (ask("Delete permanently", "Delete " + what + " from the Recycle Bin permanently? This cannot be undone.", {"Delete permanently", "Cancel"}, 1) != 0) return;
    TransferJob j;
    j.kind = TransferJob::DeleteFromTrash;
    j.sources = stored;
    j.title = "Deleting " + plural(stored.size(), "item", "items") + " from the Recycle Bin";
    startJob(j);
    return;
  }
  QStringList paths;
  for (const Item& i : sel)
    if (i.isRealFile()) paths << i.path;
  if (paths.isEmpty() || !canWriteHere()) {
    if (!paths.isEmpty()) notify("You cannot delete items in this folder.", true);
    return;
  }
  const QString what = paths.size() == 1 ? "\"" + QFileInfo(paths.front()).fileName() + "\"" : plural(paths.size(), "item", "items");
  TransferJob j;
  j.sources = paths;
  if (permanent) {
    if (ask("Delete permanently", "Delete " + what + " permanently? This cannot be undone.", {"Delete permanently", "Cancel"}, 1) != 0) return;
    j.kind = TransferJob::Delete;
    j.title = "Deleting " + plural(paths.size(), "item", "items");
  } else {
    if (Prefs::instance().getBool("confirmDelete", false) &&
        ask("Move to Recycle Bin", "Move " + what + " to the Recycle Bin?", {"Move to Recycle Bin", "Cancel"}, 0) != 0)
      return;
    j.kind = TransferJob::Trash;
    j.title = "Moving " + plural(paths.size(), "item", "items") + " to the Recycle Bin";
  }
  startJob(j);
}

void ExplorerWindow::compressSelected() {
  QStringList paths;
  for (const Item& i : selectedItems())
    if (i.isRealFile()) paths << i.path;
  if (paths.isEmpty()) return;
  const QFileInfo f0(paths.front());
  QString dir = currentFolder();
  if (dir.isEmpty() || !QFileInfo(dir).isWritable()) dir = f0.absolutePath();
  if (!QFileInfo(dir).isWritable()) {
    notify("You cannot create files in this folder.", true);
    return;
  }
  const QString base = paths.size() == 1 ? (f0.isDir() ? f0.fileName() : f0.completeBaseName()) : "Archive";
  const QString name = uniqueName(dir, base, "zip");
  TransferJob j;
  j.kind = TransferJob::Compress;
  j.sources = paths;
  j.destination = dir + "/" + name;
  j.title = "Compressing " + plural(paths.size(), "item", "items") + " to " + name;
  startJob(j);
}

void ExplorerWindow::extractArchive(const QString& archive, const QStringList& names, const QString& destination) {
  if (destination.isEmpty()) return;
  TransferJob j;
  j.kind = TransferJob::Extract;
  j.archive = archive;
  j.sources = names;
  j.destination = destination;
  j.overwrite = false;
  j.title = "Extracting " + QFileInfo(archive).fileName() + " to " + destination;
  startJob(j);
}

void ExplorerWindow::restoreFromTrash(bool all) {
  QStringList stored;
  if (all) {
    for (const Item& i : lastResult_.items) stored << i.storedName;
  } else {
    for (const Item& i : selectedItems()) stored << i.storedName;
  }
  if (stored.isEmpty()) return;
  TransferJob j;
  j.kind = TransferJob::Restore;
  j.sources = stored;
  j.conflict = ex::ConflictPolicy::Fail;
  j.title = "Restoring " + plural(stored.size(), "item", "items");
  startJob(j);
}

void ExplorerWindow::emptyTrash() {
  const auto items = ex::listTrash();
  if (items.empty()) {
    notify("The Recycle Bin is already empty.");
    return;
  }
  if (ask("Empty Recycle Bin", "Permanently delete all " + plural(static_cast<qsizetype>(items.size()), "item", "items") + " in the Recycle Bin? This cannot be undone.", {"Empty Recycle Bin", "Cancel"}, 1) != 0) return;
  TransferJob j;
  j.kind = TransferJob::EmptyTrash;
  j.title = "Emptying the Recycle Bin";
  startJob(j);
}

void ExplorerWindow::showProperties() {
  QStringList paths;
  for (const Item& i : selectedItems()) {
    if (i.kind == ItemKind::Drive || i.isRealFile() || i.kind == ItemKind::TrashItem) paths << i.path;
  }
  if (paths.isEmpty()) {
    const QString d = currentFolder();
    if (d.isEmpty()) return;
    paths << d;
  }
  auto* dlg = new PropertiesDialog(paths, theme_, this);
  dlg->setStyleSheet(theme_.styleSheet());
  dlg->setAttribute(Qt::WA_DeleteOnClose);
  dlg->setWindowModality(Qt::NonModal);
  dlg->show();
}

// ---------------------------------------------------------------- Open with
void ExplorerWindow::addOpenWithMenus(QMenu& menu, const QString& path) {
  using namespace screw::settings;
  const QFileInfo fi(path);
  const QString codeExe = QStandardPaths::findExecutable("code");
  if (!codeExe.isEmpty() && (fi.isFile() || fi.isDir())) {
    menu.addAction("Open in Visual Studio Code", this, [this, codeExe, path] {
      if (QProcess::startDetached(codeExe, {path})) notify("Opening in Visual Studio Code");
      else notify("Could not start Visual Studio Code", true);
    });
  }
  if (!fi.isFile()) return;
  const QString mime = QMimeDatabase().mimeTypeForFile(fi).name();
  const QList<AppEntry> all = scanApplications(defaultApplicationDirs(), userApplicationsDir());
  QList<AppEntry> apps;
  for (const AppEntry& a : MimeDefaults::candidates(mime, all))
    if (!a.noDisplay && !a.hidden && !a.terminal && !execArgv(a.exec).isEmpty()) apps << a;
  MimeDefaults defaults;
  const QString current = defaults.defaultFor(mime);
  QMenu* sub = menu.addMenu("Open with");
  for (const AppEntry& a : apps) {
    QAction* act = sub->addAction(a.name + (a.id == current ? "  (default)" : ""));
    {
      QIcon logo = appicons::icon(a.icon);
      if (logo.isNull()) logo = appicons::icon(QFileInfo(a.id).completeBaseName());
      if (!logo.isNull()) act->setIcon(logo);
    }
    connect(act, &QAction::triggered, this, [this, a, path] {
      QStringList argv = execArgv(a.exec);
      const QString prog = argv.takeFirst();
      const QString exe = QStandardPaths::findExecutable(prog);
      argv << path;
      if (!exe.isEmpty() && QProcess::startDetached(exe, argv)) {
        places::addRecent(path);
        notify("Opening with " + a.name);
      } else {
        notify("Could not start " + a.name, true);
      }
    });
  }
  if (apps.isEmpty()) sub->addAction("No other applications found")->setEnabled(false);
}

}  // namespace screw::explorer_app
