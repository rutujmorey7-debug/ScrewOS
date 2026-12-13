#include "transfer.h"

#include <QApplication>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QLabel>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>

#include "screw/explorer/directory_listing.h"
#include "screw/explorer/trash_bin.h"
#include "screw/explorer/zip_archive.h"

namespace screw::explorer_app {
namespace ex = screw::explorer;

namespace {
QStringList toQ(const std::vector<std::string>& v) {
  QStringList l;
  for (const auto& s : v) l << QString::fromStdString(s);
  return l;
}
std::vector<std::string> toStd(const QStringList& l) {
  std::vector<std::string> v;
  for (const QString& s : l) v.push_back(s.toStdString());
  return v;
}

TransferResult runJob(int id, const TransferJob& job, const std::atomic<bool>& cancel, const std::function<void(quint64, quint64, quint64, quint64, const QString&)>& report) {
  TransferResult r;
  r.id = id;
  r.job = job;
  const auto src = toStd(job.sources);
  auto fill = [&](const ex::OperationResult& o) {
    r.cancelled = o.cancelled;
    r.done = o.itemsDone;
    r.skipped = o.itemsSkipped;
    r.errors = toQ(o.errors);
    r.created = toQ(o.created);
  };
  ex::OperationOptions opt;
  opt.conflict = job.conflict;
  opt.cancel = &cancel;
  opt.progress = [&](const ex::Progress& p) { report(p.bytesDone, p.bytesTotal, p.itemsDone, p.itemsTotal, QString::fromStdString(p.current)); };
  switch (job.kind) {
    case TransferJob::Copy: fill(ex::copyItems(src, job.destination.toStdString(), opt)); break;
    case TransferJob::Move: fill(ex::moveItems(src, job.destination.toStdString(), opt)); break;
    case TransferJob::Trash: fill(ex::trashItems(src, opt)); break;
    case TransferJob::Delete: fill(ex::deletePermanently(src, opt)); break;
    case TransferJob::Extract: {
      ex::ZipArchive z;
      const auto st = ex::ZipArchive::open(job.archive.toStdString(), z);
      if (!st.isOk()) {
        r.errors << QString::fromStdString(st.message());
        break;
      }
      const auto res = z.extract(src, job.destination.toStdString(), job.overwrite, &cancel, [&](const ex::ZipProgress& p) { report(p.bytesDone, p.bytesTotal, p.itemsDone, p.itemsTotal, QString::fromStdString(p.current)); });
      r.cancelled = res.cancelled;
      r.done = res.filesDone;
      r.skipped = res.skipped;
      r.errors = toQ(res.errors);
      r.created = toQ(res.created);
      break;
    }
    case TransferJob::Compress: {
      const auto res = ex::createZip(src, job.destination.toStdString(), &cancel, [&](const ex::ZipProgress& p) { report(p.bytesDone, p.bytesTotal, p.itemsDone, p.itemsTotal, QString::fromStdString(p.current)); });
      r.cancelled = res.cancelled;
      r.done = res.files;
      r.errors = toQ(res.errors);
      if (res.ok()) r.created << job.destination;
      break;
    }
    case TransferJob::Restore:
    case TransferJob::DeleteFromTrash:
    case TransferJob::EmptyTrash: {
      if (job.kind == TransferJob::EmptyTrash) {
        fill(ex::emptyTrash());
        break;
      }
      std::vector<ex::TrashEntry> chosen;
      for (const auto& t : ex::listTrash())
        if (job.sources.contains(QString::fromStdString(t.storedName))) chosen.push_back(t);
      fill(job.kind == TransferJob::Restore ? ex::restoreFromTrash(chosen, job.conflict) : ex::deleteFromTrash(chosen));
      break;
    }
  }
  return r;
}
}  // namespace

TransferManager::TransferManager(QObject* parent) : QObject(parent) { qRegisterMetaType<TransferResult>("screw::explorer_app::TransferResult"); }
TransferManager::~TransferManager() {
  // A worker may still run; cancel and wait so nothing touches a dead object.
  cancelAll();
  waitIdle(5000);
}

int TransferManager::start(const TransferJob& job) {
  const int id = nextId_++;
  Active a;
  a.cancel = std::make_shared<std::atomic<bool>>(false);
  a.job = job;
  active_.insert(id, a);
  emit started(id, job.title);
  QPointer<TransferManager> self(this);
  auto flag = a.cancel;
  QThreadPool::globalInstance()->start([self, id, job, flag] {
    QElapsedTimer last;
    last.start();
    auto report = [&](quint64 bd, quint64 bt, quint64 di, quint64 ti, const QString& cur) {
      if (last.elapsed() < 60 && bd < bt) return;  // at most ~16 UI updates a second
      last.restart();
      QMetaObject::invokeMethod(self.data(), [self, id, bd, bt, di, ti, cur] { if (self) emit self->progress(id, bd, bt, di, ti, cur); }, Qt::QueuedConnection);
    };
    TransferResult res = runJob(id, job, *flag, report);
    QMetaObject::invokeMethod(self.data(), [self, id, res] {
      if (!self) return;
      self->active_.remove(id);
      emit self->finished(res);
    }, Qt::QueuedConnection);
  });
  return id;
}

void TransferManager::cancel(int id) {
  const auto it = active_.find(id);
  if (it != active_.end()) it->cancel->store(true);
}
void TransferManager::cancelAll() {
  for (auto& a : active_) a.cancel->store(true);
}
bool TransferManager::waitIdle(int timeoutMs) {
  QDeadlineTimer dl(timeoutMs);
  while (!active_.isEmpty() && !dl.hasExpired()) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  return active_.isEmpty();
}

// ---------------------------------------------------------------- panel
struct TransferPanel::Row {
  QWidget* box = nullptr;
  QLabel* title = nullptr;
  QLabel* detail = nullptr;
  QProgressBar* bar = nullptr;
  QPushButton* cancel = nullptr;
  QElapsedTimer clock;
  quint64 lastBytes = 0;
  double speed = 0;
  qint64 lastMs = 0;
};

QString TransferPanel::formatEta(double s) {
  if (s < 0 || s > 86400 * 7) return "—";
  const int t = static_cast<int>(s + 0.5);
  if (t < 60) return QString("%1 s").arg(t);
  if (t < 3600) return QString("%1 min %2 s").arg(t / 60).arg(t % 60);
  return QString("%1 h %2 min").arg(t / 3600).arg((t % 3600) / 60);
}

TransferPanel::TransferPanel(TransferManager* mgr, QWidget* parent) : QWidget(parent, Qt::Tool | Qt::WindowStaysOnTopHint), mgr_(mgr) {
  setObjectName("transferPanel");
  setWindowTitle("File transfers");
  setMinimumWidth(380);
  list_ = new QVBoxLayout(this);
  list_->setContentsMargins(12, 12, 12, 12);
  list_->setSpacing(10);
  showTimer_ = new QTimer(this);
  showTimer_->setSingleShot(true);
  showTimer_->setInterval(500);  // quick operations never flash a window
  connect(showTimer_, &QTimer::timeout, this, [this] { refreshVisibility(); });
  connect(mgr, &TransferManager::started, this, &TransferPanel::onStarted);
  connect(mgr, &TransferManager::progress, this, &TransferPanel::onProgress);
  connect(mgr, &TransferManager::finished, this, &TransferPanel::onFinished);
}

void TransferPanel::onStarted(int id, const QString& title) {
  auto* r = new Row;
  r->box = new QWidget(this);
  r->box->setObjectName("transferRow");
  auto* v = new QVBoxLayout(r->box);
  v->setContentsMargins(0, 0, 0, 0);
  v->setSpacing(4);
  auto* top = new QHBoxLayout;
  r->title = new QLabel(title, r->box);
  r->title->setWordWrap(true);
  r->cancel = new QPushButton("Cancel", r->box);
  r->cancel->setObjectName("transferCancel");
  top->addWidget(r->title, 1);
  top->addWidget(r->cancel);
  r->bar = new QProgressBar(r->box);
  r->bar->setTextVisible(false);
  r->bar->setRange(0, 0);  // busy until the first progress report
  r->detail = new QLabel("Starting…", r->box);
  r->detail->setObjectName("muted");
  v->addLayout(top);
  v->addWidget(r->bar);
  v->addWidget(r->detail);
  list_->addWidget(r->box);
  r->clock.start();
  rows_.insert(id, r);
  connect(r->cancel, &QPushButton::clicked, this, [this, id] { mgr_->cancel(id); });
  showTimer_->start();
}

void TransferPanel::onProgress(int id, quint64 bd, quint64 bt, quint64 di, quint64 ti, const QString& cur) {
  Row* r = rows_.value(id, nullptr);
  if (!r) return;
  if (bt > 0) {
    r->bar->setRange(0, 1000);
    r->bar->setValue(static_cast<int>(1000.0 * static_cast<double>(bd) / static_cast<double>(bt)));
  } else if (ti > 0) {
    r->bar->setRange(0, 1000);
    r->bar->setValue(static_cast<int>(1000.0 * static_cast<double>(di) / static_cast<double>(ti)));
  }
  const qint64 now = r->clock.elapsed();
  if (now - r->lastMs >= 400) {
    const double inst = static_cast<double>(bd - std::min(bd, r->lastBytes)) / (static_cast<double>(now - r->lastMs) / 1000.0);
    r->speed = r->speed == 0 ? inst : r->speed * 0.6 + inst * 0.4;
    r->lastBytes = bd;
    r->lastMs = now;
  }
  QString d = QString("%1 of %2 items").arg(di).arg(ti);
  if (bt > 0) {
    d += "  ·  " + QString::fromStdString(ex::formatSize(bd)) + " of " + QString::fromStdString(ex::formatSize(bt));
    if (r->speed > 1) d += "  ·  " + QString::fromStdString(ex::formatSize(static_cast<std::uint64_t>(r->speed))) + "/s  ·  " + formatEta(static_cast<double>(bt - bd) / r->speed) + " left";
  }
  r->detail->setText(d);
  r->detail->setToolTip(cur);
}

void TransferPanel::onFinished(const TransferResult& res) {
  if (Row* r = rows_.take(res.id)) {
    list_->removeWidget(r->box);
    r->box->deleteLater();
    delete r;
  }
  refreshVisibility();
}

void TransferPanel::refreshVisibility() {
  if (rows_.isEmpty()) {
    hide();
    return;
  }
  if (!showTimer_->isActive() && !isVisible()) {
    adjustSize();
    show();
    raise();
  }
}

}  // namespace screw::explorer_app
