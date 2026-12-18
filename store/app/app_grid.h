#pragma once

#include <QAbstractListModel>
#include <QJsonArray>
#include <QListView>
#include <QStyledItemDelegate>

#include "store_common.h"

namespace screw::store_ui {

class AppModel : public QAbstractListModel {
  Q_OBJECT
 public:
  explicit AppModel(Ctx& c, QObject* p = nullptr) : QAbstractListModel(p), ctx_(c) {}
  void setItems(const QJsonArray& a);
  int rowCount(const QModelIndex& p = {}) const override { return p.isValid() ? 0 : static_cast<int>(items_.size()); }
  QVariant data(const QModelIndex& i, int role) const override;
  QJsonObject at(int row) const { return items_.at(row).toObject(); }
  QString state(const QJsonObject& o) const;  ///< "Installed 1.2.3" / "Update available" / "System app" / "Not available" / ""
  Ctx& ctx() { return ctx_; }

 private:
  Ctx& ctx_;
  QJsonArray items_;
};

class CardDelegate : public QStyledItemDelegate {
 public:
  CardDelegate(AppModel* m, QObject* p) : QStyledItemDelegate(p), model_(m) {}
  void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override;
  QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {230, 112}; }
  bool dark = false;

 private:
  AppModel* model_;
};

/// A wrapping grid of application cards. Click or Enter opens the details; right click gives Install/Open/Copy id.
class AppGrid : public QListView {
  Q_OBJECT
 public:
  explicit AppGrid(Ctx& c, QWidget* parent = nullptr);
  void setItems(const QJsonArray& a);
  int count() const { return model_->rowCount(); }
  /// Fit the height to the content (used when embedded in a scrolling page).
  void fitHeight();

 protected:
  void resizeEvent(QResizeEvent* e) override;

 private:
  Ctx& ctx_;
  AppModel* model_;
  bool fit_ = false;
};

}  // namespace screw::store_ui
