#include <QDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include "pages.h"

namespace screw::store_ui {

QTableWidget* AdminPage::table(const QStringList& headers) {
  auto* t = new QTableWidget(0, static_cast<int>(headers.size()));
  t->setHorizontalHeaderLabels(headers);
  t->setSelectionBehavior(QAbstractItemView::SelectRows);
  t->setSelectionMode(QAbstractItemView::SingleSelection);
  t->setEditTriggers(QAbstractItemView::NoEditTriggers);
  t->horizontalHeader()->setStretchLastSection(true);
  t->verticalHeader()->setVisible(false);
  return t;
}

static void fill(QTableWidget* t, const QJsonArray& rows, const QStringList& keys, const QString& idKey) {
  t->setRowCount(0);
  for (const QJsonValue& rv : rows) {
    const QJsonObject o = rv.toObject();
    const int r = t->rowCount();
    t->insertRow(r);
    for (int c = 0; c < keys.size(); ++c) {
      const QJsonValue v = o[keys[c]];
      auto* it = new QTableWidgetItem(v.isString() ? v.toString() : v.isNull() || v.isUndefined() ? QString() : v.isBool() ? (v.toBool() ? "yes" : "no") : v.isArray() ? QString::number(v.toArray().size()) : QString::number(v.toDouble(), 'g', 12));
      if (c == 0) it->setData(Qt::UserRole, o[idKey].toVariant());
      t->setItem(r, c, it);
    }
  }
  t->resizeColumnsToContents();
}

static QVariant selId(QTableWidget* t) {
  const auto s = t->selectedItems();
  return s.isEmpty() ? QVariant() : t->item(s.first()->row(), 0)->data(Qt::UserRole);
}

AdminPage::AdminPage(Ctx& c, QWidget* p) : Page(c, p) {
  auto* v = new QVBoxLayout(this);
  v->setContentsMargins(28, 22, 28, 20);
  v->addWidget(heading("Administration", 22));
  tabs_ = new QTabWidget;
  v->addWidget(tabs_, 1);

  auto page = [this](QWidget* w, const QString& title) { tabs_->addTab(w, title); };
  auto withButtons = [](QWidget* t, std::initializer_list<QPushButton*> bs) {
    auto* w = new QWidget;
    auto* l = new QVBoxLayout(w);
    auto* r = new QHBoxLayout;
    for (auto* b : bs) r->addWidget(b);
    r->addStretch(1);
    l->addLayout(r);
    l->addWidget(t, 1);
    return w;
  };
  auto btn = [](const QString& t) { return new QPushButton(t); };

  // review queue
  queue_ = table({"App", "Name", "Version", "Developer", "Size", "Scan", "Uploaded", "Permissions"});
  auto *ap = btn("Approve and sign"), *rj = btn("Reject...");
  ap->setObjectName("primary");
  page(withButtons(queue_, {ap, rj}), "Review queue");
  connect(ap, &QPushButton::clicked, this, [this] {
    const QVariant id = selId(queue_);
    if (!id.isValid()) return;
    if (!confirm(this, "Approve", "Sign and publish this version? Check its permissions and scan result first.", "Approve")) return;
    ctx.client->send("POST", QString("/api/v1/admin/versions/%1/approve").arg(id.toInt()), {}, [this](const store::ApiReply& r) {
      ctx.toast(r.ok() ? "Published and signed." : r.error, !r.ok());
      loadAll();
    });
  });
  connect(rj, &QPushButton::clicked, this, [this] {
    const QVariant id = selId(queue_);
    if (!id.isValid()) return;
    bool ok = false;
    const QString note = QInputDialog::getText(this, "Reject", "Reason (shown to the developer):", QLineEdit::Normal, {}, &ok);
    if (!ok) return;
    ctx.client->send("POST", QString("/api/v1/admin/versions/%1/reject").arg(id.toInt()), {{"note", note.trimmed()}}, [this](const store::ApiReply& r) {
      ctx.toast(r.ok() ? "Rejected." : r.error, !r.ok());
      loadAll();
    });
  });

  // applications
  apps_ = table({"App", "Name", "Availability", "Featured", "Version"});
  auto *ft = btn("Toggle featured"), *td = btn("Take down...");
  page(withButtons(apps_, {ft, td}), "Applications");
  connect(ft, &QPushButton::clicked, this, [this] {
    const QVariant id = selId(apps_);
    if (!id.isValid()) return;
    const auto sel = apps_->selectedItems();
    const bool now = apps_->item(sel.first()->row(), 3)->text() == "yes";
    ctx.client->send("POST", QString("/api/v1/admin/apps/%1/feature?featured=%2").arg(id.toString(), now ? "false" : "true"), {}, [this](const store::ApiReply& r) {
      if (!r.ok()) ctx.toast(r.error, true);
      loadAll();
    });
  });
  connect(td, &QPushButton::clicked, this, [this] {
    const QVariant id = selId(apps_);
    if (!id.isValid()) return;
    bool ok = false;
    const QString note = QInputDialog::getText(this, "Take down", "Reason:", QLineEdit::Normal, {}, &ok);
    if (!ok) return;
    ctx.client->send("POST", QString("/api/v1/admin/apps/%1/takedown").arg(id.toString()), {{"note", note.trimmed()}}, [this](const store::ApiReply& r) {
      ctx.toast(r.ok() ? "Application removed." : r.error, !r.ok());
      loadAll();
    });
  });

  // users
  users_ = table({"ID", "User", "Email", "Role", "Banned", "Created", "Last login"});
  auto *role = btn("Change role..."), *ban = btn("Ban / unban");
  page(withButtons(users_, {role, ban}), "Users");
  connect(role, &QPushButton::clicked, this, [this] {
    const QVariant id = selId(users_);
    if (!id.isValid()) return;
    bool ok = false;
    const QString r = QInputDialog::getItem(this, "Role", "New role:", {"user", "developer", "moderator", "admin"}, 0, false, &ok);
    if (!ok) return;
    ctx.client->send("PATCH", QString("/api/v1/admin/users/%1/role").arg(id.toInt()), {{"role", r}}, [this](const store::ApiReply& rr) {
      ctx.toast(rr.ok() ? "Role changed." : rr.error, !rr.ok());
      loadAll();
    });
  });
  connect(ban, &QPushButton::clicked, this, [this] {
    const QVariant id = selId(users_);
    if (!id.isValid()) return;
    const bool banned = users_->item(users_->selectedItems().first()->row(), 4)->text() == "yes";
    ctx.client->send("POST", QString("/api/v1/admin/users/%1/ban?unban=%2").arg(id.toInt()).arg(banned ? "true" : "false"), {}, [this](const store::ApiReply& r) {
      ctx.toast(r.ok() ? "Done." : r.error, !r.ok());
      loadAll();
    });
  });

  // developers
  devs_ = table({"ID", "User", "Display name", "Website", "Verified"});
  auto* vf = btn("Toggle verified");
  page(withButtons(devs_, {vf}), "Developers");
  connect(vf, &QPushButton::clicked, this, [this] {
    const QVariant id = selId(devs_);
    if (!id.isValid()) return;
    const bool now = devs_->item(devs_->selectedItems().first()->row(), 4)->text() == "yes";
    ctx.client->send("POST", QString("/api/v1/admin/developers/%1/verify?verified=%2").arg(id.toInt()).arg(now ? "false" : "true"), {}, [this](const store::ApiReply& r) {
      if (!r.ok()) ctx.toast(r.error, true);
      loadAll();
    });
  });

  // categories
  cats_ = table({"Slug", "Name", "Apps"});
  auto *ca = btn("Add category..."), *cd = btn("Delete category");
  page(withButtons(cats_, {ca, cd}), "Categories");
  connect(ca, &QPushButton::clicked, this, [this] {
    bool ok = false;
    const QString n = QInputDialog::getText(this, "New category", "Name:", QLineEdit::Normal, {}, &ok);
    if (!ok) return;
    ctx.client->send("POST", "/api/v1/admin/categories", {{"name", n.trimmed()}}, [this](const store::ApiReply& r) {
      ctx.toast(r.ok() ? "Category added." : r.error, !r.ok());
      loadAll();
    });
  });
  connect(cd, &QPushButton::clicked, this, [this] {
    const QVariant id = selId(cats_);
    if (!id.isValid() || !confirm(this, "Delete category", "Delete this category?", "Delete", true)) return;
    ctx.client->send("DELETE", "/api/v1/admin/categories/" + id.toString(), {}, [this](const store::ApiReply& r) {
      ctx.toast(r.ok() ? "Deleted." : r.error, !r.ok());
      loadAll();
    });
  });

  // reports
  reports_ = table({"ID", "App", "User", "Reason", "Review", "Created"});
  auto *rs = btn("Resolve"), *rd = btn("Dismiss"), *rh = btn("Hide reported review");
  page(withButtons(reports_, {rs, rd, rh}), "Reports");
  auto resolve = [this](bool dismiss) {
    const QVariant id = selId(reports_);
    if (!id.isValid()) return;
    ctx.client->send("POST", QString("/api/v1/admin/reports/%1/resolve?dismiss=%2").arg(id.toInt()).arg(dismiss ? "true" : "false"), {}, [this](const store::ApiReply& r) {
      if (!r.ok()) ctx.toast(r.error, true);
      loadAll();
    });
  };
  connect(rs, &QPushButton::clicked, this, [resolve] { resolve(false); });
  connect(rd, &QPushButton::clicked, this, [resolve] { resolve(true); });
  connect(rh, &QPushButton::clicked, this, [this] {
    const auto sel = reports_->selectedItems();
    if (sel.isEmpty()) return;
    const QString rid = reports_->item(sel.first()->row(), 4)->text();
    if (rid.isEmpty() || rid == "0") return ctx.toast("This report is not about a review.", true);
    ctx.client->send("POST", QString("/api/v1/admin/reviews/%1/hide").arg(rid.toInt()), {}, [this](const store::ApiReply& r) { ctx.toast(r.ok() ? "Review hidden." : r.error, !r.ok()); });
  });

  // audit
  audit_ = table({"When", "User", "Action", "Target", "Detail", "IP"});
  page(audit_, "Audit log");

  // analytics + health + settings
  auto* ov = new QWidget;
  auto* ol = new QVBoxLayout(ov);
  analytics_ = new QLabel;
  analytics_->setTextFormat(Qt::PlainText);
  analytics_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
  health_ = new QLabel;
  health_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
  regOpen_ = btn("");
  ol->addWidget(heading("Analytics", 16));
  ol->addWidget(analytics_);
  ol->addWidget(heading("Server health", 16));
  ol->addWidget(health_);
  ol->addWidget(heading("Registration", 16));
  ol->addWidget(regOpen_, 0, Qt::AlignLeft);
  ol->addWidget(muted("Review of uploaded packages is always required and cannot be switched off."));
  ol->addStretch(1);
  page(ov, "Overview");
  connect(regOpen_, &QPushButton::clicked, this, [this] {
    const bool open = regOpen_->property("open").toBool();
    ctx.client->send("PUT", "/api/v1/admin/settings/registration_open", {{"value", open ? "0" : "1"}}, [this](const store::ApiReply& r) {
      if (!r.ok()) ctx.toast(r.error, true);
      loadAll();
    });
  });
}

void AdminPage::refresh() { loadAll(); }

void AdminPage::loadAll() {
  if (!ctx.isMod()) return;
  auto get = [this](const QString& path, std::function<void(const QJsonDocument&)> f) {
    ctx.client->get(path, [this, f](const store::ApiReply& r) {
      if (!r.ok()) return ctx.toast(r.error, true);
      f(r.json);
    });
  };
  get("/api/v1/admin/queue", [this](const QJsonDocument& d) {
    QJsonArray rows;
    for (QJsonValue v : d.array()) {
      QJsonObject o = v.toObject();
      o["size"] = humanSize(static_cast<qint64>(o["size_bytes"].toDouble()));
      QStringList p;
      for (const QJsonValue& x : o["permissions"].toArray()) p << x.toString();
      o["perms"] = p.join(", ");
      rows.append(o);
    }
    fill(queue_, rows, {"app_id", "name", "version", "developer", "size", "scan", "uploaded", "perms"}, "version_id");
  });
  get("/api/v1/admin/reports", [this](const QJsonDocument& d) { fill(reports_, d.array(), {"id", "app_id", "username", "reason", "review_id", "at"}, "id"); });
  get("/api/v1/apps?limit=100", [this](const QJsonDocument& d) {
    const QJsonArray a = d.isArray() ? d.array() : d.object()["items"].toArray();
    fill(apps_, a, {"app_id", "name", "availability", "featured", "version"}, "app_id");
  });
  if (!ctx.isAdmin()) return;
  get("/api/v1/admin/users", [this](const QJsonDocument& d) { fill(users_, d.array(), {"id", "username", "email", "role", "banned", "created_at", "last_login_at"}, "id"); });
  get("/api/v1/admin/developers", [this](const QJsonDocument& d) { fill(devs_, d.array(), {"id", "username", "display_name", "website", "verified"}, "id"); });
  get("/api/v1/categories", [this](const QJsonDocument& d) { fill(cats_, d.array(), {"slug", "name", "count"}, "slug"); });
  get("/api/v1/admin/audit?limit=200", [this](const QJsonDocument& d) { fill(audit_, d.array(), {"at", "username", "action", "target", "detail", "ip"}, "id"); });
  get("/api/v1/admin/analytics", [this](const QJsonDocument& d) {
    const QJsonObject o = d.object();
    QStringList l{QString("Users: %1   Developers: %2").arg(o["users"].toInt()).arg(o["developers"].toInt()),
                  QString("Published applications: %1   Pending versions: %2   Open reports: %3").arg(o["applications_published"].toInt()).arg(o["pending_versions"].toInt()).arg(o["open_reports"].toInt()),
                  QString("Downloads: %1 total, %2 in the last 7 days").arg(o["downloads_total"].toInt()).arg(o["downloads_7d"].toInt()), "Top applications:"};
    for (const QJsonValue& t : o["top_apps"].toArray()) l << QString("  %1 - %2").arg(t.toObject()["name"].toString()).arg(t.toObject()["downloads"].toInt());
    analytics_->setText(l.join("\n"));
  });
  get("/api/v1/admin/health", [this](const QJsonDocument& d) {
    const QJsonObject o = d.object();
    health_->setText(QString("Status %1, version %2\nDatabase %3, packages %4, free disk %5\nMalware scanner: %6\nMigrations: %7")
                         .arg(o["status"].toString(), o["version"].toString(), humanSize(static_cast<qint64>(o["db_bytes"].toDouble())), humanSize(static_cast<qint64>(o["packages_dir_bytes"].toDouble())),
                              humanSize(static_cast<qint64>(o["disk_free_bytes"].toDouble())), o["scanner"].toString(), QString::number(o["migrations"].toArray().size())));
  });
  get("/api/v1/admin/settings", [this](const QJsonDocument& d) {
    const bool open = d.object()["registration_open"].toString() == "1";
    regOpen_->setProperty("open", open);
    regOpen_->setText(open ? "Registration is open - click to close it" : "Registration is closed - click to open it");
  });
}

}  // namespace screw::store_ui
