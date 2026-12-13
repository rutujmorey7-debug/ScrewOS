#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QWidget>
#include <atomic>
#include <memory>

#include "screw/explorer/file_operations.h"

class QVBoxLayout;
class QTimer;

namespace screw::explorer_app {

struct TransferJob {
  enum Kind { Copy, Move, Trash, Delete, Extract, Compress, Restore, EmptyTrash, DeleteFromTrash };
  Kind kind = Copy;
  QStringList sources;      ///< Real paths; Extract: entry names inside the archive; Restore/DeleteFromTrash: stored names.
  QString destination;      ///< Folder (Copy, Move, Extract) or archive file (Compress).
  QString archive;          ///< Extract: the archive.
  screw::explorer::ConflictPolicy conflict = screw::explorer::ConflictPolicy::Fail;
  bool overwrite = false;   ///< Extract
  QString title;            ///< "Copying 3 items to Documents"
};

struct TransferResult {
  int id = 0;
  TransferJob job;
  bool cancelled = false;
  quint64 done = 0, skipped = 0;
  QStringList errors;
  QStringList created;
  bool ok() const { return errors.isEmpty() && !cancelled; }
};

/// Runs file operations on worker threads (never on the UI thread) and reports progress. A job owns its cancel flag.
class TransferManager : public QObject {
  Q_OBJECT
 public:
  explicit TransferManager(QObject* parent = nullptr);
  ~TransferManager() override;
  /// Starts a job and returns its id.
  int start(const TransferJob& job);
  void cancel(int id);
  void cancelAll();
  int activeCount() const { return static_cast<int>(active_.size()); }
  /// Blocks (processing events) until every job has finished; for tests and window close.
  bool waitIdle(int timeoutMs);

 signals:
  void started(int id, const QString& title);
  void progress(int id, quint64 bytesDone, quint64 bytesTotal, quint64 itemsDone, quint64 itemsTotal, const QString& current);
  void finished(const screw::explorer_app::TransferResult& result);

 private:
  struct Active {
    std::shared_ptr<std::atomic<bool>> cancel;
    TransferJob job;
  };
  QHash<int, Active> active_;
  int nextId_ = 1;
};

/// Floating "transfers" panel: one row per running job with progress, speed, remaining time and a cancel button. Shows itself when a job runs
/// longer than a moment and hides when all are done.
class TransferPanel : public QWidget {
  Q_OBJECT
 public:
  TransferPanel(TransferManager* mgr, QWidget* parent = nullptr);
  int rowCount() const { return static_cast<int>(rows_.size()); }
  static QString formatEta(double seconds);

 private:
  struct Row;
  void onStarted(int id, const QString& title);
  void onProgress(int id, quint64 bd, quint64 bt, quint64 id_, quint64 it, const QString& cur);
  void onFinished(const TransferResult& r);
  void refreshVisibility();

  TransferManager* mgr_;
  QVBoxLayout* list_;
  QHash<int, Row*> rows_;
  QTimer* showTimer_;
};

}  // namespace screw::explorer_app
Q_DECLARE_METATYPE(screw::explorer_app::TransferResult)
