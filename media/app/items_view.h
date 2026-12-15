#pragma once
// Grid (covers / video thumbnails) and table views over a list of media items.
#include <QAbstractListModel>
#include <QListView>
#include <QStyledItemDelegate>
#include <QTableWidget>

#include "env.h"

namespace screw::media_ui {

/// A card: artwork (album cover or video thumbnail), title and a second line. Used for Home sections, Albums and Videos.
struct Card {
  QString title, subtitle;
  QString key;         ///< stable id (album key or file path)
  QString filePath;    ///< a file to take the artwork from
  QStringList paths;   ///< what plays when the card is activated
  bool video = false;
  double progress = -1;  ///< 0..1 resume progress for videos, -1 = none
};

class CardModel : public QAbstractListModel {
  Q_OBJECT
 public:
  explicit CardModel(Env& e, QObject* parent = nullptr) : QAbstractListModel(parent), env_(e) {}
  void setCards(const QList<Card>& c);
  const Card& card(int row) const { return cards_[row]; }
  int rowCount(const QModelIndex& = {}) const override { return static_cast<int>(cards_.size()); }
  QVariant data(const QModelIndex& idx, int role) const override;
  QPixmap art(int row, int width, qreal dpr) const;

 private:
  Env& env_;
  QList<Card> cards_;
};

class CardGrid : public QListView {
  Q_OBJECT
 public:
  CardGrid(Env& e, int cardWidth, QWidget* parent = nullptr);
  void setCards(const QList<Card>& c);
  int count() const { return model_->rowCount(); }
  /// Makes the view exactly tall enough for `rows` rows at the current width (for single-row Home sections).
  void fitRows(int rows);
  const Card& cardAt(const QModelIndex& i) const { return model_->card(i.row()); }

 signals:
  void activated(const screw::media_ui::Card& card);
  void contextRequested(const screw::media_ui::Card& card, const QPoint& globalPos);

 protected:
  void resizeEvent(QResizeEvent* e) override;

 private:
  Env& env_;
  CardModel* model_;
  int cardW_, rows_ = 0;
};

/// Songs table: heart, title, artist, album, duration.
class SongTable : public QTableWidget {
  Q_OBJECT
 public:
  explicit SongTable(Env& e, QWidget* parent = nullptr);
  void setItems(const QList<media::MediaItem>& items, bool showHeart = true);
  QStringList paths() const;
  QStringList selectedPaths() const;
  QString pathAt(int row) const;
  void markPlaying(const QString& path);

 signals:
  void playRequested(int row);
  void contextRequested(const QPoint& globalPos);

 private:
  Env& env_;
  QString playing_;
};

}  // namespace screw::media_ui
Q_DECLARE_METATYPE(screw::media_ui::Card)
