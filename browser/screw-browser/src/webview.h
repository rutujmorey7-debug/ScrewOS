#pragma once
#include <QWebEnginePage>
#include <QWebEngineView>

namespace screwb {

class BrowserWindow;

class WebPage : public QWebEnginePage {
  Q_OBJECT
 public:
  WebPage(QWebEngineProfile* profile, BrowserWindow* window, QObject* parent = nullptr);

 protected:
  QWebEnginePage* createWindow(WebWindowType type) override;
  bool acceptNavigationRequest(const QUrl& url, NavigationType type, bool isMainFrame) override;

 private:
  void onCertificateError(QWebEngineCertificateError error);
  BrowserWindow* window_;
  QSet<QString> allowedHosts_;  // hosts the user explicitly accepted an overridable certificate error for, this tab only
};

class WebView : public QWebEngineView {
  Q_OBJECT
 public:
  WebView(QWebEngineProfile* profile, BrowserWindow* window, QWidget* parent = nullptr);

 protected:
  QWebEngineView* createWindow(QWebEnginePage::WebWindowType type) override;
  void contextMenuEvent(QContextMenuEvent* e) override;

 private:
  BrowserWindow* window_;
};

}  // namespace screwb
