#pragma once
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "items_view.h"

namespace screw::media_ui {

class HomePage : public Page {
  Q_OBJECT
 public:
  explicit HomePage(Env& e, QWidget* parent = nullptr);
  void refresh() override;

 private:
  QWidget* body_ = nullptr;
  QVBoxLayout* col_;
};

class MusicPage : public Page {
  Q_OBJECT
 public:
  explicit MusicPage(Env& e, QWidget* parent = nullptr);
  void refresh() override;
  void focusSearch() { search_->setFocus(); search_->selectAll(); }

 private:
  QLineEdit* search_;
  QComboBox* sort_;
  QPushButton *songsBtn_, *albumsBtn_, *clearAlbum_;
  QStackedWidget* stack_;
  SongTable* table_;
  CardGrid* albums_;
  QLabel* count_;
  QString albumFilter_, albumName_;
  bool albumsView_ = false;
};

class VideosPage : public Page {
  Q_OBJECT
 public:
  explicit VideosPage(Env& e, QWidget* parent = nullptr);
  void refresh() override;
  void focusSearch() { search_->setFocus(); search_->selectAll(); }

 private:
  QLineEdit* search_;
  QComboBox* sort_;
  QStackedWidget* stack_;
  CardGrid* grid_;
  QLabel* count_;
  QStringList visible_;
};

class PlaylistsPage : public Page {
  Q_OBJECT
 public:
  explicit PlaylistsPage(Env& e, QWidget* parent = nullptr);
  void refresh() override;
  void createNew();

 private:
  QListWidget* list_;
  QLabel *title_, *info_;
  SongTable* table_;
  QPushButton *play_, *shuffle_, *rename_, *delete_;
  QStackedWidget* right_;
  QString current() const;
};

class SettingsPage : public Page {
  Q_OBJECT
 public:
  SettingsPage(Env& e, std::function<void()> applyTheme, QWidget* parent = nullptr);
  void refresh() override;

 private:
  std::function<void()> applyTheme_;
  QWidget* body_ = nullptr;
  QVBoxLayout* col_;
  QLabel* scanStatus_ = nullptr;
  void build();
};

}  // namespace screw::media_ui
