// Personalization pages: Background, Colors, Themes, Start, Taskbar, Fonts. Each control changes the real desktop theme or
// shell setting and is saved immediately.
#include <QColorDialog>
#include <QFileDialog>
#include <QFontComboBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "../app_registry.h"
#include "../pinning.h"
#include "../shell_context.h"
#include "../theme_manager.h"
#include "settings_components.h"
#include "settings_pages.h"

namespace screw::settings {

using shell::ShellContext;

namespace {

template <typename F>
void changeTheme(ShellContext& ctx, F&& fn) {
  desktop::Theme t = ctx.themes().theme();
  fn(t);
  ctx.themes().setTheme(t);
}

// ---- Colors -------------------------------------------------------------------------------------------

class ColorsPage : public SettingsPage {
 public:
  explicit ColorsPage(ShellContext& ctx) : SettingsPage("Colors", "Light or dark mode and the accent colour used for title bars and selections."), ctx_(ctx) {
    dark_ = new SettingsToggle(widget());
    dark_->setObjectName("darkToggle");
    addSetting("Dark mode", "Dark windows and controls across the desktop.", dark_);
    connect(dark_, &QAbstractButton::toggled, this, [this](bool on) { ctx_.themes().setDarkMode(on); });

    auto* swatches = new QWidget(widget());
    auto* sl = new QHBoxLayout(swatches);
    sl->setContentsMargins(0, 0, 0, 0);
    sl->setSpacing(6);
    const QStringList colors = {"#0A246A", "#2563EB", "#0891B2", "#059669", "#CA8A04", "#DC2626", "#9333EA", "#475569"};
    for (const QString& c : colors) {
      auto* b = new QPushButton(swatches);
      b->setObjectName("swatch:" + c);
      b->setFixedSize(28, 28);
      b->setToolTip(c);
      b->setStyleSheet(QString("QPushButton{background:%1;border:2px solid transparent;border-radius:14px;padding:0;}QPushButton:hover{border:2px solid white;}").arg(c));
      connect(b, &QPushButton::clicked, this, [this, c] { setAccent(c); });
      sl->addWidget(b);
    }
    auto* custom = new QPushButton("Custom...", swatches);
    custom->setObjectName("customAccent");
    sl->addWidget(custom);
    connect(custom, &QPushButton::clicked, this, [this] {
      const QColor c = QColorDialog::getColor(QColor(QString::fromStdString(ctx_.themes().theme().accent)), this, "Accent colour");
      if (c.isValid()) setAccent(c.name().toUpper());
    });
    accentCard_ = addSetting("Accent colour", "", swatches);

    low_ = new SettingsToggle(widget());
    low_->setObjectName("lowGraphicsToggle");
    addSetting("Low-end hardware mode", "Turns off transparency, blur and shadows to keep the desktop fast on older computers.", low_);
    connect(low_, &QAbstractButton::toggled, this, [this](bool on) { changeTheme(ctx_, [on](desktop::Theme& t) { t.reducedGraphics = on; }); });
    refresh();
  }
  void refresh() override {
    dark_->setCheckedSilently(ctx_.themes().theme().mode == desktop::ThemeMode::Dark);
    low_->setCheckedSilently(ctx_.themes().theme().reducedGraphics);
    accentCard_->setDescription("Current: " + QString::fromStdString(ctx_.themes().theme().accent));
  }

 private:
  void setAccent(const QString& hex) {
    if (!desktop::isValidHexColor(hex.toStdString())) {
      SettingsDialog::error(this, "Invalid colour", hex + " is not a valid colour.");
      return;
    }
    changeTheme(ctx_, [&](desktop::Theme& t) { t.accent = hex.toStdString(); });
    refresh();
  }
  ShellContext& ctx_;
  SettingsToggle *dark_, *low_;
  SettingsCard* accentCard_;
};

// ---- Themes -------------------------------------------------------------------------------------------

class ThemesPage : public SettingsPage {
 public:
  explicit ThemesPage(ShellContext& ctx) : SettingsPage("Themes", "Ready-made looks for the whole desktop. Your wallpaper is kept."), ctx_(ctx) {
    combo_ = new SettingsDropdown(widget());
    combo_->setObjectName("themePreset");
    combo_->addChoice("Classic", "classic");
    combo_->addChoice("Classic dark", "classic-dark");
    combo_->addChoice("Blue (XP style)", "xp");
    combo_->addChoice("High contrast", "contrast");
    combo_->addChoice("Daylight", "daylight");
    combo_->addChoice("Minimal (flat)", "minimal");
    addSetting("Theme", "Changes colours, controls and title bars.", combo_);
    connect(combo_, &QComboBox::activated, this, [this] {
      desktop::Theme t;
      if (!desktop::themePreset(combo_->value().toStdString(), t)) {
        SettingsDialog::error(this, "Unknown theme", combo_->value());
        return;
      }
      const auto cur = ctx_.themes().theme();
      t.wallpaper = cur.wallpaper;
      t.reducedGraphics = cur.reducedGraphics;
      ctx_.themes().setTheme(t);
    });
    auto* reset = new QPushButton("Reset", widget());
    reset->setObjectName("resetTheme");
    addSetting("Reset appearance", "Back to the default look, including the default wallpaper.", reset);
    connect(reset, &QPushButton::clicked, this, [this] {
      if (!SettingsDialog::confirm(this, "Reset appearance", "Colours, fonts and wallpaper return to the defaults.", "Reset", true)) return;
      ctx_.themes().setTheme(desktop::Theme{});
    });
  }

 private:
  ShellContext& ctx_;
  SettingsDropdown* combo_;
};

// ---- Background ---------------------------------------------------------------------------------------

class BackgroundPage : public SettingsPage {
 public:
  explicit BackgroundPage(ShellContext& ctx) : SettingsPage("Background", "The picture or colour behind your windows."), ctx_(ctx) {
    kind_ = new SettingsDropdown(widget());
    kind_->setObjectName("wallpaperKind");
    kind_->addChoice("Graphite gradient", "gradient:graphite");
    kind_->addChoice("Aurora gradient", "gradient:aurora");
    kind_->addChoice("Ember gradient", "gradient:ember");
    kind_->addChoice("Solid colour", "solid");
    kind_->addChoice("Picture", "image");
    card_ = addSetting("Background", "", kind_);
    auto* pick = new QPushButton("Choose...", widget());
    pick->setObjectName("chooseBackground");
    addSetting("Choose a colour or picture", "Used when the background is a solid colour or a picture.", pick);
    connect(kind_, &QComboBox::activated, this, [this] {
      const QString v = kind_->value();
      if (v.startsWith("gradient:")) changeTheme(ctx_, [&](desktop::Theme& t) { t.wallpaper = v.toStdString(); });
      else choose(v);
      refresh();
    });
    connect(pick, &QPushButton::clicked, this, [this] {
      choose(kind_->value() == "image" ? "image" : "solid");
      refresh();
    });
    refresh();
  }
  void refresh() override {
    const std::string w = ctx_.themes().theme().wallpaper;
    QString kind = "solid";
    if (w.rfind("gradient:", 0) == 0) kind = QString::fromStdString(w);
    else if (w.rfind("image:", 0) == 0) kind = "image";
    kind_->setValueSilently(kind);
    card_->setDescription("Current: " + QString::fromStdString(w));
  }

 private:
  void choose(const QString& kind) {
    if (kind == "image") {
      const QString path = QFileDialog::getOpenFileName(this, "Choose a picture", QDir::homePath(), "Pictures (*.png *.jpg *.jpeg *.bmp)");
      if (path.isEmpty()) return;
      if (!QImageReader(path).canRead()) {
        SettingsDialog::error(this, "Cannot use this picture", path + " is not a readable picture.");
        return;
      }
      changeTheme(ctx_, [&](desktop::Theme& t) { t.wallpaper = "image:" + path.toStdString(); });
    } else {
      const QColor c = QColorDialog::getColor(QColor("#3A6EA5"), this, "Background colour");
      if (c.isValid()) changeTheme(ctx_, [&](desktop::Theme& t) { t.wallpaper = "solid:" + c.name().toUpper().toStdString(); });
    }
  }
  ShellContext& ctx_;
  SettingsDropdown* kind_;
  SettingsCard* card_;
};

// ---- Fonts --------------------------------------------------------------------------------------------

class FontsPage : public SettingsPage {
 public:
  explicit FontsPage(ShellContext& ctx) : SettingsPage("Fonts", "The font used in windows and menus across the desktop."), ctx_(ctx) {
    family_ = new QFontComboBox(widget());
    family_->setObjectName("fontFamily");
    addSetting("System font", "Applies to every app in the desktop.", family_);
    size_ = new SettingsSlider(8, 20, " pt", widget());
    size_->setObjectName("fontSize");
    addSetting("Text size", "Larger text is easier to read.", size_);
    connect(family_, &QFontComboBox::activated, this, [this] {
      const QString f = family_->currentFont().family();
      changeTheme(ctx_, [&](desktop::Theme& t) { t.fontFamily = f.toStdString(); });
    });
    connect(size_, &SettingsSlider::valueChanged, this, [this](int v) { changeTheme(ctx_, [v](desktop::Theme& t) { t.fontSize = v; }); });
    refresh();
  }
  void refresh() override {
    QSignalBlocker b(family_);
    family_->setCurrentFont(QFont(QString::fromStdString(ctx_.themes().theme().fontFamily)));
    size_->setValueSilently(ctx_.themes().theme().fontSize);
  }

 private:
  ShellContext& ctx_;
  QFontComboBox* family_;
  SettingsSlider* size_;
};

// ---- Start --------------------------------------------------------------------------------------------

class StartPage : public SettingsPage {
 public:
  explicit StartPage(ShellContext& ctx) : SettingsPage("Start", "Choose which apps are pinned to the Start menu."), ctx_(ctx) {
    addSection("Pinned apps");
    listHost_ = new QWidget(widget());
    list_ = new QVBoxLayout(listHost_);
    list_->setContentsMargins(0, 0, 0, 0);
    list_->setSpacing(6);
    addCard(listHost_);
    auto* reset = new QPushButton("Reset", widget());
    reset->setObjectName("resetStart");
    addSetting("Reset pinned apps", "Restores the default pinned apps.", reset);
    connect(reset, &QPushButton::clicked, this, [this] {
      ctx_.themes().setSetting("start.pinned", "");
      refresh();
    });
    refresh();
  }
  void refresh() override {
    while (QLayoutItem* it = list_->takeAt(0)) {
      if (QWidget* w = it->widget()) {
        w->hide();
        w->deleteLater();
      }
      delete it;
    }
    const QStringList pinned = shell::readPinned(ctx_, "start.pinned");
    if (pinned.isEmpty()) list_->addWidget(new QLabel("No apps are pinned to Start.", listHost_));
    for (const QString& id : pinned) {
      const auto* d = ctx_.registry().find(id);
      auto* c = new SettingsCard(d != nullptr ? d->name : id, id, nullptr, listHost_);
      auto* rm = new QPushButton("Unpin", c);
      rm->setObjectName("unpin:" + id);
      c->setControl(rm);
      connect(rm, &QPushButton::clicked, this, [this, id] {
        QStringList l = shell::readPinned(ctx_, "start.pinned");
        l.removeAll(id);
        shell::writePinned(ctx_, "start.pinned", l);
        refresh();
      });
      list_->addWidget(c);
    }
  }

 private:
  ShellContext& ctx_;
  QWidget* listHost_;
  QVBoxLayout* list_;
};

// ---- Taskbar ------------------------------------------------------------------------------------------

class TaskbarPage : public SettingsPage {
 public:
  explicit TaskbarPage(ShellContext& ctx) : SettingsPage("Taskbar", "Clock format, which buttons and indicators appear, and pinned apps."), ctx_(ctx) {
    addSection("Clock");
    clock_ = new SettingsDropdown(widget());
    clock_->setObjectName("clockFormat");
    clock_->addChoice("24-hour (14:30)", "24");
    clock_->addChoice("12-hour (2:30 PM)", "12");
    addSetting("Clock format", "Used by the taskbar clock and notification times.", clock_);
    connect(clock_, &QComboBox::activated, this, [this] { ctx_.themes().setSetting("clock.format", clock_->value().toStdString()); });

    addSection("Taskbar items");
    struct Item {
      const char* key;
      const char* title;
      const char* desc;
    };
    for (const Item& it : {Item{"search", "Search button", "Opens search from the taskbar."}, Item{"clipboard", "Clipboard history", "Recent copied text."},
                           Item{"network", "Network indicator", "Wi-Fi or wired status (only appears if the computer has a network interface)."},
                           Item{"volume", "Volume indicator", "Sound level (only appears if a sound card exists)."},
                           Item{"battery", "Battery indicator", "Only appears on computers with a battery."},
                           Item{"notifications", "Notifications", "The notification bell."}}) {
      auto* t = new SettingsToggle(widget());
      t->setObjectName(QString("show:") + it.key);
      addSetting(it.title, it.desc, t);
      toggles_[it.key] = t;
      const std::string key = std::string("taskbar.show.") + it.key;
      connect(t, &QAbstractButton::toggled, this, [this, key](bool on) { ctx_.themes().setSetting(key, on ? "1" : "0"); });
    }

    addSection("Pinned apps");
    lock_ = new SettingsToggle(widget());
    lock_->setObjectName("lockTaskbar");
    addSetting("Lock the taskbar", "Prevents apps from being pinned or unpinned.", lock_);
    connect(lock_, &QAbstractButton::toggled, this, [this](bool on) { ctx_.themes().setSetting("taskbar.locked", on ? "1" : "0"); });
    auto* reset = new QPushButton("Reset", widget());
    reset->setObjectName("resetTaskbarPins");
    addSetting("Reset pinned apps", "Restores the default pinned apps on the taskbar.", reset);
    connect(reset, &QPushButton::clicked, this, [this] {
      ctx_.themes().setSetting("dock.pinned", "");
      emit ctx_.themes().themeChanged();  // makes the taskbar rebuild its buttons
    });
    refresh();
  }
  void refresh() override {
    clock_->setValueSilently(ctx_.themes().config().getString("clock.format") == "12" ? "12" : "24");
    for (auto& [key, t] : toggles_) t->setCheckedSilently(ctx_.themes().config().getString(std::string("taskbar.show.") + key) != "0");
    lock_->setCheckedSilently(ctx_.themes().config().getString("taskbar.locked") == "1");
  }

 private:
  ShellContext& ctx_;
  SettingsDropdown* clock_;
  SettingsToggle* lock_;
  std::map<std::string, SettingsToggle*> toggles_;
};

}  // namespace

void registerPersonalizationPages(Catalog& c) {
  c.add({"personalization.background", "Personalization", "Background", "Wallpaper", {"wallpaper", "picture", "image", "desktop"},
         {{"Background", {"wallpaper", "gradient", "picture", "solid colour"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new BackgroundPage(ctx); }});
  c.add({"personalization.colors", "Personalization", "Colors", "Dark mode and accent colour", {"dark", "light", "theme", "accent", "colour", "color"},
         {{"Dark mode", {"night", "light mode", "theme"}}, {"Accent colour", {"color", "title bar", "highlight"}}, {"Low-end hardware mode", {"transparency", "blur", "performance", "reduced graphics"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new ColorsPage(ctx); }});
  c.add({"personalization.themes", "Personalization", "Themes", "Ready-made looks", {"preset", "style", "contrast"},
         {{"Theme", {"preset", "high contrast", "classic", "flat"}}, {"Reset appearance", {"default", "restore"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new ThemesPage(ctx); }});
  c.add({"personalization.start", "Personalization", "Start", "Pinned apps on Start", {"pinned", "menu", "apps"},
         {{"Pinned apps", {"start menu", "unpin"}}, {"Reset pinned apps", {"default"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new StartPage(ctx); }});
  c.add({"personalization.taskbar", "Personalization", "Taskbar", "Clock, indicators and pinned apps", {"clock", "tray", "panel", "icons"},
         {{"Clock format", {"12-hour", "24-hour", "time"}}, {"Search button", {"taskbar"}}, {"Clipboard history", {"taskbar", "tray"}}, {"Network indicator", {"wifi", "tray"}},
          {"Volume indicator", {"sound", "tray"}}, {"Battery indicator", {"power", "tray"}}, {"Lock the taskbar", {"pin"}}, {"Reset pinned apps", {"taskbar"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new TaskbarPage(ctx); }});
  c.add({"personalization.fonts", "Personalization", "Fonts", "System font and text size", {"font", "text size", "typeface"},
         {{"System font", {"typeface", "family"}}, {"Text size", {"font size", "bigger", "larger"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new FontsPage(ctx); }});
}

}  // namespace screw::settings
