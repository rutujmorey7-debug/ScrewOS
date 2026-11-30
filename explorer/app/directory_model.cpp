#include "directory_model.h"

#include <QApplication>
#include <QStyle>

#include <QDateTime>
#include <QFont>

namespace screw::explorer_app {

using screw::explorer::FileEntry;

DirectoryModel::DirectoryModel(QObject* parent) : QAbstractTableModel(parent) {}

QString DirectoryModel::load(const QString& path, bool showHidden) {
  screw::explorer::Listing fresh;
  options_.showHidden = showHidden;
  const auto status = screw::explorer::listDirectory(path.toStdString(), options_, fresh);
  if (!status.isOk()) return QString::fromStdString(status.message());
  beginResetModel();
  listing_ = std::move(fresh);
  path_ = path;
  endResetModel();
  return {};
}

const FileEntry* DirectoryModel::entryAt(int row) const {
  return row >= 0 && static_cast<std::size_t>(row) < listing_.entries.size() ? &listing_.entries[static_cast<std::size_t>(row)]
                                                                              : nullptr;
}

int DirectoryModel::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : static_cast<int>(listing_.entries.size());
}
int DirectoryModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : ColumnCount; }

QVariant DirectoryModel::data(const QModelIndex& index, int role) const {
  const FileEntry* e = entryAt(index.row());
  if (e == nullptr) return {};
  if (role == Qt::DisplayRole) {
    switch (index.column()) {
      case NameColumn:
        return QString::fromStdString(e->name) + (e->isEnterable() && e->type != screw::core::FileType::Symlink ? "/" : "");
      case SizeColumn:
        if (e->inspectFailed) return QStringLiteral("?");
        return e->sizeIsMeaningful ? QString::fromStdString(screw::explorer::formatSize(e->sizeBytes)) : QStringLiteral("—");
      case ModifiedColumn:
        return e->inspectFailed ? QString()
                                : QDateTime::fromSecsSinceEpoch(std::chrono::duration_cast<std::chrono::seconds>(
                                                                    e->modified.time_since_epoch()).count())
                                      .toString("yyyy-MM-dd HH:mm");
      case PermissionsColumn:
        return QString::fromStdString(e->modeString);
      case OwnerColumn:
        return QString::fromStdString(e->owner.empty() ? std::to_string(e->uid) : e->owner);
      default:
        return {};
    }
  }
  if (role == Qt::DecorationRole && index.column() == NameColumn) {
    const QStyle* st = QApplication::style();
    return st->standardIcon(e->isEnterable() ? QStyle::SP_DirIcon : QStyle::SP_FileIcon);
  }
  if (role == Qt::ToolTipRole && index.column() == NameColumn) {
    QString tip = QString::fromStdString(e->path);
    if (e->type == screw::core::FileType::Symlink) {
      tip += QString("\n→ ") + QString::fromStdString(e->symlinkTarget) + (e->symlinkBroken ? "  (broken link)" : "");
    }
    if (e->inspectFailed) tip += "\nCould not read this entry's details (permission denied?)";
    return tip;
  }
  if (role == Qt::TextAlignmentRole && index.column() == SizeColumn) return QVariant(Qt::AlignRight | Qt::AlignVCenter);
  if (role == Qt::FontRole && e->type == screw::core::FileType::Symlink && index.column() == NameColumn) {
    QFont f;
    f.setItalic(true);
    return f;
  }
  return {};
}

QVariant DirectoryModel::headerData(int section, Qt::Orientation orientation, int role) const {
  if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
  static const char* names[] = {"Name", "Size", "Modified", "Permissions", "Owner"};
  return section >= 0 && section < ColumnCount ? QVariant(names[section]) : QVariant();
}

void DirectoryModel::sort(int column, Qt::SortOrder order) {
  using screw::explorer::SortKey;
  options_.sortKey = column == SizeColumn ? SortKey::Size : column == ModifiedColumn ? SortKey::Modified : SortKey::Name;
  options_.ascending = order == Qt::AscendingOrder;
  beginResetModel();
  screw::explorer::sortEntries(listing_.entries, options_);
  endResetModel();
}

}  // namespace screw::explorer_app
