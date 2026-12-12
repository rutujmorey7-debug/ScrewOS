// Settings > Keyboard shortcuts: every desktop shortcut from the ShortcutManager, searchable, with recording, conflict handling
// and reset. Nothing here is decorative: the manager owns the assignments and the shell's QShortcuts follow it immediately.
#include <QEvent>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <map>

#include "../shell_context.h"
#include "../shortcut_manager.h"
#include "page_helpers.h"
#include "settings_catalog.h"
#include "settings_pages.h"

namespace screw::settings {
using shell::ShellContext;
using shell::ShortcutManager;
namespace {

/// Records one key combination. While it has the keyboard, desktop shortcuts are suspended so the keys reach the editor.
class KeyRecorder : public QKeySequenceEdit {
 public:
  KeyRecorder(ShortcutManager& m, QWidget* parent) : QKeySequenceEdit(parent), m_(m) {}

 protected:
  void focusInEvent(QFocusEvent* e) override {
    m_.setSuspended(true);
    QKeySequenceEdit::focusInEvent(e);
  }
  void focusOutEvent(QFocusEvent* e) override {
    m_.setSuspended(false);
    QKeySequenceEdit::focusOutEvent(e);
    if (onLeave) onLeave();
  }
  bool event(QEvent* e) override {
    if (e->type() == QEvent::ShortcutOverride) {  // make sure the desktop shortcuts never swallow the key being recorded
      e->accept();
      return true;
    }
    return QKeySequenceEdit::event(e);
  }

 public:
  std::function<void()> onLeave;

 private:
  ShortcutManager& m_;
};

QString reasonText(ShortcutManager::Result r) {
  switch (r) {
    case ShortcutManager::Result::Invalid: return "That is not a usable shortcut. Use Ctrl, Alt or the Win key together with another key (function keys work alone).";
    case ShortcutManager::Result::Reserved: return "That combination is reserved for basic editing or is a modifier on its own, so it cannot be used.";
    default: return "The shortcut could not be set.";
  }
}

class ShortcutsPage : public SettingsPage {
 public:
  explicit ShortcutsPage(ShellContext& ctx)
      : SettingsPage("Keyboard shortcuts", "Search the shortcuts, change a key by clicking it, and press the new combination."), mgr_(ctx.shortcuts()) {
    auto* top = new QWidget(widget());
    auto* h = new QHBoxLayout(top);
    h->setContentsMargins(0, 0, 0, 0);
    search_ = new QLineEdit(top);
    search_->setObjectName("shortcutSearch");
    search_->setPlaceholderText("Search shortcuts or keys (for example “snap” or “Win+E”)");
    search_->setClearButtonEnabled(true);
    auto* resetAll = new QPushButton("Reset all to defaults", top);
    resetAll->setObjectName("shortcutResetAll");
    h->addWidget(search_, 1);
    h->addWidget(resetAll);
    addCard(top);
    status_ = new QLabel(widget());
    status_->setObjectName("shortcutStatus");
    status_->setWordWrap(true);
    status_->hide();
    body()->addWidget(status_);
    note_ = new QLabel("These shortcuts work in every app that runs inside the SCREW OS desktop. Programs that open as separate Wayland windows (a web browser, for example) get their keys from the compositor and are not affected by this page.", widget());
    note_->setWordWrap(true);
    note_->setObjectName("muted");
    body()->addWidget(note_);

    QString cat;
    for (const auto& a : mgr_.actions()) {
      if (a.category != cat) {
        cat = a.category;
        auto* l = new QLabel(cat, widget());
        l->setObjectName("sectionTitle");
        body()->addWidget(l);
        sections_[cat] = l;
      }
      rows_.push_back(makeRow(a));
    }
    connect(search_, &QLineEdit::textChanged, this, [this] { applyFilter(); });
    connect(resetAll, &QPushButton::clicked, this, [this] {
      if (!SettingsDialog::confirm(this, "Reset all shortcuts", "Every keyboard shortcut returns to its default.", "Reset", true)) return;
      mgr_.resetAll();
      say("All shortcuts were reset to their defaults.", false);
    });
    connect(&mgr_, &ShortcutManager::changed, this, [this] { refreshRows(); });
    refreshRows();
  }
  void refresh() override { refreshRows(); }

 private:
  struct Row {
    QString id;
    SettingsCard* card = nullptr;
    QPushButton* keys = nullptr;
    KeyRecorder* rec = nullptr;
    QPushButton* reset = nullptr;
    QPushButton* clear = nullptr;
    QString category;
  };

  void say(const QString& text, bool error) {
    status_->setText(text);
    status_->setStyleSheet(error ? "color:#F87171;" : "color:#4ADE80;");
    status_->setVisible(!text.isEmpty());
  }

  Row makeRow(const shell::ShortcutAction& a) {
    Row r;
    r.id = a.id;
    r.category = a.category;
    auto* ctl = new QWidget(widget());
    auto* h = new QHBoxLayout(ctl);
    h->setContentsMargins(0, 0, 0, 0);
    r.keys = new QPushButton(ctl);
    r.keys->setObjectName("shortcutKeys:" + a.id);
    r.keys->setMinimumWidth(150);
    r.rec = new KeyRecorder(mgr_, ctl);
    r.rec->setObjectName("shortcutEdit:" + a.id);
    r.rec->hide();
    r.reset = new QPushButton("Reset", ctl);
    r.reset->setObjectName("shortcutReset:" + a.id);
    r.clear = new QPushButton("Remove", ctl);
    r.clear->setObjectName("shortcutClear:" + a.id);
    h->addWidget(r.keys);
    h->addWidget(r.rec);
    h->addWidget(r.reset);
    h->addWidget(r.clear);
    const QString id = a.id;
    KeyRecorder* rec = r.rec;
    QPushButton* keys = r.keys;
    connect(keys, &QPushButton::clicked, this, [rec, keys] {
      keys->hide();
      rec->clear();
      rec->show();
      rec->setFocus();
    });
    rec->onLeave = [this, rec, keys] {
      rec->hide();
      keys->show();
    };
    connect(rec, &QKeySequenceEdit::editingFinished, this, [this, id, rec] {
      const QString seq = rec->keySequence().toString(QKeySequence::PortableText);
      rec->clearFocus();
      if (seq.isEmpty()) return;
      assign(id, seq);
    });
    connect(r.reset, &QPushButton::clicked, this, [this, id] {
      mgr_.reset(id);
      say("Restored the default for “" + mgr_.find(id)->title + "”.", false);
    });
    connect(r.clear, &QPushButton::clicked, this, [this, id] {
      mgr_.disable(id);
      say("Removed the shortcut for “" + mgr_.find(id)->title + "”.", false);
    });
    QString desc = a.description;
    r.card = addSetting(a.title, desc, ctl);
    return r;
  }

 public:
  /// Applies a recorded key; asks before taking a key away from another action. Public for tests.
  bool assign(const QString& id, const QString& seq) {
    QString other;
    auto res = mgr_.setKeys(id, seq, false, &other);
    if (res == ShortcutManager::Result::Conflict) {
      const auto* o = mgr_.find(other);
      const QString name = o ? o->title : other;
      if (!SettingsDialog::confirm(this, "Shortcut already in use", ShortcutManager::pretty(seq) + " is already used by “" + name + "”.\n\nUse it for “" + mgr_.find(id)->title + "” instead? “" + name + "” will have no shortcut for that key.", "Reassign", false)) {
        say(ShortcutManager::pretty(seq) + " was not changed: it belongs to “" + name + "”.", true);
        return false;
      }
      res = mgr_.setKeys(id, seq, true, &other);
    }
    if (res != ShortcutManager::Result::Ok) {
      say(reasonText(res), true);
      return false;
    }
    say("“" + mgr_.find(id)->title + "” is now " + ShortcutManager::pretty(seq) + ".", false);
    return true;
  }
  int visibleRows() const {
    int n = 0;
    for (const auto& r : rows_) n += !r.card->isHidden();
    return n;
  }
  void setFilter(const QString& t) { search_->setText(t); }

 private:
  void refreshRows() {
    for (auto& r : rows_) {
      const auto* a = mgr_.find(r.id);
      if (a == nullptr) continue;
      r.keys->setText(mgr_.displayKeys(r.id));
      const bool bound = static_cast<bool>(a->handler);
      r.keys->setEnabled(bound);
      r.keys->setToolTip(bound ? "Click, then press the new combination" : "Not available in this session");
      r.reset->setEnabled(mgr_.isCustomized(r.id));
      r.clear->setEnabled(bound && !mgr_.keys(r.id).isEmpty());
    }
    applyFilter();
  }
  void applyFilter() {
    const QString q = search_->text().trimmed().toLower();
    const QString qk = q.contains("win") ? QString(q).replace("win", "meta") : q;
    std::map<QString, bool> any;
    for (auto& r : rows_) {
      const auto* a = mgr_.find(r.id);
      bool match = q.isEmpty();
      if (!match && a != nullptr) {
        const QString hay = (a->title + " " + a->description + " " + a->category + " " + mgr_.displayKeys(r.id) + " " + mgr_.keys(r.id).join(' ')).toLower();
        match = hay.contains(q) || hay.contains(qk);
      }
      r.card->setVisible(match);
      if (match) any[r.category] = true;
    }
    for (auto& [cat, label] : sections_) label->setVisible(any[cat]);
    note_->setVisible(q.isEmpty());
  }

  ShortcutManager& mgr_;
  QLineEdit* search_ = nullptr;
  QLabel* status_ = nullptr;
  QLabel* note_ = nullptr;
  std::vector<Row> rows_;
  std::map<QString, QLabel*> sections_;
};

}  // namespace

void registerShortcutPages(Catalog& c) {
  c.add({"system.shortcuts", "System", "Keyboard shortcuts", "Windows-style shortcuts for the desktop: view, search and change them",
         {"hotkey", "keybinding", "keyboard", "win key", "super", "alt tab", "shortcut", "keys", "key combination"},
         {{"Run…", {"win r"}}, {"Open File Explorer", {"win e"}}, {"Open Settings", {"win i"}}, {"Lock the screen", {"win l"}}, {"Task View", {"win tab"}},
          {"Switch windows (App Switcher)", {"alt tab"}}, {"Close the active window", {"alt f4"}}, {"Quick link menu", {"win x"}}, {"Clipboard history", {"win v"}},
          {"Open Task Manager", {"ctrl shift esc"}}, {"Snap window left", {"win arrow", "snap"}}, {"New desktop", {"virtual desktop"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new ShortcutsPage(ctx); }});
}

}  // namespace screw::settings
