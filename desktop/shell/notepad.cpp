#include <QAction>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDialog>
#include <QInputDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QSaveFile>
#include <QStringDecoder>
#include <QDir>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QVBoxLayout>

#include "app_registry.h"
#include "classic_apps.h"

namespace screw::shell {
namespace {

constexpr qint64 kMaxOpenBytes = 8 * 1024 * 1024;

/// Notepad: plain text editor. Opens only valid UTF-8 text up to 8 MiB (so a binary file or a huge
/// log cannot freeze or corrupt anything), saves atomically, and asks before discarding changes.
class Notepad : public QWidget, public ClosableApp {
 public:
  explicit Notepad(const QString& path) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    auto* bar = new QMenuBar(this);
    lay->setMenuBar(bar);
    edit_ = new QPlainTextEdit(this);
    edit_->setFont(QFont("Monospace", 10));
    edit_->setLineWrapMode(QPlainTextEdit::NoWrap);
    lay->addWidget(edit_, 1);
    status_ = new QLabel(this);
    status_->setContentsMargins(4, 1, 4, 1);
    lay->addWidget(status_);

    auto* file = bar->addMenu("&File");
    add(file, "&New", QKeySequence::New, [this] { if (canClose()) reset(); });
    add(file, "&Open…", QKeySequence::Open, [this] { openDialog(); });
    add(file, "&Save", QKeySequence::Save, [this] { save(); });
    add(file, "Save &As…", QKeySequence::SaveAs, [this] { saveAs(); });
    auto* editMenu = bar->addMenu("&Edit");
    add(editMenu, "&Undo", QKeySequence::Undo, [this] { edit_->undo(); });
    add(editMenu, "&Redo", QKeySequence::Redo, [this] { edit_->redo(); });
    editMenu->addSeparator();
    add(editMenu, "Cu&t", QKeySequence::Cut, [this] { edit_->cut(); });
    add(editMenu, "&Copy", QKeySequence::Copy, [this] { edit_->copy(); });
    add(editMenu, "&Paste", QKeySequence::Paste, [this] { edit_->paste(); });
    editMenu->addSeparator();
    add(editMenu, "&Find…", QKeySequence::Find, [this] { find(true); });
    add(editMenu, "Find &Next", QKeySequence::FindNext, [this] { find(false); });
    add(editMenu, "&Go To Line…", QKeySequence(Qt::CTRL | Qt::Key_G), [this] { goToLine(); });
    add(editMenu, "Select &All", QKeySequence::SelectAll, [this] { edit_->selectAll(); });
    auto* fmt = bar->addMenu("F&ormat");
    auto* wrap = fmt->addAction("&Word Wrap");
    wrap->setCheckable(true);
    connect(wrap, &QAction::toggled, this, [this](bool on) { edit_->setLineWrapMode(on ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap); });
    fmt->addAction("&Font…", this, [this] {
      bool ok = false;
      const QFont f = QFontDialog::getFont(&ok, edit_->font(), this);
      if (ok) edit_->setFont(f);
    });

    connect(edit_, &QPlainTextEdit::textChanged, this, [this] { updateTitle(); });
    connect(edit_, &QPlainTextEdit::cursorPositionChanged, this, [this] { updateStatus(); });
    connect(edit_->document(), &QTextDocument::modificationChanged, this, [this] { updateTitle(); });
    if (!path.isEmpty()) load(path);
    updateTitle();
    updateStatus();
  }

  bool canClose() override {
    if (!edit_->document()->isModified()) return true;
    const auto r = QMessageBox::question(this, "Notepad", "Save changes to " + displayName() + "?", QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                         QMessageBox::Save);
    if (r == QMessageBox::Cancel) return false;
    return r == QMessageBox::Discard || save();
  }

  // Test hooks.
  QPlainTextEdit* editor() const { return edit_; }
  bool openFile(const QString& p) { return load(p); }
  bool saveTo(const QString& p) { return write(p); }
  QString path() const { return path_; }

 private:
  template <class F>
  void add(QMenu* menu, const QString& text, const QKeySequence& keys, F fn) {
    QAction* a = menu->addAction(text, this, fn);
    a->setShortcut(keys);
    a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
  }
  QString displayName() const { return path_.isEmpty() ? QString("Untitled") : QFileInfo(path_).fileName(); }
  void updateTitle() { setWindowTitle(displayName() + (edit_->document()->isModified() ? "*" : "") + " - Notepad"); }
  void updateStatus() {
    const QTextCursor c = edit_->textCursor();
    status_->setText(QString("Ln %1, Col %2    %3 characters").arg(c.blockNumber() + 1).arg(c.positionInBlock() + 1).arg(edit_->document()->characterCount() - 1));
  }
  void reset() {
    edit_->clear();
    edit_->document()->setModified(false);
    path_.clear();
    updateTitle();
  }
  void openDialog() {
    if (!canClose()) return;
    const QString f = QFileDialog::getOpenFileName(this, "Open", path_.isEmpty() ? QDir::homePath() : QFileInfo(path_).absolutePath(), "Text files (*.txt *.md *.log *.cfg *.conf *.json *.xml *.cpp *.h *.py *.sh);;All files (*)");
    if (!f.isEmpty()) load(f);
  }
  bool load(const QString& p) {
    QFile f(p);
    const QFileInfo fi(p);
    if (!fi.isFile()) return fail("Cannot open", p + " is not a regular file.");
    if (fi.size() > kMaxOpenBytes) return fail("File too large", QString("Notepad opens files up to %1 MiB; this one is %2 MiB.").arg(kMaxOpenBytes >> 20).arg(fi.size() >> 20));
    if (!f.open(QIODevice::ReadOnly)) return fail("Cannot open", f.errorString());
    const QByteArray bytes = f.readAll();
    if (bytes.contains('\0')) return fail("Cannot open", "This looks like a binary file, not text.");
    QStringDecoder decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    const QString text = decoder(bytes);
    if (decoder.hasError()) return fail("Cannot open", "The file is not valid UTF-8 text.");
    edit_->setPlainText(text);
    edit_->document()->setModified(false);
    path_ = fi.absoluteFilePath();
    updateTitle();
    return true;
  }
  bool save() { return path_.isEmpty() ? saveAs() : write(path_); }
  bool saveAs() {
    const QString f = QFileDialog::getSaveFileName(this, "Save As", path_.isEmpty() ? QDir::homePath() + "/Untitled.txt" : path_);
    return !f.isEmpty() && write(f);
  }
  bool write(const QString& p) {
    QSaveFile f(p);  // writes a temporary file and renames it: a failed save never truncates the original
    if (!f.open(QIODevice::WriteOnly)) return fail("Cannot save", f.errorString());
    f.write(edit_->toPlainText().toUtf8());
    if (!f.commit()) return fail("Cannot save", f.errorString());
    path_ = QFileInfo(p).absoluteFilePath();
    edit_->document()->setModified(false);
    updateTitle();
    return true;
  }
  bool fail(const QString& title, const QString& why) {
    QMessageBox::warning(this, title, why);
    return false;
  }
  void find(bool ask) {
    if (ask) {
      bool ok = false;
      const QString t = QInputDialog::getText(this, "Find", "Find what:", QLineEdit::Normal, lastFind_, &ok);
      if (!ok || t.isEmpty()) return;
      lastFind_ = t;
    }
    if (lastFind_.isEmpty()) return;
    if (!edit_->find(lastFind_)) {
      QTextCursor c = edit_->textCursor();
      c.movePosition(QTextCursor::Start);
      edit_->setTextCursor(c);  // wrap around once
      if (!edit_->find(lastFind_)) QMessageBox::information(this, "Find", "Cannot find \"" + lastFind_ + "\".");
    }
  }
  void goToLine() {
    bool ok = false;
    const int n = QInputDialog::getInt(this, "Go To Line", "Line number:", edit_->textCursor().blockNumber() + 1, 1, edit_->blockCount(), 1, &ok);
    if (!ok) return;
    QTextCursor c(edit_->document()->findBlockByNumber(n - 1));
    edit_->setTextCursor(c);
  }

  QPlainTextEdit* edit_;
  QLabel* status_;
  QString path_;
  QString lastFind_;
};

}  // namespace

QWidget* createNotepad(ShellContext&, const QString& openPath) { return new Notepad(openPath); }
QString notepadTextForTest(QWidget* w) { return static_cast<Notepad*>(w)->editor()->toPlainText(); }
bool notepadOpenForTest(QWidget* w, const QString& p) { return static_cast<Notepad*>(w)->openFile(p); }
bool notepadSaveForTest(QWidget* w, const QString& p) { return static_cast<Notepad*>(w)->saveTo(p); }

}  // namespace screw::shell
