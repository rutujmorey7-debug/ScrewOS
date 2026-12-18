#include "preview_panel.h"

#include <QDir>
#include <QFontDatabase>
#include <QTimer>
#include <QFileInfo>
#include <QGridLayout>
#include <QImageReader>
#include <QLabel>
#include <QLocale>
#include <QMimeDatabase>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QToolButton>
#include <QVBoxLayout>
#include <sys/stat.h>

#include "icon_painter.h"
#include "item_loader.h"
#include "screw/explorer/directory_listing.h"
#include "screw/explorer/file_preview.h"
#include "screw/explorer/zip_archive.h"

namespace screw::explorer_app {
namespace ex = screw::explorer;

namespace {
QString bytesText(qint64 n) {
  const QString human = QString::fromStdString(ex::formatSize(static_cast<std::uint64_t>(n)));
  return n < 1024 ? human : human + " (" + QLocale().toString(n) + " bytes)";
}
QString dateText(const QDateTime& d) { return d.isValid() ? QLocale().toString(d, QLocale::LongFormat) : QString(); }
}  // namespace

QString PreviewPanel::permissionString(const QString& path) {
  struct stat st {};
  if (::lstat(path.toLocal8Bit().constData(), &st) != 0) return {};
  QString s;
  const mode_t m = st.st_mode;
  s += S_ISDIR(m) ? 'd' : (S_ISLNK(m) ? 'l' : '-');
  const char* rwx = "rwxrwxrwx";
  for (int i = 0; i < 9; ++i) s += (m & (1u << (8 - i))) ? rwx[i] : '-';
  return s;
}

QVector<QPair<QString, QString>> PreviewPanel::describe(const QString& path) {
  QVector<QPair<QString, QString>> r;
  const QFileInfo fi(path);
  if (!fi.exists() && !fi.isSymLink()) return r;
  const bool dir = fi.isDir();
  r.append({"Name", fi.fileName().isEmpty() ? path : fi.fileName()});
  r.append({"Item type", typeText(fi.fileName(), dir, fi.suffix().toLower())});
  if (!dir) r.append({"Size", bytesText(fi.size())});
  r.append({"Location", fi.absolutePath()});
  r.append({"Date modified", dateText(fi.lastModified())});
  if (fi.birthTime().isValid()) r.append({"Date created", dateText(fi.birthTime())});
  r.append({"Date accessed", dateText(fi.lastRead())});
  r.append({"Permissions", permissionString(path)});
  r.append({"Owner", fi.owner() + (fi.group().isEmpty() ? QString() : " : " + fi.group())});
  if (fi.isSymLink()) r.append({"Link target", fi.symLinkTarget().isEmpty() ? QString("(broken link)") : fi.symLinkTarget()});
  if (!dir) {
    const QMimeType mt = QMimeDatabase().mimeTypeForFile(fi);
    r.append({"MIME type", mt.name()});
    if (icons::classify(fi.fileName(), false) == icons::FileKind::Image) {
      QImageReader rd(path);
      if (rd.size().isValid()) r.append({"Dimensions", QString("%1 × %2 pixels").arg(rd.size().width()).arg(rd.size().height())});
      const QString fmt = QString::fromLatin1(rd.format()).toUpper();
      if (!fmt.isEmpty()) r.append({"Image format", fmt});
    }
  }
  return r;
}

PreviewPanel::PreviewPanel(QWidget* parent) : QFrame(parent) {
  setObjectName("previewPanel");
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(12, 12, 12, 12);
  root->setSpacing(10);
  auto* head = new QHBoxLayout;
  head->setSpacing(4);
  previewBtn_ = new QToolButton(this);
  previewBtn_->setText("Preview");
  previewBtn_->setCheckable(true);
  previewBtn_->setChecked(true);
  previewBtn_->setObjectName("panelTab");
  detailsBtn_ = new QToolButton(this);
  detailsBtn_->setText("Details");
  detailsBtn_->setCheckable(true);
  detailsBtn_->setObjectName("panelTab");
  head->addWidget(previewBtn_);
  head->addWidget(detailsBtn_);
  head->addStretch(1);
  root->addLayout(head);
  heading_ = new QLabel(this);
  heading_->setObjectName("panelHeading");
  heading_->setWordWrap(true);
  heading_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  root->addWidget(heading_);
  tabs_ = new QStackedWidget(this);
  root->addWidget(tabs_, 1);

  pages_ = new QStackedWidget(tabs_);
  image_ = new QLabel(pages_);
  image_->setAlignment(Qt::AlignCenter);
  text_ = new QPlainTextEdit(pages_);
  text_->setReadOnly(true);
  text_->setLineWrapMode(QPlainTextEdit::NoWrap);
  QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  mono.setPointSizeF(mono.pointSizeF() * 0.92);
  text_->setFont(mono);
  msgPage_ = new QWidget(pages_);
  auto* mv = new QVBoxLayout(msgPage_);
  mv->addStretch(1);
  msgTitle_ = new QLabel(msgPage_);
  msgTitle_->setObjectName("emptyTitle");
  msgTitle_->setAlignment(Qt::AlignCenter);
  msgTitle_->setWordWrap(true);
  msgHint_ = new QLabel(msgPage_);
  msgHint_->setObjectName("muted");
  msgHint_->setAlignment(Qt::AlignCenter);
  msgHint_->setWordWrap(true);
  mv->addWidget(msgTitle_);
  mv->addWidget(msgHint_);
  mv->addStretch(2);
  pages_->addWidget(msgPage_);
  pages_->addWidget(image_);
  pages_->addWidget(text_);
  tabs_->addWidget(pages_);

  auto* scroll = new QScrollArea(tabs_);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  detailsHost_ = new QWidget;
  detailsLayout_ = new QVBoxLayout(detailsHost_);
  detailsLayout_->setContentsMargins(0, 0, 6, 0);
  detailsLayout_->setSpacing(8);
  detailsLayout_->addStretch(1);
  scroll->setWidget(detailsHost_);
  tabs_->addWidget(scroll);

  connect(previewBtn_, &QToolButton::clicked, this, [this] { showTab(0); });
  connect(detailsBtn_, &QToolButton::clicked, this, [this] { showTab(1); });
  showMessage(emptyText_);
  setMinimumWidth(260);
}

PreviewPanel::~PreviewPanel() {
  if (proc_) {
    proc_->disconnect();
    proc_->kill();
    proc_->waitForFinished(500);
  }
  delete tmp_;
}

void PreviewPanel::setTheme(const ExplorerTheme& t) { theme_ = t; }
int PreviewPanel::tab() const { return tabs_->currentIndex(); }
void PreviewPanel::showTab(int i) {
  tabs_->setCurrentIndex(i);
  previewBtn_->setChecked(i == 0);
  detailsBtn_->setChecked(i == 1);
}
void PreviewPanel::setEmptyText(const QString& text) { emptyText_ = text; }
QString PreviewPanel::previewText() const { return text_->toPlainText(); }
QString PreviewPanel::detailValue(const QString& label) const {
  for (const auto& r : rows_)
    if (r.first == label) return r.second;
  return {};
}

void PreviewPanel::showMessage(const QString& title, const QString& hint) {
  msgTitle_->setText(title);
  msgHint_->setText(hint);
  msgHint_->setVisible(!hint.isEmpty());
  pages_->setCurrentWidget(msgPage_);
}

void PreviewPanel::setRows(const QVector<QPair<QString, QString>>& rows) {
  rows_ = rows;
  while (detailsLayout_->count() > 1) {
    QLayoutItem* it = detailsLayout_->takeAt(0);
    if (it->widget()) it->widget()->deleteLater();
    delete it;
  }
  int pos = 0;
  for (const auto& r : rows) {
    auto* box = new QWidget(detailsHost_);
    auto* v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(1);
    auto* k = new QLabel(r.first, box);
    k->setObjectName("muted");
    auto* val = new QLabel(r.second.isEmpty() ? "—" : r.second, box);
    val->setWordWrap(true);
    val->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(k);
    v->addWidget(val);
    detailsLayout_->insertWidget(pos++, box);
  }
}

void PreviewPanel::fitImage() {
  if (src_.isNull()) return;
  const qreal dpr = devicePixelRatioF();
  const QSize box(std::max(80, width() - 28), std::max(80, tabs_->height() - 12));
  QPixmap pm = src_.scaled(QSize(static_cast<int>(box.width() * dpr), static_cast<int>(box.height() * dpr)), Qt::KeepAspectRatio, Qt::SmoothTransformation);
  if (pm.width() > src_.width()) pm = src_;  // never enlarge a small picture
  pm.setDevicePixelRatio(dpr);
  image_->setPixmap(pm);
}

void PreviewPanel::resizeEvent(QResizeEvent* e) {
  QFrame::resizeEvent(e);
  if (kind_ == "image" || kind_ == "pdf") fitImage();
}

void PreviewPanel::clearAll() {
  src_ = QPixmap();
  ++gen_;
  if (proc_) {
    proc_->disconnect();
    proc_->kill();
    proc_->deleteLater();
    proc_ = nullptr;
  }
  image_->clear();
  text_->clear();
}

void PreviewPanel::setPaths(const QStringList& paths) {
  clearAll();
  const int gen = gen_;
  if (paths.isEmpty()) {
    kind_ = "none";
    heading_->setText({});
    setRows({});
    showMessage(emptyText_);
    emit settled();
    return;
  }
  if (paths.size() > 1) {
    kind_ = "multi";
    qint64 total = 0;
    int folders = 0;
    for (const QString& p : paths) {
      const QFileInfo fi(p);
      if (fi.isDir()) ++folders;
      else total += fi.size();
    }
    heading_->setText(QString("%1 items selected").arg(paths.size()));
    setRows({{"Items", QString::number(paths.size())}, {"Folders", QString::number(folders)}, {"Files", QString::number(paths.size() - folders)},
             {"Total size of files", bytesText(total)}, {"Location", QFileInfo(paths.front()).absolutePath()}});
    showMessage(QString("%1 items selected").arg(paths.size()), QString::fromStdString(ex::formatSize(static_cast<std::uint64_t>(total))) + " in files");
    emit settled();
    return;
  }
  const QString path = paths.front();
  const QFileInfo fi(path);
  heading_->setText(fi.fileName().isEmpty() ? path : fi.fileName());
  QVector<QPair<QString, QString>> rows = describe(path);
  if (rows.isEmpty()) {
    kind_ = "error";
    setRows({});
    showMessage("This item no longer exists");
    emit settled();
    return;
  }
  const QString mime = QMimeDatabase().mimeTypeForFile(fi).name();
  if (fi.isDir()) {
    kind_ = "folder";
    int n = 0;
    bool more = false;
    QDir d(path);
    if (fi.isReadable()) {
      const auto list = d.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System | QDir::Hidden);
      n = static_cast<int>(list.size());
      more = false;
    }
    rows.insert(3, {"Items", fi.isReadable() ? QString::number(n) + (more ? "+" : QString()) : QString("(not readable)")});
    setRows(rows);
    image_->setPixmap(icons::fileIcon(icons::FileKind::Folder, {}, 96, theme_.dark, devicePixelRatioF()));
    pages_->setCurrentWidget(image_);
    emit settled();
    return;
  }
  setRows(rows);
  const icons::FileKind fk = icons::classify(fi.fileName(), false);
  if (fk == icons::FileKind::Image) {
    kind_ = "image";
    showMessage("Loading preview…");
    showPixmapAsync(path, gen);
  } else if (mime == "application/pdf") {
    kind_ = "pdf";
    showPdf(path, gen);
  } else if (mime == "application/zip") {
    kind_ = "zip";
    ex::ZipArchive z;
    const auto st = ex::ZipArchive::open(path.toStdString(), z);
    if (!st.isOk()) {
      showMessage("Cannot read this archive", QString::fromStdString(st.message()));
    } else {
      QString t = QString("%1 entries, %2 uncompressed\n\n").arg(z.entries().size()).arg(QString::fromStdString(ex::formatSize(z.totalSize())));
      int shown = 0;
      for (const auto& e : z.entries()) {
        t += QString::fromStdString(e.name) + (e.isDirectory ? QString() : "   " + QString::fromStdString(ex::formatSize(e.size))) + "\n";
        if (++shown >= 200) {
          t += "…\n";
          break;
        }
      }
      text_->setPlainText(t);
      pages_->setCurrentWidget(text_);
    }
    emit settled();
  } else {
    const auto pv = ex::previewFile(path.toStdString());
    if (pv.kind == ex::PreviewKind::Text) {
      kind_ = "text";
      text_->setPlainText(QString::fromStdString(pv.text) + (pv.truncated ? "\n…(file continues)" : QString()));
      pages_->setCurrentWidget(text_);
    } else if (pv.kind == ex::PreviewKind::Empty) {
      kind_ = "text";
      showMessage("This file is empty");
    } else if (pv.kind == ex::PreviewKind::Unreadable || pv.kind == ex::PreviewKind::Special) {
      kind_ = "error";
      showMessage("No preview", QString::fromStdString(pv.note));
    } else {
      kind_ = fk == icons::FileKind::Audio || fk == icons::FileKind::Video ? "unsupported" : "binary";
      showMessage("No preview available", "This kind of file cannot be previewed here. Double-click it to open it with its default app.");
    }
    emit settled();
  }
  probeExtra(path, mime, gen);
}

void PreviewPanel::setArchiveEntry(const QString& archive, const QString& name) {
  clearAll();
  const QString base = name.section('/', -1);
  heading_->setText(base);
  ex::ZipArchive z;
  if (!ex::ZipArchive::open(archive.toStdString(), z).isOk()) {
    kind_ = "error";
    showMessage("Cannot read this archive");
    return;
  }
  const ex::ZipEntry* e = z.find(name.toStdString());
  if (!e) {
    kind_ = "error";
    showMessage("Entry not found");
    return;
  }
  QVector<QPair<QString, QString>> rows = {{"Name", base}, {"Item type", typeText(base, e->isDirectory, QFileInfo(base).suffix().toLower())}, {"Archive", archive}, {"Path in archive", name}};
  if (!e->isDirectory) {
    rows.append({"Size", bytesText(static_cast<qint64>(e->size))});
    rows.append({"Compressed size", bytesText(static_cast<qint64>(e->compressedSize))});
  }
  if (e->modified > 0) rows.append({"Date modified", dateText(QDateTime::fromSecsSinceEpoch(e->modified))});
  setRows(rows);
  if (e->isDirectory) {
    kind_ = "folder";
    showMessage("Folder in archive");
    return;
  }
  std::string blob, err;
  const auto fk = icons::classify(base, false);
  if (fk == icons::FileKind::Image && e->size < 20u * 1024 * 1024 && z.readEntry(name.toStdString(), 20u * 1024 * 1024, blob, err)) {
    QImage img;
    img.loadFromData(reinterpret_cast<const uchar*>(blob.data()), static_cast<uint>(blob.size()));
    if (!img.isNull()) {
      kind_ = "image";
      rows_.append({"Dimensions", QString("%1 × %2 pixels").arg(img.width()).arg(img.height())});
      setRows(rows_);
      src_ = QPixmap::fromImage(img);
      fitImage();
      pages_->setCurrentWidget(image_);
      return;
    }
  }
  if (e->size > 0 && z.readEntry(name.toStdString(), 64 * 1024, blob, err) && ex::looksLikeText(blob)) {
    kind_ = "text";
    text_->setPlainText(QString::fromStdString(blob));
    pages_->setCurrentWidget(text_);
    return;
  }
  kind_ = "binary";
  showMessage("No preview available", "Extract the file to open it.");
}

void PreviewPanel::showPixmapAsync(const QString& path, int gen) {
  QPointer<PreviewPanel> self(this);
  const qreal dpr = devicePixelRatioF();
  const int target = static_cast<int>(420 * dpr);
  QThreadPool::globalInstance()->start([self, path, gen, target, dpr] {
    QImageReader r(path);
    r.setAutoTransform(true);
    r.setAllocationLimit(256);
    const QSize s = r.size();
    if (s.isValid() && (s.width() > target || s.height() > target)) r.setScaledSize(s.scaled(target, target, Qt::KeepAspectRatio));
    QImage img = r.read();
    const QString err = r.errorString();
    QMetaObject::invokeMethod(self.data(), [self, gen, img, err, dpr] {
      if (!self || self->gen_ != gen) return;
      if (img.isNull()) {
        self->showMessage("Cannot show this picture", err);
      } else {
        self->src_ = QPixmap::fromImage(img);
        (void)dpr;
        self->fitImage();
        self->pages_->setCurrentWidget(self->image_);
      }
      emit self->settled();
    }, Qt::QueuedConnection);
  });
}

void PreviewPanel::showPdf(const QString& path, int gen) {
  const QString tool = QStandardPaths::findExecutable("pdftoppm");
  if (tool.isEmpty()) {
    showMessage("PDF preview is not available", "Install poppler-utils (pdftoppm) to see the first page here.");
    emit settled();
    return;
  }
  delete tmp_;
  tmp_ = new QTemporaryDir;
  showMessage("Loading preview…");
  auto* p = new QProcess(this);
  proc_ = p;
  const QString outBase = tmp_->path() + "/page";
  connect(p, &QProcess::finished, this, [this, p, gen, outBase] {
    if (proc_ == p) proc_ = nullptr;
    p->deleteLater();
    if (gen != gen_) return;
    QPixmap pm(outBase + ".png");
    if (pm.isNull()) {
      showMessage("Cannot render this PDF", "It may be encrypted or damaged.");
    } else {
      src_ = pm;
      fitImage();
      pages_->setCurrentWidget(image_);
    }
    emit settled();
  });
  connect(p, &QProcess::errorOccurred, this, [this, p, gen](QProcess::ProcessError) {
    if (gen == gen_ && p->state() == QProcess::NotRunning) {
      showMessage("Cannot render this PDF");
      emit settled();
    }
  });
  p->start(tool, {"-png", "-r", "70", "-f", "1", "-l", "1", "-singlefile", path, outBase});
  QTimer::singleShot(10000, p, [p] { if (p->state() != QProcess::NotRunning) p->kill(); });
}

void PreviewPanel::probeExtra(const QString& path, const QString& mime, int gen) {
  // Page count of PDFs and the length of audio/video come from the real tools, when they are installed; otherwise the row is absent.
  const bool pdf = mime == "application/pdf";
  const bool media = mime.startsWith("audio/") || mime.startsWith("video/");
  if (!pdf && !media) return;
  const QString tool = QStandardPaths::findExecutable(pdf ? "pdfinfo" : "ffprobe");
  if (tool.isEmpty()) return;
  auto* p = new QProcess(this);
  connect(p, &QProcess::finished, this, [this, p, gen, pdf] {
    p->deleteLater();
    if (gen != gen_) return;
    const QString out = QString::fromUtf8(p->readAllStandardOutput());
    if (pdf) {
      for (const QString& line : out.split('\n'))
        if (line.startsWith("Pages:")) {
          rows_.append({"Pages", line.mid(6).trimmed()});
          break;
        }
    } else {
      bool ok = false;
      const double secs = out.trimmed().toDouble(&ok);
      if (ok) {
        const int t = static_cast<int>(secs + 0.5);
        rows_.append({"Duration", QString("%1:%2:%3").arg(t / 3600).arg((t / 60) % 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'))});
      }
    }
    setRows(rows_);
  });
  QTimer::singleShot(5000, p, [p] { if (p->state() != QProcess::NotRunning) p->kill(); });
  if (pdf) p->start(tool, {path});
  else p->start(tool, {"-v", "error", "-show_entries", "format=duration", "-of", "default=noprint_wrappers=1:nokey=1", path});
}

}  // namespace screw::explorer_app
