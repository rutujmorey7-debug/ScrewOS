#pragma once
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QProgressBar>
#include <QStackedWidget>
#include <QStringListModel>
#include <QTabBar>
#include <QToolButton>
#include <QUrl>
#include <QWebEngineProfile>

namespace screwb {

class BrowserApp;
class WebView;
class KrySchemeHandler;

/// Rounded address field: lock/status icon, text, bookmark star. Emits submitted(text) on Enter or when a suggestion is chosen.
class AddressBar : public QFrame {
  Q_OBJECT
 public:
  explicit AddressBar(QWidget* parent = nullptr);
  QLineEdit* edit() { return edit_; }
  QToolButton* star() { return star_; }
  QToolButton* status() { return status_; }
  void setSuggestions(const QStringList& urls);
 signals:
  void submitted(const QString& text);
  void textTyped(const QString& text);
 protected:
  bool eventFilter(QObject* o, QEvent* e) override;
 private:
  QLineEdit* edit_;
  QToolButton *status_, *star_;
  QStringListModel* model_;
};

class FindBar : public QWidget {
  Q_OBJECT
 public:
  explicit FindBar(QWidget* parent = nullptr);
  void open();
  QLineEdit* edit() { return edit_; }
  void setResult(int active, int total);
  QToolButton *prev, *next, *close;
 signals:
  void searchRequested(const QString& text, bool backward);
  void closed();
 private:
  QLineEdit* edit_;
  QLabel* count_;
};

class BrowserWindow : public QMainWindow {
  Q_OBJECT
 public:
  BrowserWindow(BrowserApp* app, bool isPrivate);
  ~BrowserWindow() override;

  bool isPrivate() const { return private_; }
  WebView* createTab(const QUrl& url, bool background);  // url may be empty (popup pages load themselves)
  void navigate(const QString& text);                     // address-bar semantics, current tab
  WebView* currentView() const;
  int tabCount() const { return tabBar_->count(); }
  void refreshTheme();                                    // re-tint icons after a theme change
  void reloadInternalPages();
  QWebEngineProfile* profile() const { return profile_; }

 protected:
  void closeEvent(QCloseEvent* e) override;
  bool eventFilter(QObject* o, QEvent* e) override;

 private:
  void buildUi();
  void buildActions();
  void closeTab(int index);
  void connectView(WebView* v);
  void onCurrentChanged(int index);
  void updateNav();
  void updateAddress();
  void updateStar();
  void toggleBookmark();
  void showFind();
  void runFind(const QString& text, bool backward);
  void toggleFullScreen(bool on);
  void showToast(const QString& text);
  void zoom(double delta);
  int indexOf(WebView* v) const;
  QWidget* tabCloseButton(WebView* v);

  BrowserApp* app_;
  bool private_;
  QWebEngineProfile* profile_;
  KrySchemeHandler* privateHandler_ = nullptr;
  QTabBar* tabBar_;
  QStackedWidget* stack_;
  QToolButton *back_, *fwd_, *reload_, *home_, *downloads_, *menuBtn_, *newTab_;
  AddressBar* address_;
  QProgressBar* progress_;
  FindBar* find_;
  QWidget *tabRow_, *toolbar_;
  QLabel* toast_ = nullptr;
  bool fullScreen_ = false;
  QList<QUrl> closedTabs_;
};

}  // namespace screwb
