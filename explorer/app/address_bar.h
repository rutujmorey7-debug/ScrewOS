#pragma once

#include <QFrame>
#include <QVector>

#include "explorer_state.h"
#include "explorer_theme.h"

class QHBoxLayout;
class QLineEdit;
class QToolButton;
class QStringListModel;
class QCompleter;

namespace screw::explorer_app {

/// Breadcrumb address bar: each segment navigates, each chevron lists the sub-folders of that segment; clicking the empty part (or Ctrl+L /
/// F4) turns it into a text field that accepts a path, with completion.
class AddressBar : public QFrame {
  Q_OBJECT
 public:
  explicit AddressBar(QWidget* parent = nullptr);
  void setTheme(const ExplorerTheme& t);
  void setLocation(const Location& loc);
  void beginEdit();
  bool editing() const;
  QLineEdit* editor() const { return edit_; }
  /// Segment titles currently shown (tests), including the "…" overflow entry when present.
  QStringList crumbTitles() const;
  /// Clicks the n-th visible segment (tests).
  void clickCrumb(int n);
  QStringList subfolderNames(const QString& dir) const;

 signals:
  void locationRequested(const screw::explorer_app::Location& loc);
  void textSubmitted(const QString& text);

 protected:
  void resizeEvent(QResizeEvent* e) override;
  void mousePressEvent(QMouseEvent* e) override;
  bool eventFilter(QObject* o, QEvent* e) override;

 private:
  struct Crumb {
    QString text;
    Location loc;
    QString folder;  ///< Real folder whose sub-folders the chevron lists; empty = no chevron.
  };
  void rebuild();
  void endEdit(bool submit);
  void showChildren(const Crumb& c, QWidget* anchor);

  ExplorerTheme theme_;
  Location loc_;
  QVector<Crumb> crumbs_;
  QWidget* crumbHost_;
  QHBoxLayout* crumbLayout_;
  QLineEdit* edit_;
  QStringListModel* completions_;
  QCompleter* completer_;
  QStringList visibleTitles_;
  QVector<QToolButton*> buttons_;
};

}  // namespace screw::explorer_app
