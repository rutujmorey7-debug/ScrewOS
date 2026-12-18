#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLineEdit>
#include <QMessageBox>
#include <QDir>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>

#include "pages.h"
#include "screw/packaging/manifest.h"

namespace screw::store_ui {

DeveloperPage::DeveloperPage(Ctx& c, QWidget* p) : Page(c, p) {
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

void DeveloperPage::refresh() {
  if (body_) body_->deleteLater();
  body_ = new QWidget;
  auto* v = new QVBoxLayout(body_);
  v->setContentsMargins(0, 0, 0, 0);
  v->addWidget(heading("Developer portal", 22));
  col_->addWidget(body_);
  if (!ctx.signedIn()) {
    v->addWidget(emptyState("Sign in to publish", "Open Settings and sign in or create an account to publish applications.", "settings"));
    return;
  }
  if (!ctx.isDeveloper()) {
    v->addWidget(muted("Create a developer profile to upload applications. Every upload is checked automatically and reviewed by a moderator before it is signed and published."));
    auto* b = new QPushButton("Become a developer");
    b->setObjectName("primary");
    connect(b, &QPushButton::clicked, this, [this] { registerDialog(); });
    v->addWidget(b, 0, Qt::AlignLeft);
    v->addStretch(1);
    return;
  }
  auto* wait = muted("Loading your applications...");
  v->addWidget(wait);
  QPointer<QWidget> guard(body_);
  ctx.client->get("/api/v1/developer/apps", [this, guard](const store::ApiReply& r) {
    if (!guard) return;
    if (!r.ok()) {
      ctx.toast(r.error, true);
      return;
    }
    build(r.json.array());
  });
}

void DeveloperPage::registerDialog() {
  QDialog d(this);
  d.setWindowTitle("Developer profile");
  auto* f = new QFormLayout(&d);
  auto* name = new QLineEdit, *web = new QLineEdit;
  auto* bio = new QPlainTextEdit;
  bio->setFixedHeight(80);
  web->setPlaceholderText("https://");
  f->addRow("Display name", name);
  f->addRow("Website (optional)", web);
  f->addRow("About you", bio);
  auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  f->addRow(bb);
  connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
  connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
  if (d.exec() != QDialog::Accepted) return;
  QJsonObject body{{"display_name", name->text().trimmed()}, {"bio", bio->toPlainText().trimmed()}};
  if (!web->text().trimmed().isEmpty()) body["website"] = web->text().trimmed();
  ctx.client->send("POST", "/api/v1/developer/register", body, [this](const store::ApiReply& r) {
    if (!r.ok()) return ctx.toast(r.error, true);
    ctx.client->get("/api/v1/auth/me", [this](const store::ApiReply& m) {
      ctx.user = m.json.object();
      ctx.userChanged();
      refresh();
    });
  });
}

void DeveloperPage::build(const QJsonArray& apps) {
  auto* v = qobject_cast<QVBoxLayout*>(body_->layout());
  while (v->count() > 1) {
    QLayoutItem* it = v->takeAt(1);
    if (it->widget()) it->widget()->deleteLater();
    delete it;
  }
  auto* top = new QHBoxLayout;
  top->addWidget(muted(QString("Signed in as %1 (developer %2).").arg(ctx.user["username"].toString(), ctx.user["developer"].toObject()["verified"].toInt() ? "verified" : "not yet verified")));
  top->addStretch(1);
  auto* pub = new QPushButton("Publish a package...");
  pub->setObjectName("primary");
  connect(pub, &QPushButton::clicked, this, [this] { publishDialog({}); });
  top->addWidget(pub);
  v->addLayout(top);
  if (apps.isEmpty()) v->addWidget(emptyState("Nothing published yet", "Choose a .screwapp package to upload. It will appear here with its review status.", "store"));
  for (const QJsonValue& av : apps) {
    const QJsonObject a = av.toObject();
    auto* f = new QFrame;
    f->setObjectName("card");
    auto* fl = new QVBoxLayout(f);
    auto* hr = new QHBoxLayout;
    hr->addWidget(heading(a["name"].toString(), 16));
    hr->addWidget(muted(a["app_id"].toString() + "  -  " + a["availability"].toString() + QString("  -  %1 download(s)").arg(a["downloads"].toInt())));
    hr->addStretch(1);
    auto* nv = new QPushButton("New version...");
    auto* stats = new QPushButton("Statistics");
    auto* un = new QPushButton("Unpublish");
    const QString id = a["app_id"].toString();
    connect(nv, &QPushButton::clicked, this, [this, id] { publishDialog(id); });
    connect(stats, &QPushButton::clicked, this, [this, id] {
      ctx.client->get(QString("/api/v1/developer/apps/%1/stats").arg(id), [this](const store::ApiReply& r) {
        if (!r.ok()) return ctx.toast(r.error, true);
        const QJsonObject s = r.json.object();
        QStringList pv;
        for (const QJsonValue& x : s["per_version"].toArray()) pv << QString("  %1: %2 download(s)").arg(x.toObject()["version"].toString()).arg(x.toObject()["n"].toInt());
        QMessageBox::information(this, "Statistics", QString("Downloads: %1\nInstalls reported: %2\nUninstalls reported: %3\nAverage rating: %4 (%5 rating(s))\n\nPer version:\n%6")
                                                         .arg(s["downloads_total"].toInt()).arg(s["installs"].toInt()).arg(s["uninstalls"].toInt())
                                                         .arg(s["rating"].toObject()["average"].toDouble(), 0, 'f', 1).arg(s["rating"].toObject()["count"].toInt()).arg(pv.join("\n")));
      });
    });
    connect(un, &QPushButton::clicked, this, [this, id] {
      if (!confirm(this, "Unpublish", "Hide this application from the store? Users who installed it keep it.", "Unpublish", true)) return;
      ctx.client->send("DELETE", "/api/v1/developer/apps/" + id, {}, [this](const store::ApiReply& r) {
        ctx.toast(r.ok() ? "Application hidden." : r.error, !r.ok());
        refresh();
      });
    });
    hr->addWidget(nv);
    hr->addWidget(stats);
    hr->addWidget(un);
    fl->addLayout(hr);
    for (const QJsonValue& vv : a["versions"].toArray()) {
      const QJsonObject o = vv.toObject();
      QString line = QString("%1  -  %2").arg(o["version"].toString(), o["status"].toString());
      if (!o["review_note"].toString().isEmpty()) line += "  -  " + o["review_note"].toString();
      if (!o["scan"].toString().isEmpty()) line += "  -  scan: " + o["scan"].toString();
      fl->addWidget(muted(line));
    }
    v->addWidget(f);
  }
  v->addStretch(1);
}

void DeveloperPage::publishDialog(const QString& appId) {
  const QString path = QFileDialog::getOpenFileName(this, "Choose a package", QDir::homePath(), "SCREW packages (*.screwapp)");
  if (path.isEmpty()) return;
  packaging::Package pkg;
  const auto st = packaging::readPackageFile(path.toStdString(), pkg);
  if (!st.isOk()) return ctx.toast("This is not a valid package: " + QString::fromStdString(st.message()), true);
  const QString id = QString::fromStdString(pkg.manifest.id);
  if (!appId.isEmpty() && id != appId) return ctx.toast(QString("This package is %1, not %2.").arg(id, appId), true);

  QDialog d(this);
  d.setWindowTitle("Publish " + id);
  d.setMinimumWidth(480);
  auto* f = new QFormLayout(&d);
  f->addRow(new QLabel(QString("<b>%1</b> %2  (%3)<br>Permissions: %4").arg(QString::fromStdString(pkg.manifest.name).toHtmlEscaped(), QString::fromStdString(pkg.manifest.version), id,
                                                                            [&] {
                                                                              QStringList l;
                                                                              for (const auto& p : pkg.manifest.permissions) l << QString::fromStdString(p);
                                                                              return l.isEmpty() ? QString("none") : l.join(", ");
                                                                            }())));
  auto* name = new QLineEdit(QString::fromStdString(pkg.manifest.name));
  auto* summary = new QLineEdit;
  summary->setMaxLength(160);
  auto* desc = new QPlainTextEdit(QString::fromStdString(pkg.manifest.description));
  desc->setFixedHeight(90);
  auto* cat = new QComboBox;
  cat->addItem("(none)", "");
  auto* game = new QCheckBox("This is a game");
  auto* deps = new QLineEdit;
  deps->setPlaceholderText("other.app.id:1.0.0, another.app");
  auto* ram = new QSpinBox;
  ram->setRange(0, 1000000);
  ram->setSuffix(" MB");
  auto* log = new QPlainTextEdit;
  log->setFixedHeight(60);
  f->addRow("Name", name);
  f->addRow("Short summary", summary);
  f->addRow("Description", desc);
  f->addRow("Category", cat);
  f->addRow("", game);
  f->addRow("Dependencies", deps);
  f->addRow("Minimum RAM", ram);
  f->addRow("What's new", log);
  f->addRow(muted("The package is validated on the server and then reviewed by a moderator before it is signed and published."));
  auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  bb->button(QDialogButtonBox::Ok)->setText("Upload");
  f->addRow(bb);
  connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
  connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
  ctx.client->get("/api/v1/categories", [cat](const store::ApiReply& r) {
    for (const QJsonValue& c : r.json.array()) cat->addItem(c.toObject()["name"].toString(), c.toObject()["slug"].toString());
  });
  if (d.exec() != QDialog::Accepted) return;
  QJsonArray da;
  for (const QString& part : deps->text().split(',', Qt::SkipEmptyParts)) {
    const QStringList kv = part.trimmed().split(':');
    da.append(QJsonObject{{"app_id", kv[0].trimmed()}, {"min_version", kv.size() > 1 ? kv[1].trimmed() : QString()}});
  }
  QMap<QString, QString> fields{{"changelog", log->toPlainText()}, {"name", name->text().trimmed()}, {"summary", summary->text().trimmed()},
                                {"description", desc->toPlainText()}, {"category", cat->currentData().toString()}, {"is_game", game->isChecked() ? "true" : "false"},
                                {"dependencies", QString::fromUtf8(QJsonDocument(da).toJson(QJsonDocument::Compact))}, {"min_ram_mb", QString::number(ram->value())}};
  ctx.toast("Uploading...", false);
  ctx.client->upload(QString("/api/v1/developer/apps/%1/versions").arg(id), "package", path, fields, [this](const store::ApiReply& r) {
    ctx.toast(r.ok() ? "Uploaded. A moderator will review it; you will be notified." : r.error, !r.ok());
    refresh();
  });
}

}  // namespace screw::store_ui
