#pragma once
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "widgets.h"

class QBoxLayout;
class QLabel;
class QPushButton;
class QStackedWidget;

namespace screw::shell { class SystemControls; }

namespace screw::hello {

/// Everything the user chose. Nothing is written anywhere until "Finish": the privileged helper applies it in one step.
struct Draft {
  QString locale;            ///< e.g. en_US.UTF-8, empty = keep
  QString timezone;          ///< IANA name, empty = keep
  QString keyboard;          ///< xkb layout, empty = keep
  bool ntp = true;
  QString clock = "24";      ///< "12" | "24"
  QString fullName, userName, computerName, password, picture;
  bool autoLogin = false;
  QString mode = "light", accent = "#0078d4", wallpaper = "gradient:aurora";
  int fontSize = 9;          ///< theme.font_size in pt
  bool reducedMotion = false;
  QString browser, office;   ///< desktop-file ids, empty = system default
  /// The key=value protocol understood by screw-hello-helper (password included, so it only ever goes to its stdin).
  QByteArray helperInput() const;
};

class Page : public QWidget {
  Q_OBJECT
 public:
  Page(const QString& title, const QString& subtitle, IconBadge::Kind icon, QWidget* parent = nullptr);
  /// Empty = OK to continue, otherwise the reason that blocks "Continue".
  virtual QString problem() const { return {}; }
  virtual bool skippable() const { return false; }
  virtual void entered() {}
  virtual void applyLook(const Look&) {}
  IconBadge* badge() { return badge_; }
 signals:
  void changed();  ///< validity may have changed
 protected:
  QBoxLayout* body() { return body_; }
 private:
  IconBadge* badge_;
  QBoxLayout* body_;
};

class Wizard : public QWidget {
  Q_OBJECT
 public:
  explicit Wizard(QWidget* parent = nullptr);
  Draft& draft() { return draft_; }
  Look& look() { return look_; }
  void refreshLook();                    ///< re-applies draft_ appearance (mode/accent/size/motion/wallpaper)
  int pageCount() const;
  int current() const { return index_; }
  Page* page(int i) const;
  QString nextProblem() const;           ///< what blocks Continue on the current page (empty = can continue)
  bool next();                           ///< validates, then moves on; false if blocked
  void back();
  void skip();
  void showAccessibility();              ///< shortcut from the first page; Back/Continue return to it
  void applyAndFinish();                 ///< runs the privileged helper
  bool finished() const { return finished_; }
  QString applyError() const { return applyError_; }
  void setHelperCommand(const QString& program, const QStringList& args) { helperProgram_ = program; helperArgs_ = args; }
  void setNoTransitions(bool v) { noTransitions_ = v; }
  /// Test hook: fills the account page as if typed.
  void testFillAccount(const QString& full, const QString& user, const QString& pw, const QString& pw2);
  QPushButton* continueButton() const { return continueBtn_; }
 signals:
  void setupFinished(bool ok);

 protected:
  void resizeEvent(QResizeEvent*) override;
  void keyPressEvent(QKeyEvent*) override;

 private:
  void show_(int i, bool forward);
  void updateNav();
  Draft draft_;
  Look look_;
  Backdrop* backdrop_;
  QStackedWidget* stack_;
  QWidget* navBar_;
  QPushButton *backBtn_, *continueBtn_, *skipBtn_;
  QLabel* errorLabel_;
  QWidget *dots_, *colW_ = nullptr;
  int index_ = 0, returnTo_ = -1;
  QList<Page*> pages_;
  bool finished_ = false, noTransitions_ = false, busy_ = false;
  QString applyError_, helperProgram_ = "pkexec";
  QStringList helperArgs_{"/usr/libexec/screw-hello-helper", "apply"};
};

}  // namespace screw::hello
