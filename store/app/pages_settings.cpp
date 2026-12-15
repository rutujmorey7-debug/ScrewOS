#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QTimer>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>

#include "pages.h"
#include "screw/appfs/screw_appfs.h"

namespace screw::store_ui {

static QFrame* card(const QString& title, QVBoxLayout** inner) {
  auto* f = new QFrame;
  f->setObjectName("card");
  auto* v = new QVBoxLayout(f);
  v->setContentsMargins(18, 14, 18, 16);
  v->addWidget(heading(title, 16));
  *inner = v;
  return f;
}

static qint64 dirSize(const QString& path) {
  qint64 n = 0;
  QDirIterator it(path, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
  while (it.hasNext()) {
    it.next();
    n += it.fileInfo().size();
  }
  return n;
}

SettingsPage::SettingsPage(Ctx& c, std::function<void()> applyTheme, QWidget* p) : Page(c, p), applyTheme_(std::move(applyTheme)) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  auto* sa = new QScrollArea;
  sa->setWidgetResizable(true);
  sa->setFrameShape(QFrame::NoFrame);
  auto* inner = new QWidget;
  inner->setObjectName("page");
  col_ = new QVBoxLayout(inner);
  col_->setContentsMargins(28, 22, 28, 28);
  sa->setWidget(inner);
  outer->addWidget(sa);
}

void SettingsPage::refresh() { build(); }

void SettingsPage::build() {
  if (body_) body_->deleteLater();
  body_ = new QWidget;
  auto* v = new QVBoxLayout(body_);
  v->setContentsMargins(0, 0, 0, 0);
  v->setSpacing(12);
  v->addWidget(heading("Settings", 22));
  QVBoxLayout* in = nullptr;

  // ---- appearance
  v->addWidget(card("Appearance", &in));
  auto* theme = new QComboBox;
  theme->addItem("Match SCREW OS", "system");
  theme->addItem("Light", "light");
  theme->addItem("Dark", "dark");
  theme->setCurrentIndex(std::max(0, theme->findData(ctx.cfg.theme)));
  in->addWidget(theme);
  connect(theme, &QComboBox::currentIndexChanged, this, [this, theme] {
    ctx.cfg.theme = theme->currentData().toString();
    ctx.cfg.save();
    applyTheme_();
  });

  // ---- network
  v->addWidget(card("Network", &in));
  in->addWidget(muted("The address of the SCREW PLAY STORE server. It must use https (plain http is accepted only for localhost while developing)."));
  auto* row = new QHBoxLayout;
  auto* url = new QLineEdit(ctx.cfg.server);
  url->setPlaceholderText("https://store.example.org");
  auto* save = new QPushButton("Save and connect");
  save->setObjectName("primary");
  row->addWidget(url, 1);
  row->addWidget(save);
  in->addLayout(row);
  auto* netStatus = muted({});
  in->addWidget(netStatus);
  connect(save, &QPushButton::clicked, this, [this, url, netStatus] {
    QString why;
    const QUrl u(url->text().trimmed());
    if (!url->text().trimmed().isEmpty() && !store::isAcceptableServerUrl(u, &why)) {
      netStatus->setText(why);
      return;
    }
    ctx.cfg.server = url->text().trimmed();
    ctx.cfg.save();
    ctx.reconnect();
    netStatus->setText(ctx.cfg.server.isEmpty() ? "Store disconnected." : "Connecting...");
    if (ctx.cfg.server.isEmpty()) return;
    ctx.client->get("/api/v1/health", [this, netStatus](const store::ApiReply& r) {
      netStatus->setText(r.ok() ? QString("Connected. Store version %1, %2 application(s) listed. Malware scanner: %3.").arg(r.json.object()["version"].toString()).arg(r.json.object()["applications"].toInt()).arg(r.json.object()["scanner"].toString())
                                : "Could not connect: " + r.error);
      showTrust();
    });
  });
  in->addWidget(muted("Package signing key"));
  auto* trustBox = new QWidget;
  trustBox->setObjectName("trustBox");
  new QVBoxLayout(trustBox);
  in->addWidget(trustBox);
  QTimer::singleShot(0, this, [this] { showTrust(); });

  // ---- updates
  v->addWidget(card("Updates", &in));
  auto* auto_ = new QCheckBox("Check for updates automatically (at start and every 6 hours)");
  auto_->setChecked(ctx.cfg.autoUpdates);
  connect(auto_, &QCheckBox::toggled, this, [this](bool on) {
    ctx.cfg.autoUpdates = on;
    ctx.cfg.save();
  });
  in->addWidget(auto_);
  auto* now = new QPushButton("Check now");
  connect(now, &QPushButton::clicked, this, [this] { ctx.checkUpdates(); });
  in->addWidget(now, 0, Qt::AlignLeft);

  // ---- notifications
  v->addWidget(card("Notifications", &in));
  auto* nt = new QCheckBox("Tell me when updates are available and when my published apps are reviewed");
  nt->setChecked(ctx.cfg.notifications);
  connect(nt, &QCheckBox::toggled, this, [this](bool on) {
    ctx.cfg.notifications = on;
    ctx.cfg.save();
  });
  in->addWidget(nt);
  if (ctx.signedIn()) {
    auto* list = muted("Loading notifications...");
    in->addWidget(list);
    ctx.client->get("/api/v1/me/notifications", [list](const store::ApiReply& r) {
      QStringList l;
      for (const QJsonValue& n : r.json.array()) l << QString("%1 - %2").arg(n.toObject()["at"].toString(), n.toObject()["title"].toString());
      list->setText(l.isEmpty() ? "No notifications." : l.mid(0, 8).join("\n"));
    });
  }

  // ---- storage
  v->addWidget(card("Downloads and storage", &in));
  auto* dl = new QHBoxLayout;
  auto* loc = new QLineEdit(ctx.cfg.dataDir);
  loc->setReadOnly(true);
  auto* browse = new QPushButton("Change...");
  dl->addWidget(loc, 1);
  dl->addWidget(browse);
  in->addLayout(dl);
  connect(browse, &QPushButton::clicked, this, [this, loc] {
    const QString d = QFileDialog::getExistingDirectory(this, "Download location", ctx.cfg.dataDir);
    if (d.isEmpty()) return;
    ctx.cfg.dataDir = d;
    ctx.cfg.save();
    loc->setText(d);
    ctx.toast("The new download location is used the next time the store starts.", false);
  });
  const qint64 pk = dirSize(ctx.downloads->packagesDir());
  auto* use = muted(QString("Downloaded packages use %1. They are kept so applications can be reinstalled offline.").arg(humanSize(pk)));
  in->addWidget(use);
  auto* clear = new QPushButton("Delete downloaded packages");
  clear->setEnabled(pk > 0);
  connect(clear, &QPushButton::clicked, this, [this, use, clear] {
    if (!confirm(this, "Delete downloads", "Delete all downloaded packages? Installed applications are not affected, but they can no longer be reinstalled offline.", "Delete", true)) return;
    for (const QFileInfo& f : QDir(ctx.downloads->packagesDir()).entryInfoList(QDir::Files)) QFile::remove(f.absoluteFilePath());
    use->setText("Downloaded packages use 0 B.");
    clear->setEnabled(false);
  });
  in->addWidget(clear, 0, Qt::AlignLeft);
  qint64 apps = 0;
  const auto list = ctx.fs->list_installed_apps();
  if (list.ok())
    for (const auto& a : list.value) apps += static_cast<qint64>(a.usage.appBytes + a.usage.usedBytes());
  in->addWidget(muted(QString("Installed applications use %1 (programs and their data).").arg(humanSize(apps))));

  // ---- account
  v->addWidget(card("Account", &in));
  if (ctx.signedIn()) {
    in->addWidget(new QLabel(QString("Signed in as <b>%1</b> (%2)").arg(ctx.user["username"].toString(), ctx.role())));
    auto* r = new QHBoxLayout;
    auto* out = new QPushButton("Sign out");
    auto* pw = new QPushButton("Change password...");
    r->addWidget(out);
    r->addWidget(pw);
    r->addStretch(1);
    in->addLayout(r);
    connect(out, &QPushButton::clicked, this, [this] {
      ctx.client->send("POST", "/api/v1/auth/logout", {}, [this](const store::ApiReply&) {
        ctx.client->setToken({});
        Config::saveToken({});
        ctx.user = {};
        ctx.userChanged();
        build();
      });
    });
    connect(pw, &QPushButton::clicked, this, [this] {
      QDialog d(this);
      d.setWindowTitle("Change password");
      auto* f = new QFormLayout(&d);
      auto* o = new QLineEdit, *n = new QLineEdit;
      o->setEchoMode(QLineEdit::Password);
      n->setEchoMode(QLineEdit::Password);
      f->addRow("Current password", o);
      f->addRow("New password", n);
      f->addRow(new QLabel("At least 10 characters with upper-case letters and digits."));
      auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
      f->addRow(bb);
      connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
      connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
      if (d.exec() != QDialog::Accepted) return;
      ctx.client->send("POST", "/api/v1/auth/password", {{"old", o->text()}, {"new", n->text()}}, [this](const store::ApiReply& r2) {
        if (r2.ok()) {
          ctx.client->setToken({});
          Config::saveToken({});
          ctx.user = {};
          ctx.userChanged();
          ctx.toast("Password changed. Please sign in again.", false);
          build();
        } else {
          ctx.toast(r2.error, true);
        }
      });
    });
  } else {
    in->addWidget(muted("Sign in to rate and review applications, publish your own and receive notifications."));
    auto* r = new QHBoxLayout;
    auto* si = new QPushButton("Sign in");
    si->setObjectName("primary");
    auto* reg = new QPushButton("Create account");
    r->addWidget(si);
    r->addWidget(reg);
    r->addStretch(1);
    in->addLayout(r);
    si->setEnabled(ctx.client->server().isValid());
    reg->setEnabled(ctx.client->server().isValid());
    connect(si, &QPushButton::clicked, this, [this] { accountDialog(false); });
    connect(reg, &QPushButton::clicked, this, [this] { accountDialog(true); });
  }
  v->addStretch(1);
  col_->addWidget(body_);
}

void SettingsPage::showTrust() {
  auto* box = body_ ? body_->findChild<QWidget*>("trustBox") : nullptr;
  if (!box) return;
  auto* lay = qobject_cast<QVBoxLayout*>(box->layout());
  while (QLayoutItem* it = lay->takeAt(0)) {
    if (it->widget()) it->widget()->deleteLater();
    delete it;
  }
  QStringList trusted;
  for (const QByteArray& k : ctx.trust->keys()) trusted << store::keyFingerprint(k);
  lay->addWidget(muted(trusted.isEmpty() ? "No store key is trusted yet. Applications cannot be installed until you trust the store's signing key." : "Trusted keys:\n" + trusted.join("\n")));
  if (!ctx.client->server().isValid()) return;
  ctx.client->get("/api/v1/signing-key", [this, lay](const store::ApiReply& r) {
    if (!r.ok()) return;
    const QByteArray pem = r.json.object()["public_key_pem"].toString().toUtf8();
    const QString fp = store::keyFingerprint(pem);
    if (fp.isEmpty()) return;
    if (ctx.trust->isTrusted(pem)) {
      lay->addWidget(muted("This store's signing key is trusted: " + fp));
      return;
    }
    lay->addWidget(muted("This store announces the signing key " + fp + ". Compare it with the fingerprint published by the store operator before trusting it."));
    auto* b = new QPushButton("Trust this key");
    b->setObjectName("primary");
    connect(b, &QPushButton::clicked, this, [this, pem, fp] {
      if (!confirm(this, "Trust store key", "Only applications signed with this key will be installable.\n\n" + fp + "\n\nDoes it match the fingerprint from the store operator?", "Trust key")) return;
      QString err;
      if (ctx.trust->trust(pem, &err)) ctx.toast("Store key trusted.", false);
      else ctx.toast(err, true);
      showTrust();
    });
    lay->addWidget(b, 0, Qt::AlignLeft);
  });
}

void SettingsPage::accountDialog(bool registerMode) {
  QDialog d(this);
  d.setWindowTitle(registerMode ? "Create account" : "Sign in");
  auto* f = new QFormLayout(&d);
  auto* user = new QLineEdit, *email = new QLineEdit, *pw = new QLineEdit;
  pw->setEchoMode(QLineEdit::Password);
  f->addRow(registerMode ? "Username" : "Username or email", user);
  if (registerMode) {
    f->addRow("Email", email);
    f->addRow(muted("Password: at least 10 characters with upper-case letters and digits."));
  }
  f->addRow("Password", pw);
  auto* err = new QLabel;
  err->setStyleSheet("color: #e5484d; background: transparent;");
  err->setWordWrap(true);
  f->addRow(err);
  auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  f->addRow(bb);
  connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
  auto doLogin = [this, &d, user, pw, err] {
    ctx.client->send("POST", "/api/v1/auth/login", {{"username", user->text().trimmed()}, {"password", pw->text()}}, [this, &d, err](const store::ApiReply& r) {
      if (!r.ok()) {
        err->setText(r.error);
        return;
      }
      ctx.client->setToken(r.json.object()["token"].toString());
      Config::saveToken(ctx.client->token());
      ctx.client->get("/api/v1/auth/me", [this, &d](const store::ApiReply& m) {
        ctx.user = m.json.object();
        ctx.userChanged();
        d.accept();
      });
    });
  };
  connect(bb, &QDialogButtonBox::accepted, &d, [this, registerMode, &d, user, email, pw, err, doLogin] {
    if (!registerMode) return doLogin();
    ctx.client->send("POST", "/api/v1/auth/register", {{"username", user->text().trimmed()}, {"email", email->text().trimmed()}, {"password", pw->text()}}, [err, doLogin](const store::ApiReply& r) {
      if (!r.ok()) {
        err->setText(r.error);
        return;
      }
      doLogin();
    });
  });
  d.exec();
  build();
}

}  // namespace screw::store_ui
