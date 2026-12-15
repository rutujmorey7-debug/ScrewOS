#include <QComboBox>
#include <QCompleter>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QStringListModel>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

#include "pages.h"

namespace screw::store_ui {

QString encodeQuery(const QList<QPair<QString, QString>>& kv) {
  QUrlQuery q;
  for (const auto& p : kv) q.addQueryItem(p.first, p.second);
  return q.toString(QUrl::FullyEncoded);
}

static QScrollArea* scrollOf(QWidget* inner) {
  auto* sa = new QScrollArea;
  sa->setWidgetResizable(true);
  sa->setWidget(inner);
  sa->setFrameShape(QFrame::NoFrame);
  return sa;
}

// ---------------------------------------------------------------------------------------------------- Home
HomePage::HomePage(Ctx& c, QWidget* p) : Page(c, p) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  auto* inner = new QWidget;
  inner->setObjectName("page");
  col_ = new QVBoxLayout(inner);
  col_->setContentsMargins(28, 22, 28, 28);
  col_->setSpacing(10);
  outer->addWidget(scrollOf(inner));
}

void HomePage::refresh() {
  if (!ctx.client->server().isValid()) {
    if (body_) body_->deleteLater();
    body_ = emptyState("No store server configured", "Open Settings > Network and enter the address of your SCREW PLAY STORE server (https://...).", "store");
    auto* b = new QPushButton("Open Settings");
    b->setObjectName("primary");
    connect(b, &QPushButton::clicked, this, [this] { ctx.navigate("settings"); });
    body_->layout()->addWidget(b);
    static_cast<QVBoxLayout*>(body_->layout())->setAlignment(b, Qt::AlignHCenter);
    col_->addWidget(body_);
    return;
  }
  ctx.client->get("/api/v1/home", [this](const store::ApiReply& r) {
    if (body_) body_->deleteLater();
    if (!r.ok()) {
      body_ = errorState(r.error, [this] { refresh(); });
      col_->addWidget(body_);
      return;
    }
    build(r.json.object());
  });
}

void HomePage::build(const QJsonObject& h) {
  body_ = new QWidget;
  auto* v = new QVBoxLayout(body_);
  v->setContentsMargins(0, 0, 0, 0);
  v->setSpacing(6);
  QStringList sys;
  for (const QJsonValue& a : h["featured"].toArray())
    if (a.toObject()["availability"].toString() == "system") sys << a.toObject()["app_id"].toString();
  ctx.systemApps = sys;
  ctx.downloads->setSystemApps(sys);
  auto section = [&](const QString& title, const QString& note, const QJsonArray& items, const QString& emptyText) {
    v->addSpacing(10);
    v->addWidget(heading(title, 18));
    if (!note.isEmpty()) v->addWidget(muted(note));
    if (items.isEmpty()) {
      v->addWidget(muted(emptyText));
      return;
    }
    auto* g = new AppGrid(ctx);
    g->setItems(items);
    g->fitHeight();
    v->addWidget(g);
  };
  section("Featured", "Applications that ship with SCREW OS and picks from the store team.", h["featured"].toArray(), "Nothing is featured yet.");
  QJsonArray rec;
  for (const QJsonValue& a : h["trending"].toArray())
    if (a.toObject()["rating"].toObject()["count"].toInt() > 0) rec.append(a);
  section("Recommended", "Published applications that users have rated.", rec, "No rated applications yet. Rate an app after installing it to help others.");
  section("Trending", "Most downloaded in the last 7 days.", h["trending"].toArray(), "No published applications have been downloaded this week.");
  section("Recently updated", {}, h["recently_updated"].toArray(), "No published applications yet.");
  section("New releases", {}, h["new_releases"].toArray(), "No published applications yet.");
  v->addSpacing(10);
  v->addWidget(heading("Categories", 18));
  auto* cats = new QWidget;
  auto* ch = new QHBoxLayout(cats);
  ch->setContentsMargins(0, 0, 0, 0);
  auto* flow = new QWidget;
  auto* grid = new QVBoxLayout;
  Q_UNUSED(flow);
  Q_UNUSED(grid);
  int n = 0;
  QHBoxLayout* rowL = nullptr;
  auto* box = new QVBoxLayout;
  for (const QJsonValue& cv : h["categories"].toArray()) {
    if (n % 4 == 0) {
      rowL = new QHBoxLayout;
      box->addLayout(rowL);
    }
    const QJsonObject co = cv.toObject();
    auto* b = new QPushButton(QString("%1  (%2)").arg(co["name"].toString()).arg(co["count"].toInt()));
    b->setObjectName("chip");
    b->setMinimumHeight(40);
    const QString slug = co["slug"].toString();
    connect(b, &QPushButton::clicked, this, [this, slug] { ctx.openCategory(slug); });
    rowL->addWidget(b);
    ++n;
  }
  if (rowL) rowL->addStretch(1);
  ch->addLayout(box);
  v->addWidget(cats);
  v->addSpacing(10);
  v->addWidget(heading("Developer collections", 18));
  const QJsonArray devs = h["developer_collections"].toArray();
  if (devs.isEmpty()) v->addWidget(muted("No developers have published applications yet. Create a developer profile under Developer to publish yours."));
  for (const QJsonValue& d : devs) {
    const QJsonObject o = d.toObject();
    v->addWidget(new QLabel(QString("%1%2 - %3 published application(s)").arg(o["display_name"].toString(), o["verified"].toInt() ? " (verified)" : "").arg(o["apps"].toInt())));
  }
  col_->addWidget(body_);
}

// ---------------------------------------------------------------------------------------------------- Browse / Games / Search
BrowsePage::BrowsePage(Ctx& c, Mode m, QWidget* p) : Page(c, p), mode_(m) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(28, 22, 28, 12);
  outer->addWidget(heading(m == Mode::Games ? "Games" : m == Mode::Search ? "Search" : "Applications", 22));
  auto* bar = new QHBoxLayout;
  if (m == Mode::Search) {
    search_ = new QLineEdit;
    search_->setPlaceholderText("Search applications");
    search_->setClearButtonEnabled(true);
    search_->setAccessibleName("Search");
    bar->addWidget(search_, 1);
  }
  category_ = new QComboBox;
  category_->addItem("All categories", "");
  sort_ = new QComboBox;
  for (auto s : {std::pair<const char*, const char*>{"Name", "name"}, {"Recently updated", "updated"}, {"Newest", "new"}, {"Top rated", "rating"}, {"Most downloaded", "downloads"}}) sort_->addItem(s.first, s.second);
  avail_ = new QComboBox;
  avail_->addItem("Everything", "");
  avail_->addItem("Installable", "published");
  avail_->addItem("Part of SCREW OS", "system");
  avail_->addItem("Not available yet", "unavailable");
  freeOnly_ = new QPushButton("Free only");
  freeOnly_->setObjectName("chip");
  freeOnly_->setCheckable(true);
  bar->addWidget(category_);
  bar->addWidget(avail_);
  bar->addWidget(sort_);
  bar->addWidget(freeOnly_);
  if (m != Mode::Search) bar->addStretch(1);
  outer->addLayout(bar);
  count_ = muted({});
  outer->addWidget(count_);
  resultBox_ = new QVBoxLayout;
  outer->addLayout(resultBox_, 1);
  auto reload = [this] { refresh(); };
  connect(category_, &QComboBox::currentIndexChanged, this, reload);
  connect(sort_, &QComboBox::currentIndexChanged, this, reload);
  connect(avail_, &QComboBox::currentIndexChanged, this, reload);
  connect(freeOnly_, &QPushButton::toggled, this, reload);
  if (search_) {
    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(220);  // instant search: debounced while typing
    connect(search_, &QLineEdit::textChanged, timer, qOverload<>(&QTimer::start));
    connect(timer, &QTimer::timeout, this, reload);
    connect(search_, &QLineEdit::returnPressed, this, [this] {
      const QString q = search_->text().trimmed();
      if (q.isEmpty()) return;
      ctx.cfg.searchHistory.removeAll(q);
      ctx.cfg.searchHistory.prepend(q);
      while (ctx.cfg.searchHistory.size() > 12) ctx.cfg.searchHistory.removeLast();
      ctx.cfg.save();
    });
    auto* model = new QStringListModel(this);
    auto* comp = new QCompleter(model, this);
    comp->setCaseSensitivity(Qt::CaseInsensitive);
    comp->setFilterMode(Qt::MatchContains);
    search_->setCompleter(comp);
    connect(search_, &QLineEdit::textEdited, this, [this, model](const QString& t) {
      if (t.trimmed().isEmpty() || !ctx.client->server().isValid()) return;
      ctx.client->get("/api/v1/search/suggest?" + encodeQuery({{"q", t.trimmed().left(40)}}), [model](const store::ApiReply& r) {
        QStringList s;
        for (const QJsonValue& v : r.json.array()) s << v.toString();
        model->setStringList(s);
      });
    });
  }
}

void BrowsePage::focusSearch() {
  if (search_) {
    search_->setFocus();
    search_->selectAll();
  }
}

void BrowsePage::setCategory(const QString& slug) {
  const int i = category_->findData(slug);
  if (i >= 0) category_->setCurrentIndex(i);
}

void BrowsePage::setQuery(const QString& q) {
  if (search_) search_->setText(q);
}

void BrowsePage::loadCategories() {
  if (loadingCats_ || category_->count() > 1 || !ctx.client->server().isValid()) return;
  loadingCats_ = true;
  ctx.client->get("/api/v1/categories", [this](const store::ApiReply& r) {
    loadingCats_ = false;
    const QString cur = category_->currentData().toString();
    QSignalBlocker b(category_);
    for (const QJsonValue& v : r.json.array()) category_->addItem(v.toObject()["name"].toString(), v.toObject()["slug"].toString());
    const int i = category_->findData(cur);
    if (i >= 0) category_->setCurrentIndex(i);
  });
}

void BrowsePage::showHistory() {
  if (historyBox_) historyBox_->deleteLater();
  historyBox_ = new QWidget;
  auto* v = new QVBoxLayout(historyBox_);
  v->addWidget(heading("Recent searches", 16));
  if (ctx.cfg.searchHistory.isEmpty()) v->addWidget(muted("Your searches will appear here."));
  for (const QString& q : ctx.cfg.searchHistory) {
    auto* b = new QPushButton(q);
    b->setStyleSheet("text-align: left;");
    connect(b, &QPushButton::clicked, this, [this, q] { search_->setText(q); });
    v->addWidget(b);
  }
  if (!ctx.cfg.searchHistory.isEmpty()) {
    auto* clear = new QPushButton("Clear search history");
    connect(clear, &QPushButton::clicked, this, [this] {
      ctx.cfg.searchHistory.clear();
      ctx.cfg.save();
      showHistory();
    });
    v->addWidget(clear, 0, Qt::AlignLeft);
  }
  v->addStretch(1);
  resultBox_->addWidget(historyBox_);
}

void BrowsePage::refresh() {
  if (result_) {
    result_->deleteLater();
    result_ = nullptr;
  }
  if (historyBox_) {
    historyBox_->deleteLater();
    historyBox_ = nullptr;
  }
  if (!ctx.client->server().isValid()) {
    result_ = emptyState("No store server configured", "Open Settings > Network to connect to a SCREW PLAY STORE server.", "store");
    resultBox_->addWidget(result_);
    count_->clear();
    return;
  }
  loadCategories();
  if (mode_ == Mode::Search && search_->text().trimmed().isEmpty()) {
    count_->clear();
    showHistory();
    return;
  }
  QList<QPair<QString, QString>> kv{{"sort", sort_->currentData().toString()}, {"limit", "100"}};
  if (mode_ == Mode::Games) kv << QPair<QString, QString>{"games", "true"};
  if (mode_ == Mode::Search) kv << QPair<QString, QString>{"q", search_->text().trimmed()};
  if (!category_->currentData().toString().isEmpty()) kv << QPair<QString, QString>{"category", category_->currentData().toString()};
  if (!avail_->currentData().toString().isEmpty()) kv << QPair<QString, QString>{"availability", avail_->currentData().toString()};
  if (freeOnly_->isChecked()) kv << QPair<QString, QString>{"free", "true"};
  count_->setText("Loading...");
  ctx.client->get("/api/v1/apps?" + encodeQuery(kv), [this](const store::ApiReply& r) {
    if (result_) result_->deleteLater();
    result_ = nullptr;
    if (!r.ok()) {
      count_->clear();
      result_ = errorState(r.error, [this] { refresh(); });
    } else {
      const QJsonArray items = r.json.object()["items"].toArray();
      count_->setText(QString("%1 result(s)").arg(r.json.object()["total"].toInt()));
      if (items.isEmpty()) {
        result_ = mode_ == Mode::Games ? emptyState("No games published yet", "Games published by developers will appear here. Developers can publish a game from the Developer page.", "mediaplayer")
                                       : emptyState("No applications match", mode_ == Mode::Search ? "Try another search term or clear the filters." : "Nothing matches these filters.");
      } else {
        auto* g = new AppGrid(ctx);
        g->setItems(items);
        result_ = g;
      }
    }
    resultBox_->addWidget(result_, 1);
  });
}

// ---------------------------------------------------------------------------------------------------- Categories
CategoriesPage::CategoriesPage(Ctx& c, QWidget* p) : Page(c, p) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(28, 22, 28, 12);
  outer->addWidget(heading("Categories", 22));
  box_ = new QVBoxLayout;
  outer->addLayout(box_, 1);
}

void CategoriesPage::refresh() {
  while (QLayoutItem* it = box_->takeAt(0)) {
    if (it->widget()) it->widget()->deleteLater();
    delete it;
  }
  if (!ctx.client->server().isValid()) {
    box_->addWidget(emptyState("No store server configured", "Open Settings > Network.", "store"));
    return;
  }
  ctx.client->get("/api/v1/categories", [this](const store::ApiReply& r) {
    while (QLayoutItem* it = box_->takeAt(0)) {
      if (it->widget()) it->widget()->deleteLater();
      delete it;
    }
    if (!r.ok()) {
      box_->addWidget(errorState(r.error, [this] { refresh(); }));
      return;
    }
    auto* list = new QWidget;
    auto* v = new QVBoxLayout(list);
    for (const QJsonValue& cv : r.json.array()) {
      const QJsonObject c = cv.toObject();
      auto* b = new QPushButton(QString("%1    %2 application(s)").arg(c["name"].toString()).arg(c["count"].toInt()));
      b->setMinimumHeight(48);
      b->setStyleSheet("text-align: left; padding-left: 18px;");
      const QString slug = c["slug"].toString();
      connect(b, &QPushButton::clicked, this, [this, slug] { ctx.openCategory(slug); });
      v->addWidget(b);
    }
    v->addStretch(1);
    box_->addWidget(scrollOf(list));
  });
}

}  // namespace screw::store_ui
