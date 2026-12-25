#include "pages_apt.h"

#include <QApplication>
#include <QButtonGroup>
#include <QDialog>
#include <QFontMetrics>
#include <QGridLayout>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTextEdit>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

using namespace screw::pkg;

namespace screw::store_ui {
namespace {

constexpr int kMaxShown = 600;

QPixmap letterTile(const QString& name, int px) {
  QPixmap pm(px, px);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  const uint h = qHash(name.toLower()) % 360;
  p.setBrush(QColor::fromHsv(static_cast<int>(h), 140, 190));
  p.setPen(Qt::NoPen);
  p.drawRoundedRect(QRectF(0, 0, px, px), px * 0.22, px * 0.22);
  p.setPen(Qt::white);
  QFont f = p.font();
  f.setBold(true);
  f.setPixelSize(static_cast<int>(px * 0.5));
  p.setFont(f);
  p.drawText(QRect(0, 0, px, px), Qt::AlignCenter, name.left(1).toUpper());
  return pm;
}

QString planHtml(const Plan& p) {
  auto section = [](const QString& title, const QList<PlanItem>& items, bool showVersion) {
    if (items.isEmpty()) return QString();
    QString s = "<p><b>" + title + " (" + QString::number(items.size()) + ")</b><br>";
    int n = 0;
    for (const PlanItem& i : items) {
      if (++n > 60) {
        s += "&hellip; and " + QString::number(items.size() - 60) + " more<br>";
        break;
      }
      s += i.name.toHtmlEscaped();
      if (showVersion && !i.version.isEmpty()) s += " <span style='color:gray'>" + i.version.toHtmlEscaped() + "</span>";
      s += "<br>";
    }
    return s + "</p>";
  };
  QString html;
  html += section("Will be installed", p.installs, true);
  html += section("Will be updated", p.upgrades, true);
  html += section("Will be removed", p.removes, false);
  html += "<p>";
  if (p.downloadBytes > 0) html += "Download size: <b>" + formatSize(p.downloadBytes) + "</b><br>";
  html += p.diskDelta >= 0 ? "Extra disk space used: <b>" + formatSize(p.diskDelta) + "</b>" : "Disk space freed: <b>" + formatSize(-p.diskDelta) + "</b>";
  html += "</p>";
  return html;
}

}  // namespace

AptPage::AptPage(Ctx& c, QWidget* p) : Page(c, p), client_(std::make_unique<PackageClient>()) { init(); }
AptPage::AptPage(Ctx& c, std::unique_ptr<PackageClient> client, QWidget* p) : Page(c, p), client_(std::move(client)) { init(); }

AptPage::~AptPage() {
  if (worker_) {
    worker_->wait();  // never destroy the catalogue while a thread is still filling it
  }
}

void AptPage::init() {
  auto* col = new QVBoxLayout(this);
  col->setContentsMargins(28, 8, 28, 12);
  col->setSpacing(8);

  col->addWidget(heading("Ubuntu apps"));
  col->addWidget(muted("Applications from the official Ubuntu 24.04 LTS repositories. Installing, removing and updating asks for your administrator password."));

  auto* top = new QHBoxLayout;
  viewGroup_ = new QButtonGroup(this);
  viewGroup_->setExclusive(true);
  const char* names[3] = {"Available", "Installed", "Updates"};
  for (int i = 0; i < 3; ++i) {
    viewBtn_[i] = new QPushButton(names[i]);
    viewBtn_[i]->setObjectName("chip");
    viewBtn_[i]->setCheckable(true);
    viewBtn_[i]->setMinimumWidth(QFontMetrics(viewBtn_[i]->font()).horizontalAdvance(QString(names[i]) + " (99)") + 36);
    viewGroup_->addButton(viewBtn_[i], i);
    top->addWidget(viewBtn_[i]);
  }
  viewBtn_[0]->setChecked(true);
  connect(viewGroup_, &QButtonGroup::idClicked, this, [this](int id) { setView(static_cast<View>(id)); });
  search_ = new QLineEdit;
  search_->setPlaceholderText("Search by name or description");
  search_->setClearButtonEnabled(true);
  search_->setMaximumWidth(360);
  search_->setMinimumWidth(200);
  connect(search_, &QLineEdit::textChanged, this, [this](const QString& t) {
    query_ = t.trimmed();
    rebuildList();
  });
  top->addSpacing(12);
  top->addWidget(search_, 1);
  top->addStretch(1);
  updateAll_ = new QPushButton("Update all");
  updateAll_->setObjectName("primary");
  updateAll_->hide();
  connect(updateAll_, &QPushButton::clicked, this, [this] { runPlan(Op::UpgradeAll, {}); });
  top->addWidget(updateAll_);
  refreshLists_ = new QPushButton("Refresh package lists");
  refreshLists_->setToolTip("Download the newest package lists from Ubuntu (asks for your administrator password)");
  connect(refreshLists_, &QPushButton::clicked, this, [this] {
    opIsRefresh_ = true;
    opText_ = "Refreshing package lists";
    setBusy(true);
    progressText_->setText(opText_ + " ...");
    client_->refresh();
  });
  top->addWidget(refreshLists_);
  col->addLayout(top);

  auto* cats = new QGridLayout;
  cats->setHorizontalSpacing(6);
  cats->setVerticalSpacing(6);
  catGroup_ = new QButtonGroup(this);
  catGroup_->setExclusive(true);
  struct C { QString id, label; };
  QList<C> cl{{"", "All"}};
  for (Category k : {Category::Internet, Category::Development, Category::Education, Category::Graphics, Category::Multimedia, Category::Office, Category::SystemUtilities, Category::Accessories})
    cl.append({categoryId(k), categoryName(k)});
  int idx = 0;
  for (const C& c : cl) {
    auto* b = new QPushButton(c.label);
    b->setObjectName("chip");
    b->setCheckable(true);
    b->setProperty("catId", c.id);
    // never let the row squeeze a chip below its text (the style sheet adds padding after sizeHint is taken)
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    catGroup_->addButton(b, idx++);
    cats->addWidget(b, (idx - 1) / 5, (idx - 1) % 5);
    if (c.id.isEmpty()) b->setChecked(true);
  }
  connect(catGroup_, &QButtonGroup::buttonClicked, this, [this](QAbstractButton* b) { setCategory(b->property("catId").toString()); });
  col->addLayout(cats);

  status_ = new QLabel;
  status_->setObjectName("muted");
  status_->setWordWrap(true);
  col->addWidget(status_);

  auto* split = new QSplitter;
  list_ = new QListWidget;
  list_->setIconSize(QSize(40, 40));
  list_->setUniformItemSizes(true);
  list_->setSpacing(1);
  list_->setMinimumWidth(320);
  split->addWidget(list_);

  auto* detail = new QWidget;
  auto* dl = new QVBoxLayout(detail);
  dl->setContentsMargins(16, 4, 4, 4);
  dName_ = heading("Select an app", 20);
  dName_->setWordWrap(true);
  dl->addWidget(dName_);
  dSummary_ = new QLabel;
  dSummary_->setWordWrap(true);
  dl->addWidget(dSummary_);
  dFacts_ = new QLabel;
  dFacts_->setWordWrap(true);
  dFacts_->setTextFormat(Qt::RichText);
  dFacts_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  dl->addWidget(dFacts_);
  action_ = new QPushButton;
  action_->setObjectName("primary");
  action_->setFixedWidth(190);
  action_->hide();
  connect(action_, &QPushButton::clicked, this, [this] {
    if (selected_.isEmpty()) return;
    const AppInfo a = cat_->info(selected_, false);
    if (a.package.isEmpty()) return;
    if (!a.installed) runPlan(Op::Install, {a.package});
    else if (a.upgradable && action_->property("mode").toString() == "update") runPlan(Op::Upgrade, {a.package});
    else runPlan(Op::Remove, {a.package});
  });
  dl->addWidget(action_);
  auto* scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  dDesc_ = new QLabel;
  dDesc_->setWordWrap(true);
  dDesc_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
  dDesc_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  scroll->setWidget(dDesc_);
  dl->addWidget(scroll, 1);
  split->addWidget(detail);
  split->setStretchFactor(0, 3);
  split->setStretchFactor(1, 4);
  col->addWidget(split, 1);

  progressBox_ = new QWidget;
  auto* pl = new QVBoxLayout(progressBox_);
  pl->setContentsMargins(0, 0, 0, 0);
  auto* prow = new QHBoxLayout;
  progressText_ = new QLabel;
  prow->addWidget(progressText_, 1);
  logToggle_ = new QPushButton("Details");
  logToggle_->setCheckable(true);
  prow->addWidget(logToggle_);
  pl->addLayout(prow);
  bar_ = new QProgressBar;
  bar_->setRange(0, 100);
  pl->addWidget(bar_);
  log_ = new QPlainTextEdit;
  log_->setReadOnly(true);
  log_->setMaximumBlockCount(2000);
  log_->setMaximumHeight(140);
  log_->hide();
  pl->addWidget(log_);
  connect(logToggle_, &QPushButton::toggled, log_, &QWidget::setVisible);
  progressBox_->hide();
  col->addWidget(progressBox_);

  connect(list_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* it) {
    if (it) showDetails(it->data(Qt::UserRole).toString());
  });

  connect(client_.get(), &PackageClient::started, this, [this](const QString&) { progressText_->setText(opText_ + " ..."); });
  connect(client_.get(), &PackageClient::rejected, this, [this](const QString& name, const QString& text) {
    setBusy(false);
    ctx.toast(name == "NotAuthorized" ? "Cancelled: administrator authentication was not completed." : text, name != "NotAuthorized");
    if (name == "PlanMismatch") loadCatalogue();
  });
  connect(client_.get(), &PackageClient::progress, this, [this](const QString&, const QString& phase, double pct, const QString& msg) {
    if (phase == "download") {
      progressText_->setText("Downloading ... " + QString::number(pct, 'f', 0) + "%");
      bar_->setRange(0, 100);
      bar_->setValue(static_cast<int>(pct));
    } else if (phase == "install") {
      progressText_->setText(msg.isEmpty() ? opText_ : msg);
      bar_->setRange(0, 100);
      bar_->setValue(static_cast<int>(pct));
    } else if (phase == "start") {
      bar_->setRange(0, 0);  // busy indicator until apt reports numbers
    }
  });
  connect(client_.get(), &PackageClient::log, this, [this](const QString&, const QString& line) { log_->appendPlainText(line); });
  connect(client_.get(), &PackageClient::finished, this, [this](const QString&, bool ok, const QString& msg) {
    setBusy(false);
    if (ok) {
      ctx.toast(opIsRefresh_ ? "Package lists updated." : (op_ == Op::Remove ? "Removed." : "Done."), false);
    } else {
      ctx.toast("Failed: " + msg, true);
      log_->appendPlainText("FAILED: " + msg);
      progressBox_->show();
      progressText_->setText("Failed: " + msg);
      logToggle_->setChecked(true);
    }
    loadCatalogue();
  });
  setBusy(false);
  updateActions();
}

void AptPage::onShown() {
  if (!ready_ && !worker_) loadCatalogue();
  else refresh();
}

void AptPage::refresh() {
  if (ready_) rebuildList();
}

void AptPage::loadCatalogue() {
  if (worker_) {
    reloadAfter_ = true;
    return;
  }
  status_->setText("Reading the Ubuntu package database ...");
  loading_ = std::make_unique<AptCatalog>();
  AptCatalog* raw = loading_.get();
  worker_ = QThread::create([raw] { raw->open(); });
  connect(worker_, &QThread::finished, this, [this] {
    worker_->deleteLater();
    worker_ = nullptr;
    cat_ = std::move(loading_);
    ready_ = true;
    updates_ = cat_->upgradable();
    rebuildList();
    emit catalogueLoaded();
    if (reloadAfter_) {
      reloadAfter_ = false;
      loadCatalogue();
    }
  });
  worker_->start();
}

int AptPage::shownCount() const { return static_cast<int>(shown_.size()); }

void AptPage::setView(View v) {
  view_ = v;
  viewBtn_[static_cast<int>(v)]->setChecked(true);
  rebuildList();
}

void AptPage::setCategory(const QString& id) {
  category_ = id;
  for (auto* b : catGroup_->buttons())
    if (b->property("catId").toString() == id) b->setChecked(true);
  rebuildList();
}

void AptPage::setQuery(const QString& q) { search_->setText(q); }

QIcon AptPage::iconFor(const AppInfo& a) const {
  const int px = 40;
  if (!a.icon.isEmpty()) {
    if (a.icon.startsWith('/') && QFileInfo::exists(a.icon)) return QIcon(a.icon);
    const QIcon t = QIcon::fromTheme(a.icon);
    if (!t.isNull()) return t;
  }
  return QIcon(letterTile(a.name, px * 2));
}

void AptPage::rebuildList() {
  if (!cat_) return;
  viewBtn_[2]->setText(updates_.isEmpty() ? "Updates" : QString("Updates (%1)").arg(updates_.size()));
  Query q;
  q.text = query_;
  if (!category_.isEmpty()) {
    q.filterCategory = true;
    q.category = categoryFromId(category_);
  }
  q.installedOnly = view_ == View::Installed;
  q.notInstalledOnly = view_ == View::Available;
  q.upgradableOnly = view_ == View::Updates;
  QList<AppInfo> all = cat_->search(q);
  if (view_ == View::Updates && category_.isEmpty() && query_.isEmpty()) {
    // upgradable() also covers non-application packages (libraries, tools): show every update, not only apps
    all = updates_;
  }
  const int total = static_cast<int>(all.size());
  shown_ = total > kMaxShown ? all.mid(0, kMaxShown) : all;

  QSignalBlocker b(list_);
  list_->clear();
  for (const AppInfo& a : shown_) {
    QString sub = a.summary;
    if (a.upgradable) sub = sub.isEmpty() ? QString("Update available") : "Update available - " + sub;
    else if (a.installed) sub = sub.isEmpty() ? QString("Installed") : "Installed - " + sub;
    auto* it = new QListWidgetItem(iconFor(a), a.name + "\n" + sub);
    it->setData(Qt::UserRole, a.package);
    it->setToolTip(a.package + " " + (a.candidateVersion.isEmpty() ? a.installedVersion : a.candidateVersion));
    list_->addItem(it);
  }
  b.unblock();

  QString s;
  if (cat_->listsMissing()) s = "The package lists are empty. Press \"Refresh package lists\" to download them from Ubuntu.";
  else if (!cat_->error().isEmpty()) s = "Could not read the package database: " + cat_->error();
  else {
    s = QString("%1 %2").arg(total).arg(total == 1 ? "app" : "apps");
    if (total > kMaxShown) s += QString(" (showing the first %1 - search or pick a category to narrow down)").arg(kMaxShown);
    if (cat_->source() == AptCatalog::Source::DebianSections)
      s += " - no AppStream data found, so apps are guessed from Debian sections. Refresh the package lists to get the full catalogue.";
  }
  status_->setText(s);
  updateAll_->setVisible(view_ == View::Updates && !updates_.isEmpty());
  updateAll_->setText(QString("Update all (%1)").arg(updates_.size()));
  updateAll_->setEnabled(!operationRunning());

  int row = -1;
  for (int i = 0; i < shown_.size(); ++i)
    if (shown_[i].package == selected_) row = i;
  if (row >= 0) list_->setCurrentRow(row);
  else if (!shown_.isEmpty()) list_->setCurrentRow(0);
  else {
    selected_.clear();
    dName_->setText(total == 0 && !cat_->listsMissing() ? "No matching apps" : "Select an app");
    dSummary_->clear();
    dFacts_->clear();
    dDesc_->clear();
    updateActions();
  }
}

void AptPage::selectPackage(const QString& name) {
  for (int i = 0; i < list_->count(); ++i)
    if (list_->item(i)->data(Qt::UserRole).toString() == name) list_->setCurrentRow(i);
}

void AptPage::showDetails(const QString& name) {
  if (!cat_) return;
  const AppInfo a = cat_->info(name);
  if (a.package.isEmpty()) return;
  selected_ = a.package;
  dName_->setText(a.name);
  dSummary_->setText(a.summary);
  QString f;
  f += "Package: <b>" + a.package.toHtmlEscaped() + "</b><br>";
  f += "Category: " + categoryName(a.category) + "<br>";
  if (a.installed) f += "Installed version: " + a.installedVersion.toHtmlEscaped() + "<br>";
  if (!a.candidateVersion.isEmpty() && (!a.installed || a.upgradable)) f += "Available version: " + a.candidateVersion.toHtmlEscaped() + "<br>";
  if (!a.installed || a.upgradable) f += "Download size: " + formatSize(a.downloadSize) + "<br>";
  f += "Installed size: " + formatSize(a.installedSize) + "<br>";
  if (!a.origin.isEmpty()) f += "Source: " + a.origin.toHtmlEscaped() + "<br>";
  if (!a.homepage.isEmpty() && (a.homepage.startsWith("https://") || a.homepage.startsWith("http://"))) f += "Website: " + a.homepage.toHtmlEscaped() + "<br>";
  dFacts_->setText(f);
  dDesc_->setText(a.description);
  updateActions();
}

void AptPage::updateActions() {
  if (selected_.isEmpty() || !cat_) {
    action_->hide();
    return;
  }
  const AppInfo a = cat_->info(selected_, false);
  action_->show();
  action_->setProperty("mode", "");
  const bool busy = operationRunning();
  if (!a.installed) {
    action_->setText("Install");
    action_->setObjectName("primary");
    action_->setEnabled(!busy && !a.candidateVersion.isEmpty());
  } else if (a.upgradable) {
    action_->setText("Update to " + a.candidateVersion.left(24));
    action_->setProperty("mode", "update");
    action_->setObjectName("primary");
    action_->setEnabled(!busy);
  } else {
    action_->setText(a.isProtected ? "Part of the system" : "Remove");
    action_->setObjectName(a.isProtected ? "" : "danger");
    action_->setEnabled(!busy && !a.isProtected);
  }
  action_->style()->unpolish(action_);
  action_->style()->polish(action_);
}

void AptPage::setBusy(bool busy) {
  progressBox_->setVisible(busy || progressBox_->isVisible());
  if (busy) {
    progressBox_->show();
    log_->clear();
    bar_->setRange(0, 0);
  } else {
    bar_->setRange(0, 100);
    if (log_->toPlainText().isEmpty() || !logToggle_->isChecked()) progressBox_->hide();
  }
  refreshLists_->setEnabled(!busy);
  updateAll_->setEnabled(!busy);
  for (auto* b : viewBtn_) b->setEnabled(true);
  updateActions();
}

bool AptPage::confirmPlan(const Plan& plan) {
  if (confirmHook_) return confirmHook_(plan);
  QDialog d(this);
  d.setWindowTitle(plan.op == Op::Remove ? "Remove software" : plan.op == Op::Install ? "Install software" : "Update software");
  auto* l = new QVBoxLayout(&d);
  l->addWidget(new QLabel("Review the changes. Nothing happens until you confirm and enter your administrator password."));
  auto* t = new QTextEdit;
  t->setReadOnly(true);
  t->setHtml(planHtml(plan));
  l->addWidget(t, 1);
  auto* bb = new QDialogButtonBox;
  auto* ok = bb->addButton(plan.op == Op::Remove ? "Remove" : plan.op == Op::Install ? "Install" : "Update", QDialogButtonBox::AcceptRole);
  ok->setObjectName(plan.op == Op::Remove ? "danger" : "primary");
  bb->addButton("Cancel", QDialogButtonBox::RejectRole);
  connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
  connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
  l->addWidget(bb);
  d.resize(520, 460);
  return d.exec() == QDialog::Accepted;
}

void AptPage::runPlan(Op op, const QStringList& targets) {
  if (!cat_ || operationRunning()) return;
  const Plan plan = cat_->plan(op, targets);
  if (!plan.ok()) {
    ctx.toast(plan.refusal, true);
    return;
  }
  if (!confirmPlan(plan)) return;
  op_ = op;
  opIsRefresh_ = false;
  opTargets_ = targets;
  QString what = op == Op::UpgradeAll ? QString("Updating all apps") : (op == Op::Remove ? "Removing " : op == Op::Install ? "Installing " : "Updating ") + targets.join(", ");
  opText_ = what;
  setBusy(true);
  progressText_->setText("Waiting for administrator authentication ...");
  client_->start(plan);
}

}  // namespace screw::store_ui
