#include "properties_dialog.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPointer>
#include <QPushButton>
#include <QTabWidget>
#include <QThreadPool>
#include <QVBoxLayout>
#include <cerrno>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

#include "icon_painter.h"
#include "item_loader.h"
#include "preview_panel.h"
#include "screw/explorer/disk_usage.h"
#include "screw/explorer/directory_listing.h"
#include "screw/explorer/file_operations.h"

namespace screw::explorer_app {
namespace ex = screw::explorer;

namespace {
QString human(quint64 n) { return QString::fromStdString(ex::formatSize(n)); }
}  // namespace

PropertiesDialog::PropertiesDialog(const QStringList& paths, const ExplorerTheme& theme, QWidget* parent)
    : QDialog(parent), paths_(paths), cancel_(std::make_shared<std::atomic<bool>>(false)) {
  setObjectName("propertiesDialog");
  setAttribute(Qt::WA_DeleteOnClose, false);
  const bool one = paths.size() == 1;
  const QFileInfo first(paths.value(0));
  setWindowTitle((one ? first.fileName() : QString("%1 items").arg(paths.size())) + " Properties");
  setMinimumSize(420, 520);
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(14, 14, 14, 12);
  auto* tabs = new QTabWidget(this);
  root->addWidget(tabs, 1);

  // ---- General
  auto* general = new QWidget;
  auto* gv = new QVBoxLayout(general);
  gv->setSpacing(10);
  auto* head = new QHBoxLayout;
  auto* iconLabel = new QLabel(general);
  const icons::FileKind k = one ? icons::classify(first.fileName(), first.isDir()) : icons::FileKind::Generic;
  iconLabel->setPixmap(icons::fileIcon(one ? k : icons::FileKind::Folder, first.suffix().toUpper(), 56, theme.dark, devicePixelRatioF()));
  auto* nameLabel = new QLabel(one ? first.fileName() : QString("%1 items").arg(paths.size()), general);
  nameLabel->setObjectName("title");
  nameLabel->setWordWrap(true);
  nameLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  head->addWidget(iconLabel);
  head->addWidget(nameLabel, 1);
  gv->addLayout(head);
  auto* form = new QFormLayout;
  form->setLabelAlignment(Qt::AlignLeft);
  form->setHorizontalSpacing(18);
  form->setVerticalSpacing(8);
  auto addRow = [&](const QString& label, QLabel* value) {
    value->setWordWrap(true);
    value->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* l = new QLabel(label);
    l->setObjectName("muted");
    form->addRow(l, value);
  };
  if (one) {
    addRow("Type", new QLabel(typeText(first.fileName(), first.isDir(), first.suffix().toLower())));
    addRow("Location", new QLabel(first.absolutePath()));
  } else {
    addRow("Location", new QLabel(first.absolutePath()));
  }
  size_ = new QLabel("Calculating…");
  addRow("Size", size_);
  contains_ = new QLabel;
  if (one && first.isDir()) addRow("Contains", contains_);
  if (one) {
    addRow("Modified", new QLabel(QLocale().toString(first.lastModified(), QLocale::LongFormat)));
    if (first.birthTime().isValid()) addRow("Created", new QLabel(QLocale().toString(first.birthTime(), QLocale::LongFormat)));
    addRow("Accessed", new QLabel(QLocale().toString(first.lastRead(), QLocale::LongFormat)));
    if (first.isSymLink()) addRow("Link target", new QLabel(first.symLinkTarget()));
  }
  gv->addLayout(form);
  gv->addStretch(1);
  tabs->addTab(general, "General");

  // ---- Details
  auto* details = new QWidget;
  auto* dv = new QVBoxLayout(details);
  auto* dform = new QFormLayout;
  dform->setHorizontalSpacing(18);
  dform->setVerticalSpacing(8);
  if (one) {
    for (const auto& r : PreviewPanel::describe(paths.front())) {
      auto* v = new QLabel(r.second.isEmpty() ? "—" : r.second);
      v->setWordWrap(true);
      v->setTextInteractionFlags(Qt::TextSelectableByMouse);
      auto* l = new QLabel(r.first);
      l->setObjectName("muted");
      dform->addRow(l, v);
    }
  } else {
    dform->addRow(new QLabel("Select a single item to see its details."));
  }
  dv->addLayout(dform);
  dv->addStretch(1);
  tabs->addTab(details, "Details");

  // ---- Security
  auto* sec = new QWidget;
  auto* sv = new QVBoxLayout(sec);
  struct stat st {};
  const bool haveStat = one && ::stat(first.absoluteFilePath().toLocal8Bit().constData(), &st) == 0;
  if (!one) {
    sv->addWidget(new QLabel("Select a single item to see its permissions."));
  } else if (!haveStat) {
    sv->addWidget(new QLabel("The permissions could not be read."));
  } else {
    original_ = st.st_mode & 0777;
    editable_ = st.st_uid == ::geteuid() && !first.isSymLink();
    auto* owner = new QLabel(QString("Owner: %1    Group: %2").arg(first.owner(), first.group()));
    sv->addWidget(owner);
    auto* grid = new QGridLayout;
    const char* cols[] = {"Read", "Write", "Execute"};
    const char* rows[] = {"Owner", "Group", "Others"};
    for (int c = 0; c < 3; ++c) grid->addWidget(new QLabel(cols[c]), 0, c + 1, Qt::AlignCenter);
    for (int r = 0; r < 3; ++r) {
      grid->addWidget(new QLabel(rows[r]), r + 1, 0);
      for (int c = 0; c < 3; ++c) {
        const int bit = r * 3 + c;
        bits_[bit] = new QCheckBox;
        bits_[bit]->setChecked(original_ & (1u << (8 - bit)));
        bits_[bit]->setEnabled(editable_);
        grid->addWidget(bits_[bit], r + 1, c + 1, Qt::AlignCenter);
      }
    }
    sv->addLayout(grid);
    permNote_ = new QLabel(editable_ ? "Changes are applied with chmod when you press Apply." : "Only the owner can change these permissions.");
    permNote_->setObjectName("muted");
    permNote_->setWordWrap(true);
    sv->addWidget(permNote_);
    apply_ = new QPushButton("Apply permissions");
    apply_->setEnabled(false);
    apply_->setVisible(editable_);
    sv->addWidget(apply_, 0, Qt::AlignLeft);
    for (auto* cb : bits_)
      connect(cb, &QCheckBox::toggled, this, [this] { apply_->setEnabled(permissionBits() != original_); });
    connect(apply_, &QPushButton::clicked, this, [this] {
      QString err;
      if (!applyPermissions(&err)) permNote_->setText("Could not change permissions: " + err);
      else permNote_->setText("Permissions updated.");
    });
  }
  sv->addStretch(1);
  tabs->addTab(sec, "Security");

  auto* box = new QDialogButtonBox(QDialogButtonBox::Close, this);
  connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
  root->addWidget(box);

  // Size: measured on a worker thread (folders can be large); files are immediate.
  QPointer<PropertiesDialog> self(this);
  auto flag = cancel_;
  const QStringList list = paths;
  QThreadPool::globalInstance()->start([self, list, flag] {
    quint64 total = 0, files = 0, dirs = 0;
    bool anyDir = false;
    for (const QString& p : list) {
      const QFileInfo fi(p);
      if (fi.isDir() && !fi.isSymLink()) {
        anyDir = true;
        ex::UsageOptions o;
        o.root = p.toStdString();
        o.topChildren = 0;
        ex::UsageReport rep;
        if (ex::measureUsage(o, *flag, rep).isOk()) {
          total += rep.total.apparentBytes;
          files += rep.fileCount;
          dirs += rep.directoryCount;
        }
      } else {
        total += static_cast<quint64>(fi.size());
        ++files;
      }
    }
    const QString txt = (total < 1024 ? human(total) : human(total) + " (" + QLocale().toString(total) + " bytes)");
    QMetaObject::invokeMethod(self.data(), [self, txt, files, dirs, anyDir] {
      if (!self) return;
      self->size_->setText(txt);
      if (anyDir) self->contains_->setText(QString("%1 files, %2 folders").arg(files).arg(dirs > 0 ? dirs - 1 : 0));
      self->sizeDone_ = true;
    }, Qt::QueuedConnection);
  });
}

PropertiesDialog::~PropertiesDialog() { cancel_->store(true); }

QString PropertiesDialog::sizeText() const { return size_ ? size_->text() : QString(); }

bool PropertiesDialog::waitForSize(int timeoutMs) {
  QDeadlineTimer dl(timeoutMs);
  while (!sizeDone_ && !dl.hasExpired()) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  return sizeDone_;
}

unsigned PropertiesDialog::permissionBits() const {
  unsigned m = 0;
  for (int i = 0; i < 9; ++i)
    if (bits_[i] && bits_[i]->isChecked()) m |= 1u << (8 - i);
  return m;
}

void PropertiesDialog::setPermissionBit(int bit, bool on) {
  if (bit >= 0 && bit < 9 && bits_[bit] && editable_) bits_[bit]->setChecked(on);
}

bool PropertiesDialog::applyPermissions(QString* error) {
  if (!editable_ || paths_.size() != 1) {
    if (error) *error = "not the owner";
    return false;
  }
  // Only the nine rwx bits are touched; setuid/setgid/sticky stay as they are.
  struct stat st {};
  const QByteArray p = paths_.front().toLocal8Bit();
  if (::stat(p.constData(), &st) != 0) {
    if (error) *error = "cannot read the file";
    return false;
  }
  const mode_t newMode = (st.st_mode & 07000) | permissionBits();
  if (::chmod(p.constData(), newMode) != 0) {
    if (error) *error = QString::fromLocal8Bit(strerror(errno));
    return false;
  }
  original_ = permissionBits();
  if (apply_) apply_->setEnabled(false);
  return true;
}

}  // namespace screw::explorer_app
