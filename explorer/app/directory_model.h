#pragma once

#include <QAbstractTableModel>

#include <vector>

#include "screw/explorer/directory_listing.h"

namespace screw::explorer_app {

/// Table model over screw::explorer::Listing (read-only; changes go through file_operations).
class DirectoryModel : public QAbstractTableModel {
  Q_OBJECT
 public:
  enum Column { NameColumn, SizeColumn, ModifiedColumn, PermissionsColumn, OwnerColumn, ColumnCount };

  explicit DirectoryModel(QObject* parent = nullptr);

  /// Loads `path`. Returns an empty string on success, or the error to show the user.
  QString load(const QString& path, bool showHidden);
  const screw::explorer::Listing& listing() const { return listing_; }
  const screw::explorer::FileEntry* entryAt(int row) const;

  int rowCount(const QModelIndex& parent = {}) const override;
  int columnCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
  void sort(int column, Qt::SortOrder order) override;

 private:
  screw::explorer::Listing listing_;
  screw::explorer::ListOptions options_;
  QString path_;
};

}  // namespace screw::explorer_app
