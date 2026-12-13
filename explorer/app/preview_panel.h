#pragma once

#include <QFrame>
#include <QPixmap>
#include <QPair>
#include <QVector>

#include "explorer_theme.h"

class QLabel;
class QPlainTextEdit;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;
class QTemporaryDir;
class QProcess;

namespace screw::explorer_app {

/// What the panel shows for the selection: a rendered preview (picture, text, first PDF page, ZIP contents, folder summary) on the
/// "Preview" tab, and a "Details" tab with facts read from the file system and the file itself.
class PreviewPanel : public QFrame {
  Q_OBJECT
 public:
  explicit PreviewPanel(QWidget* parent = nullptr);
  ~PreviewPanel() override;
  void setTheme(const ExplorerTheme& t);
  /// Selection of real files / folders. Empty = show `emptyText`.
  void setPaths(const QStringList& paths);
  /// A file inside a ZIP archive (read from the archive, never extracted).
  void setArchiveEntry(const QString& archive, const QString& entryName);
  void setEmptyText(const QString& text);
  void showTab(int index);  ///< 0 Preview, 1 Details
  int tab() const;

  /// "none", "multi", "image", "text", "pdf", "zip", "folder", "binary", "unsupported", "error".
  QString kind() const { return kind_; }
  QVector<QPair<QString, QString>> detailRows() const { return rows_; }
  QString detailValue(const QString& label) const;
  QString previewText() const;

  /// Facts about one path, computed synchronously (no PDF / media probing): used by the Details tab and by the Properties dialog.
  static QVector<QPair<QString, QString>> describe(const QString& path);
  static QString permissionString(const QString& path);

 signals:
  void settled();  ///< The asynchronous part of the current preview finished.

 protected:
  void resizeEvent(QResizeEvent* e) override;

 private:
  void clearAll();
  void showPixmapAsync(const QString& path, int gen);
  void showPdf(const QString& path, int gen);
  void setRows(const QVector<QPair<QString, QString>>& rows);
  void showMessage(const QString& title, const QString& hint = {});
  void fitImage();
  void probeExtra(const QString& path, const QString& mime, int gen);

  ExplorerTheme theme_;
  QToolButton *previewBtn_, *detailsBtn_;
  QStackedWidget *tabs_, *pages_;
  QLabel* image_;
  QPlainTextEdit* text_;
  QLabel *msgTitle_, *msgHint_, *heading_;
  QWidget* msgPage_;
  QWidget* detailsHost_;
  QVBoxLayout* detailsLayout_;
  QPixmap src_;  ///< Full-size picture shown on the Preview tab; scaled to the panel width.
  QVector<QPair<QString, QString>> rows_;
  QString kind_ = "none", emptyText_ = "Select a file to preview it.";
  int gen_ = 0;
  QTemporaryDir* tmp_ = nullptr;
  QProcess* proc_ = nullptr;
};

}  // namespace screw::explorer_app
