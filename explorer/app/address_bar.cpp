#include "address_bar.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QStringListModel>
#include <QToolButton>

#include "icon_painter.h"

namespace screw::explorer_app {

AddressBar::AddressBar(QWidget* parent) : QFrame(parent) {
  setObjectName("addressBar");
  setFixedHeight(34);
  setFocusPolicy(Qt::ClickFocus);
  auto* lay = new QHBoxLayout(this);
  lay->setContentsMargins(6, 0, 6, 0);
  lay->setSpacing(0);
  crumbHost_ = new QWidget(this);
  crumbLayout_ = new QHBoxLayout(crumbHost_);
  crumbLayout_->setContentsMargins(0, 0, 0, 0);
  crumbLayout_->setSpacing(0);
  lay->addWidget(crumbHost_, 1);
  edit_ = new QLineEdit(this);
  edit_->setObjectName("addressEdit");
  edit_->setFrame(false);
  edit_->hide();
  edit_->installEventFilter(this);
  lay->addWidget(edit_, 1);
  completions_ = new QStringListModel(this);
  completer_ = new QCompleter(completions_, this);
  completer_->setCaseSensitivity(Qt::CaseSensitive);
  completer_->setCompletionMode(QCompleter::PopupCompletion);
  edit_->setCompleter(completer_);
  connect(edit_, &QLineEdit::textEdited, this, [this](const QString& t) {
    QString dirPart = t;
    if (dirPart.startsWith("~")) dirPart = QDir::homePath() + dirPart.mid(1);
    if (!dirPart.startsWith('/')) {
      completions_->setStringList({});
      return;
    }
    const int slash = dirPart.lastIndexOf('/');
    const QString dir = slash == 0 ? "/" : dirPart.left(slash);
    const QString prefix = dirPart.mid(slash + 1);
    QStringList out;
    const QString base = dir == "/" ? QString("/") : dir + "/";
    for (const QString& n : subfolderNames(dir))
      if (n.startsWith(prefix, Qt::CaseSensitive)) out << base + n;
    completions_->setStringList(out);
  });
  connect(edit_, &QLineEdit::returnPressed, this, [this] { endEdit(true); });
}

void AddressBar::setTheme(const ExplorerTheme& t) {
  theme_ = t;
  rebuild();
}

QStringList AddressBar::subfolderNames(const QString& dir) const {
  QStringList out;
  const QFileInfoList l = QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name | QDir::IgnoreCase);
  for (const QFileInfo& fi : l) {
    out << fi.fileName();
    if (out.size() >= 500) break;
  }
  return out;
}

void AddressBar::setLocation(const Location& loc) {
  loc_ = loc;
  crumbs_.clear();
  auto pathCrumbs = [&](const QString& path) {
    const QString home = QDir::homePath();
    QString base;
    QString rest;
    if (path == home || path.startsWith(home + "/")) {
      crumbs_.append({"Home folder", Location::folder(home), home});
      base = home;
      rest = path.mid(home.size());
    } else {
      crumbs_.append({"Linux Files", Location::folder("/"), "/"});
      base = "";
      rest = path == "/" ? QString() : path;
    }
    QString acc = base;
    for (const QString& part : rest.split('/', Qt::SkipEmptyParts)) {
      acc += "/" + part;
      crumbs_.append({part, Location::folder(acc), acc});
    }
  };
  switch (loc.kind) {
    case Location::Path: pathCrumbs(loc.path); break;
    case Location::Zip: {
      pathCrumbs(QFileInfo(loc.path).absolutePath());
      crumbs_.append({QFileInfo(loc.path).fileName(), Location::zip(loc.path), QString()});
      QString acc;
      for (const QString& part : loc.inner.split('/', Qt::SkipEmptyParts)) {
        acc += part + "/";
        crumbs_.append({part, Location::zip(loc.path, acc), QString()});
      }
      break;
    }
    case Location::Search:
      pathCrumbs(loc.path);
      crumbs_.append({"Search: " + loc.query, loc, QString()});
      break;
    default: crumbs_.append({loc.title(), loc, QString()}); break;
  }
  if (editing()) endEdit(false);
  rebuild();
}

void AddressBar::rebuild() {
  buttons_.clear();
  while (QLayoutItem* it = crumbLayout_->takeAt(0)) {
    if (QWidget* w = it->widget()) {
      w->hide();
      w->deleteLater();  // may be the button whose click triggered this rebuild
    }
    delete it;
  }
  visibleTitles_.clear();
  const ExplorerTheme& t = theme_;
  const QPixmap chev = icons::glyph(icons::Glyph::ChevronRight, 12, t.muted, devicePixelRatioF());
  // Decide how many leading crumbs fit; the rest collapse into a "…" menu.
  const int avail = std::max(60, width() - 24);
  const QFontMetrics fm(font());
  QVector<int> widths;
  for (const Crumb& c : crumbs_) widths.append(fm.horizontalAdvance(c.text) + 24 + (c.folder.isEmpty() ? 0 : 20));
  int total = 0;
  for (int w : widths) total += w;
  int first = 0;
  while (first < crumbs_.size() - 1 && total > avail - (first > 0 ? 34 : 0)) total -= widths[first++];
  if (first > 0) {
    auto* more = new QToolButton(crumbHost_);
    more->setText("…");
    more->setObjectName("crumb");
    more->setToolTip("Show hidden parts of the path");
    auto* m = new QMenu(more);
    for (int i = first - 1; i >= 0; --i) {
      const Crumb c = crumbs_[i];
      m->addAction(c.text, this, [this, c] { emit locationRequested(c.loc); });
    }
    connect(more, &QToolButton::clicked, this, [more, m] { m->popup(more->mapToGlobal(QPoint(0, more->height()))); });
    crumbLayout_->addWidget(more);
    buttons_.append(more);
    visibleTitles_ << "…";
  }
  for (int i = first; i < crumbs_.size(); ++i) {
    const Crumb c = crumbs_[i];
    auto* b = new QToolButton(crumbHost_);
    b->setObjectName("crumb");
    b->setText(c.text);
    b->setToolTip(c.loc.kind == Location::Path ? c.loc.path : c.text);
    b->setCursor(Qt::PointingHandCursor);
    const bool last = i == crumbs_.size() - 1;
    if (last) b->setStyleSheet("font-weight: 600;");
    connect(b, &QToolButton::clicked, this, [this, c] { emit locationRequested(c.loc); });
    crumbLayout_->addWidget(b);
    buttons_.append(b);
    visibleTitles_ << c.text;
    if (!c.folder.isEmpty()) {
      auto* d = new QToolButton(crumbHost_);
      d->setObjectName("crumbChevron");
      d->setIcon(QIcon(chev));
      d->setIconSize({10, 10});
      d->setToolTip("Folders in " + c.text);
      d->setFixedWidth(18);
      connect(d, &QToolButton::clicked, this, [this, c, d] { showChildren(c, d); });
      crumbLayout_->addWidget(d);
      buttons_.append(d);
    }
  }
  crumbLayout_->addStretch(1);
}

void AddressBar::showChildren(const Crumb& c, QWidget* anchor) {
  auto* m = new QMenu(anchor);
  m->setAttribute(Qt::WA_DeleteOnClose);
  const QStringList names = subfolderNames(c.folder);
  if (names.isEmpty()) {
    m->addAction("(no sub-folders)")->setEnabled(false);
  } else {
    int shown = 0;
    for (const QString& n : names) {
      if (n.startsWith('.')) continue;
      const QString full = (c.folder == "/" ? QString() : c.folder) + "/" + n;
      m->addAction(n, this, [this, full] { emit locationRequested(Location::folder(full)); });
      if (++shown >= 60) {
        m->addAction("…")->setEnabled(false);
        break;
      }
    }
    if (shown == 0) m->addAction("(no visible sub-folders)")->setEnabled(false);
  }
  m->popup(anchor->mapToGlobal(QPoint(0, anchor->height() + 2)));
}

QStringList AddressBar::crumbTitles() const { return visibleTitles_; }
void AddressBar::clickCrumb(int n) {
  int idx = 0;
  for (QToolButton* b : buttons_) {
    if (b->objectName() != "crumb") continue;
    if (idx++ == n) {
      b->click();
      return;
    }
  }
}

bool AddressBar::editing() const { return edit_->isVisible(); }

void AddressBar::beginEdit() {
  if (editing()) return;
  edit_->setText(loc_.kind == Location::Path ? loc_.path : (loc_.kind == Location::Zip ? loc_.path : QString()));
  crumbHost_->hide();
  edit_->show();
  edit_->setFocus();
  edit_->selectAll();
}

void AddressBar::endEdit(bool submit) {
  if (!editing()) return;
  const QString text = edit_->text().trimmed();
  edit_->hide();
  crumbHost_->show();
  if (submit && !text.isEmpty()) emit textSubmitted(text);
}

bool AddressBar::eventFilter(QObject* o, QEvent* e) {
  if (o == edit_) {
    if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
      endEdit(false);
      return true;
    }
    if (e->type() == QEvent::FocusOut && !(completer_->popup() && completer_->popup()->isVisible())) endEdit(false);
  }
  return QFrame::eventFilter(o, e);
}

void AddressBar::mousePressEvent(QMouseEvent* e) {
  if (e->button() == Qt::LeftButton) beginEdit();
  QFrame::mousePressEvent(e);
}

void AddressBar::resizeEvent(QResizeEvent* e) {
  QFrame::resizeEvent(e);
  rebuild();
}

}  // namespace screw::explorer_app
