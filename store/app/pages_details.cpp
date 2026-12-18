#include <QComboBox>
#include <QDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include "pages.h"
#include "screw/appfs/screw_appfs.h"
#include "screw/packaging/manifest.h"

namespace screw::store_ui {

DetailsPage::DetailsPage(Ctx& c, QWidget* p) : Page(c, p) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  auto* sa = new QScrollArea;
  sa->setWidgetResizable(true);
  sa->setFrameShape(QFrame::NoFrame);
  auto* inner = new QWidget;
  inner->setObjectName("page");
  col_ = new QVBoxLayout(inner);
  col_->setContentsMargins(28, 18, 28, 28);
  sa->setWidget(inner);
  outer->addWidget(sa);
}

void DetailsPage::show(const QString& appId) {
  appId_ = appId;
  refresh();
}

void DetailsPage::refresh() {
  if (appId_.isEmpty()) return;
  const QString id = appId_;
  ctx.client->get("/api/v1/apps/" + id, [this, id](const store::ApiReply& a) {
    if (id != appId_) return;
    if (!a.ok()) {
      if (body_) body_->deleteLater();
      body_ = errorState(a.error, [this] { refresh(); });
      col_->addWidget(body_);
      return;
    }
    ctx.client->get(QString("/api/v1/apps/%1/versions").arg(id), [this, id, a](const store::ApiReply& v) {
      ctx.client->get(QString("/api/v1/apps/%1/reviews").arg(id), [this, id, a, v](const store::ApiReply& r) {
        if (id != appId_) return;
        build(a.json.object(), v.json.array(), r.json.object());
      });
    });
  });
}

static QString stars(double avg) {
  return avg > 0 ? QString::number(avg, 'f', 1) + " / 5" : "No ratings yet";
}

void DetailsPage::build(const QJsonObject& app, const QJsonArray& versions, const QJsonObject& reviews) {
  if (body_) body_->deleteLater();
  body_ = new QWidget;
  auto* v = new QVBoxLayout(body_);
  v->setContentsMargins(0, 0, 0, 0);
  v->setSpacing(10);
  auto* back = new QPushButton("Back");
  connect(back, &QPushButton::clicked, this, [this] { ctx.navigate("back"); });
  v->addWidget(back, 0, Qt::AlignLeft);

  const QString id = app["app_id"].toString(), av = app["availability"].toString();
  // Banner (uploaded by the developer) or a plain tinted band.
  auto* banner = new QLabel;
  banner->setFixedHeight(150);
  banner->setStyleSheet("background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #2563eb, stop:1 #7c3aed); border-radius: 14px;");
  banner->setScaledContents(false);
  banner->setAlignment(Qt::AlignCenter);
  if (!app["banner"].toString().isEmpty()) {
    QNetworkReply* r = ctx.client->network()->get(ctx.client->request(app["banner"].toString()));
    connect(r, &QNetworkReply::finished, banner, [r, banner] {
      QPixmap p;
      if (r->error() == QNetworkReply::NoError && p.loadFromData(r->readAll())) banner->setPixmap(p.scaledToHeight(150, Qt::SmoothTransformation));
      r->deleteLater();
    });
  }
  v->addWidget(banner);

  auto* head = new QHBoxLayout;
  auto* icon = new QLabel;
  const qreal dpr = devicePixelRatioF();
  QPointer<QLabel> iconPtr(icon);
  icon->setPixmap(appIconPixmap(ctx, id, app["icon"].toString(), 96, dpr, [this, iconPtr, id, app, dpr] {
    if (iconPtr) iconPtr->setPixmap(appIconPixmap(ctx, id, app["icon"].toString(), 96, dpr));
  }));
  icon->setFixedSize(96, 96);
  head->addWidget(icon);
  auto* titles = new QVBoxLayout;
  titles->addWidget(heading(app["name"].toString(), 26));
  const QJsonObject dev = app["developer_info"].toObject();
  titles->addWidget(muted(QString("%1%2  -  %3").arg(app["developer"].toString(), dev["verified"].toInt() ? " (verified developer)" : "", app["category"].toString())));
  const QJsonObject rt = app["rating"].toObject();
  const QJsonObject latest = app["latest"].toObject();
  QString meta = stars(rt["average"].toDouble(-1)) + QString("  (%1 rating(s))").arg(rt["count"].toInt());
  if (!latest.isEmpty()) meta += QString("   |   Version %1   |   %2   |   %3 download(s)").arg(latest["version"].toString(), humanSize(static_cast<qint64>(latest["size_bytes"].toDouble())), QString::number(app["downloads"].toInt()));
  titles->addWidget(muted(meta));
  head->addLayout(titles, 1);

  // ---- action buttons
  auto* actions = new QVBoxLayout;
  const QString installed = ctx.installer->installedVersion(id);
  const QString lv = latest["version"].toString();
  const bool canUpdate = !installed.isEmpty() && !lv.isEmpty() && packaging::compareVersions(lv.toStdString(), installed.toStdString()) > 0;
  const bool busy = ctx.downloads->busyWith(id);
  auto* primary = new QPushButton;
  primary->setObjectName("primary");
  primary->setMinimumWidth(160);
  primary->setMinimumHeight(38);
  if (av == "system") {
    primary->setText("Part of SCREW OS");
    primary->setEnabled(false);
  } else if (av == "unavailable") {
    primary->setText("Not available yet");
    primary->setEnabled(false);
  } else if (busy) {
    primary->setText("Working...");
    primary->setEnabled(false);
  } else if (installed.isEmpty()) {
    primary->setText("Install");
    primary->setEnabled(app["installable"].toBool());
    connect(primary, &QPushButton::clicked, this, [this, app, latest] {
      QStringList lines;
      for (const QJsonValue& p : latest["permissions"].toArray())
        lines << QString("- %1%2").arg(p.toObject()["name"].toString(), p.toObject()["sensitive"].toInt() ? "  (sensitive)" : "");
      QStringList deps;
      for (const QJsonValue& d : latest["dependencies"].toArray()) deps << "- " + d.toObject()["app_id"].toString();
      const QString text = QString("Install %1 %2 (%3)?\n\nIt will run as your user, never as root, and may use:\n%4%5\n\nThe package is verified (SHA-256 and the store's signature) before anything is installed.")
                               .arg(app["name"].toString(), latest["version"].toString(), humanSize(static_cast<qint64>(latest["size_bytes"].toDouble())), lines.isEmpty() ? "- no special permissions" : lines.join("\n"),
                                    deps.isEmpty() ? QString() : "\n\nIt also needs:\n" + deps.join("\n"));
      if (!confirm(this, "Install application", text, "Install")) return;
      ctx.downloads->enqueue(app["app_id"].toString(), app["name"].toString(), false);
      ctx.navigate("downloads");
    });
  } else if (canUpdate) {
    primary->setText("Update to " + lv);
    connect(primary, &QPushButton::clicked, this, [this, app] {
      ctx.downloads->enqueue(app["app_id"].toString(), app["name"].toString(), true);
      ctx.navigate("downloads");
    });
  } else {
    primary->setText("Open");
    connect(primary, &QPushButton::clicked, this, [this, id] {
      const auto r = ctx.fs->launch_app(id.toStdString(), {});
      if (!r.ok()) ctx.toast("Cannot open: " + QString::fromStdString(r.error()), true);
    });
  }
  actions->addWidget(primary);
  if (!installed.isEmpty() && av == "published") {
    if (canUpdate) {
      auto* open = new QPushButton("Open");
      connect(open, &QPushButton::clicked, this, [this, id] {
        const auto r = ctx.fs->launch_app(id.toStdString(), {});
        if (!r.ok()) ctx.toast("Cannot open: " + QString::fromStdString(r.error()), true);
      });
      actions->addWidget(open);
    }
    auto* un = new QPushButton("Uninstall");
    un->setObjectName("danger");
    connect(un, &QPushButton::clicked, this, [this, id, app] {
      if (!confirm(this, "Uninstall", QString("Uninstall %1? Your data for this app is kept unless you remove it in the Library.").arg(app["name"].toString()), "Uninstall", true)) return;
      const auto r = ctx.installer->uninstall(id, false);
      ctx.toast(r.ok ? "Uninstalled " + app["name"].toString() : r.error, !r.ok);
      refresh();
    });
    actions->addWidget(un);
  }
  head->addLayout(actions);
  v->addLayout(head);
  if (!app["availability_note"].toString().isEmpty() && av != "published") v->addWidget(muted(app["availability_note"].toString()));

  // ---- about
  v->addSpacing(8);
  v->addWidget(heading("About", 18));
  auto* desc = new QLabel(app["description"].toString());
  desc->setWordWrap(true);
  desc->setTextInteractionFlags(Qt::TextSelectableByMouse);
  desc->setStyleSheet("background: transparent;");
  v->addWidget(desc);

  // ---- screenshots
  const QJsonArray shots = app["screenshots"].toArray();
  v->addWidget(heading("Screenshots", 18));
  if (shots.isEmpty()) v->addWidget(muted("The developer has not added screenshots."));
  else {
    auto* sa = new QScrollArea;
    sa->setFixedHeight(190);
    sa->setFrameShape(QFrame::NoFrame);
    sa->setWidgetResizable(true);
    auto* in = new QWidget;
    auto* h = new QHBoxLayout(in);
    for (const QJsonValue& sv : shots) {
      auto* b = new QPushButton;
      b->setFixedSize(280, 170);
      b->setFlat(true);
      h->addWidget(b);
      const QString path = sv.toString();
      QNetworkReply* r = ctx.client->network()->get(ctx.client->request(path));
      connect(r, &QNetworkReply::finished, b, [this, r, b, path] {
        QPixmap p;
        if (r->error() == QNetworkReply::NoError && p.loadFromData(r->readAll())) {
          b->setIcon(QIcon(p.scaled(280, 170, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
          b->setIconSize(QSize(276, 166));
          connect(b, &QPushButton::clicked, this, [this, p] {
            QDialog d(this);
            d.setWindowTitle("Screenshot");
            auto* l = new QVBoxLayout(&d);
            auto* lab = new QLabel;
            lab->setPixmap(p.scaled(900, 640, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            l->addWidget(lab);
            d.exec();
          });
        }
        r->deleteLater();
      });
    }
    h->addStretch(1);
    sa->setWidget(in);
    v->addWidget(sa);
  }

  // ---- requirements, permissions, dependencies
  v->addWidget(heading("Requirements", 18));
  QStringList req;
  req << "Runs on SCREW OS as a normal user (never root).";
  if (!app["min_screw_version"].toString().isEmpty()) req << "SCREW OS " + app["min_screw_version"].toString() + " or newer.";
  if (app["min_ram_mb"].toInt() > 0) req << QString("At least %1 MB of memory.").arg(app["min_ram_mb"].toInt());
  if (!latest.isEmpty()) req << "Download size " + humanSize(static_cast<qint64>(latest["size_bytes"].toDouble())) + ".";
  auto* reql = new QLabel(req.join("\n"));
  reql->setStyleSheet("background: transparent;");
  v->addWidget(reql);
  if (!latest.isEmpty()) {
    v->addWidget(heading("Permissions", 18));
    QStringList pl;
    for (const QJsonValue& p : latest["permissions"].toArray()) pl << p.toObject()["name"].toString() + (p.toObject()["sensitive"].toInt() ? "  (sensitive)" : "");
    v->addWidget(muted(pl.isEmpty() ? "No special permissions." : pl.join("\n")));
    v->addWidget(heading("Dependencies", 18));
    QStringList dl;
    for (const QJsonValue& d : latest["dependencies"].toArray()) dl << d.toObject()["app_id"].toString() + (d.toObject()["min_version"].toString().isEmpty() ? "" : " " + d.toObject()["min_version"].toString() + " or newer");
    v->addWidget(muted(dl.isEmpty() ? "None." : dl.join("\n")));
  }

  // ---- version history
  v->addWidget(heading("Version history", 18));
  if (versions.isEmpty()) v->addWidget(muted("No published versions."));
  for (const QJsonValue& vv : versions) {
    const QJsonObject o = vv.toObject();
    v->addWidget(new QLabel(QString("<b>%1</b>  -  %2").arg(o["version"].toString(), o["published_at"].toString())));
    v->addWidget(muted(o["changelog"].toString().isEmpty() ? "No changelog provided." : o["changelog"].toString()));
  }

  // ---- reviews
  v->addWidget(heading("Ratings and reviews", 18));
  if (av == "published" || av == "system") {
    if (ctx.signedIn()) {
      auto* row = new QHBoxLayout;
      auto* sc = new QComboBox;
      for (int i = 5; i >= 1; --i) sc->addItem(QString("%1 star%2").arg(i).arg(i == 1 ? "" : "s"), i);
      auto* rate = new QPushButton("Rate");
      connect(rate, &QPushButton::clicked, this, [this, id, sc] {
        ctx.client->send("PUT", QString("/api/v1/apps/%1/rating").arg(id), {{"stars", sc->currentData().toInt()}}, [this](const store::ApiReply& r) {
          ctx.toast(r.ok() ? "Thanks for rating." : r.error, !r.ok());
          if (r.ok()) refresh();
        });
      });
      row->addWidget(sc);
      row->addWidget(rate);
      row->addStretch(1);
      v->addLayout(row);
      auto* text = new QPlainTextEdit;
      text->setPlaceholderText("Write a review (optional)");
      text->setFixedHeight(70);
      v->addWidget(text);
      auto* post = new QPushButton("Post review");
      connect(post, &QPushButton::clicked, this, [this, id, text] {
        ctx.client->send("POST", QString("/api/v1/apps/%1/reviews").arg(id), {{"body", text->toPlainText().trimmed()}}, [this](const store::ApiReply& r) {
          ctx.toast(r.ok() ? "Review posted." : r.error, !r.ok());
          if (r.ok()) refresh();
        });
      });
      v->addWidget(post, 0, Qt::AlignLeft);
    } else {
      v->addWidget(muted("Sign in under Settings > Account to rate and review."));
    }
  }
  const QJsonArray items = reviews["items"].toArray();
  if (items.isEmpty()) v->addWidget(muted("No reviews yet."));
  for (const QJsonValue& rv : items) {
    const QJsonObject o = rv.toObject();
    auto* card = new QFrame;
    card->setObjectName("card");
    auto* cl = new QVBoxLayout(card);
    cl->addWidget(new QLabel(QString("<b>%1</b>  %2  -  %3").arg(o["username"].toString(), o["stars"].isNull() ? QString() : QString::number(o["stars"].toInt()) + " / 5", o["created_at"].toString())));
    auto* body = new QLabel(o["body"].toString());
    body->setWordWrap(true);
    body->setTextInteractionFlags(Qt::TextSelectableByMouse);
    cl->addWidget(body);
    if (ctx.signedIn()) {
      auto* rep = new QPushButton("Report");
      rep->setFlat(true);
      const int rid = o["id"].toInt();
      connect(rep, &QPushButton::clicked, this, [this, id, rid] {
        bool ok = false;
        const QString why = QInputDialog::getText(this, "Report review", "What is wrong with this review?", QLineEdit::Normal, {}, &ok);
        if (!ok || why.trimmed().size() < 3) return;
        ctx.client->send("POST", QString("/api/v1/apps/%1/report").arg(id), {{"reason", why.trimmed()}, {"review_id", rid}}, [this](const store::ApiReply& r) { ctx.toast(r.ok() ? "Report sent to the moderators." : r.error, !r.ok()); });
      });
      cl->addWidget(rep, 0, Qt::AlignLeft);
    }
    v->addWidget(card);
  }
  if (ctx.signedIn() && av == "published") {
    auto* rep = new QPushButton("Report this application");
    connect(rep, &QPushButton::clicked, this, [this, id] {
      bool ok = false;
      const QString why = QInputDialog::getText(this, "Report application", "Why are you reporting this application?", QLineEdit::Normal, {}, &ok);
      if (!ok || why.trimmed().size() < 3) return;
      ctx.client->send("POST", QString("/api/v1/apps/%1/report").arg(id), {{"reason", why.trimmed()}}, [this](const store::ApiReply& r) { ctx.toast(r.ok() ? "Report sent to the moderators." : r.error, !r.ok()); });
    });
    v->addWidget(rep, 0, Qt::AlignLeft);
  }
  v->addStretch(1);
  col_->addWidget(body_);
}

}  // namespace screw::store_ui
