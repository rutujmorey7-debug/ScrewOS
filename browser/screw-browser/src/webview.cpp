#include "webview.h"

#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QWebEngineCertificateError>
#include <QWebEngineProfile>
#include <QWebEngineSettings>

#include "browserwindow.h"

namespace screwb {

WebPage::WebPage(QWebEngineProfile* profile, BrowserWindow* window, QObject* parent) : QWebEnginePage(profile, parent), window_(window) {
  connect(this, &QWebEnginePage::certificateError, this, &WebPage::onCertificateError);
  // Camera, microphone, location, notifications etc. are never granted: no featurePermissionRequested handler means "denied".
}

QWebEnginePage* WebPage::createWindow(WebWindowType type) {
  const bool background = type == WebBrowserBackgroundTab;
  WebView* v = window_->createTab(QUrl(), background);
  return v->page();
}

bool WebPage::acceptNavigationRequest(const QUrl& url, NavigationType type, bool isMainFrame) {
  const QString scheme = url.scheme();
  // Websites cannot send the user to internal pages (they hold the settings/history APIs).
  if (scheme == "kry" && isMainFrame && !this->url().scheme().isEmpty() && this->url().scheme() != "kry" && type != NavigationTypeTyped && type != NavigationTypeReload)
    return false;
  if (scheme == "mailto" || scheme == "tel") {
    if (type == NavigationTypeLinkClicked) QDesktopServices::openUrl(url);
    return false;
  }
  return QWebEnginePage::acceptNavigationRequest(url, type, isMainFrame);
}

void WebPage::onCertificateError(QWebEngineCertificateError error) {
  const QString host = error.url().host();
  if (allowedHosts_.contains(host) && error.isOverridable()) {
    error.acceptCertificate();
    return;
  }
  if (!error.isOverridable()) {
    error.rejectCertificate();
    QMessageBox::critical(window_, "Connection not secure",
                          QString("SCREW Browser blocked %1.\n\n%2\n\nThis error cannot be bypassed.").arg(host.toHtmlEscaped(), error.description().toHtmlEscaped()));
    return;
  }
  QMessageBox box(QMessageBox::Warning, "Your connection is not private", QString(), QMessageBox::NoButton, window_);
  box.setTextFormat(Qt::RichText);
  box.setText(QString("<b>%1</b> presented an invalid security certificate.").arg(host.toHtmlEscaped()));
  box.setInformativeText(error.description().toHtmlEscaped() + "<br><br>Attackers might be trying to steal your information. Only continue if you know why this happened.");
  QPushButton* back = box.addButton("Back to safety", QMessageBox::RejectRole);
  QPushButton* go = box.addButton("Continue anyway", QMessageBox::DestructiveRole);
  box.setDefaultButton(back);
  box.exec();
  if (box.clickedButton() == go) {
    allowedHosts_.insert(host);
    error.acceptCertificate();
  } else {
    error.rejectCertificate();
  }
}

WebView::WebView(QWebEngineProfile* profile, BrowserWindow* window, QWidget* parent) : QWebEngineView(parent), window_(window) {
  setPage(new WebPage(profile, window, this));
  settings()->setAttribute(QWebEngineSettings::FullScreenSupportEnabled, true);
  settings()->setAttribute(QWebEngineSettings::ScrollAnimatorEnabled, true);
  settings()->setAttribute(QWebEngineSettings::JavascriptCanOpenWindows, true);  // popups open as tabs; Chromium's popup blocker still applies
}

QWebEngineView* WebView::createWindow(QWebEnginePage::WebWindowType type) { return window_->createTab(QUrl(), type == QWebEnginePage::WebBrowserBackgroundTab); }

void WebView::contextMenuEvent(QContextMenuEvent* e) {
  QMenu* m = createStandardContextMenu();
  m->setAttribute(Qt::WA_DeleteOnClose);
  if (url().scheme() == "http" || url().scheme() == "https") {
    m->addSeparator();
    const QUrl u = url();
    m->addAction("View page source", this, [this, u] { window_->createTab(QUrl("view-source:" + u.toString()), false); });
  }
  m->popup(e->globalPos());
}

}  // namespace screwb
