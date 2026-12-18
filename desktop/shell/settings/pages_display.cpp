// Display page: monitors, resolution, refresh rate, scale, orientation and arrangement through wlr-randr.
#include <QHBoxLayout>
#include <QRegularExpression>
#include <functional>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <set>

#include "../shell_context.h"
#include "display_control.h"
#include "settings_components.h"
#include "settings_pages.h"

namespace screw::settings {

using shell::ShellContext;

namespace {

QString modeText(const DisplayMode& m) { return QString("%1 x %2").arg(m.width).arg(m.height); }
QString hzText(double hz) { return hz > 0 ? QString::number(hz, 'f', 2).remove(QRegularExpression("\\.?0+$")) + " Hz" : QString("Not reported"); }

class DisplayPage : public SettingsPage {
 public:
  explicit DisplayPage(ShellContext& ctx, QString program = {})
      : SettingsPage("Display", "Monitors, resolution, refresh rate, scale and orientation."), ctx_(ctx), control_(std::move(program), this) {
    (void)ctx_;
    host_ = new QWidget(widget());
    host_->setObjectName("pageHost");
    layout_ = new QVBoxLayout(host_);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(8);
    addCard(host_);
    connect(&control_, &DisplayControl::refreshed, this, [this] { rebuild(); });
    connect(&control_, &DisplayControl::applied, this, [this](bool ok, const QString& err) {
      if (!ok) {
        pendingRevert_ = nullptr;  // nothing changed, so there is nothing to keep or revert
        SettingsDialog::error(this, "Display change failed", err);
      }
    });
    rebuild();
  }
  void refresh() override { control_.refresh(); }

 private:
  void clear() {
    while (QLayoutItem* it = layout_->takeAt(0)) {
      if (QWidget* w = it->widget()) {
        w->setParent(nullptr);
        w->deleteLater();
      }
      delete it;
    }
  }

  void note(const QString& title, const QString& text) {
    auto* c = new SettingsCard(title, text, nullptr, host_);
    c->setObjectName("settingsCard");
    layout_->addWidget(c);
  }

  /// Applies a change, then asks the user to keep it; reverts if they do not answer or decline.
  void applyWithRevert(const QString& what, const QString& problem, const std::function<QString()>& revert) {
    if (!problem.isEmpty()) {
      SettingsDialog::error(this, "Cannot change display", problem);
      return;
    }
    pendingRevert_ = revert;
    pendingWhat_ = what;
    // The new state is only visible after the change was applied; ask once the compositor confirmed it.
    connect(&control_, &DisplayControl::refreshed, this, &DisplayPage::askKeep, Qt::SingleShotConnection);
  }

  void askKeep() {
    if (!pendingRevert_) return;
    const auto revert = pendingRevert_;
    pendingRevert_ = nullptr;
    if (!SettingsDialog::confirm(this, "Keep these display settings?", pendingWhat_, "Keep changes", false, 15)) {
      const QString err = revert();
      if (!err.isEmpty()) SettingsDialog::error(this, "Could not restore the previous display settings", err);
    }
  }

  void rebuild() {
    clear();
    if (!control_.known()) {
      note("Display settings are not available", control_.unavailableReason());
      return;
    }
    const auto outs = control_.outputs();
    const bool multiple = outs.size() > 1;
    for (const DisplayOutput& o : outs) buildOutput(o, multiple, outs);
    note("Primary display", "Wayland compositors such as labwc have no primary-display setting, so none is offered. "
                            "Changes made here apply to the running session and are not saved across restarts yet.");
  }

  void buildOutput(const DisplayOutput& o, bool multiple, const QList<DisplayOutput>& all) {
    auto* title = new QLabel(multiple ? "Display " + o.name : o.name, host_);
    title->setObjectName("sectionTitle");
    layout_->addWidget(title);

    auto* info = new DeviceInformationCard(o.description.isEmpty() ? o.name : o.description, host_);
    info->addRow("Connector", o.name);
    if (!o.make.isEmpty()) info->addRow("Manufacturer", o.make);
    if (!o.model.isEmpty()) info->addRow("Model", o.model);
    const DisplayMode* cur = o.currentMode();
    info->addRow("Current mode", cur ? modeText(*cur) + (cur->hz > 0 ? " @ " + hzText(cur->hz) : QString()) : QString("Off or unknown"));
    info->addRow("Position", QString("%1, %2").arg(o.x).arg(o.y));
    info->addRow("Status", o.enabled ? "On" : "Off");
    layout_->addWidget(info);

    if (multiple) {
      auto* on = new SettingsToggle(host_);
      on->setObjectName("enabled:" + o.name);
      on->setCheckedSilently(o.enabled);
      connect(on, &QAbstractButton::toggled, this, [this, name = o.name, was = o.enabled](bool v) {
        const QString err = control_.setEnabled(name, v);
        if (!err.isEmpty()) SettingsDialog::error(this, "Cannot change display", err);
        else if (!v) applyWithRevert("The display " + name + " is now off.", {}, [this, name] { return control_.setEnabled(name, true); });
        (void)was;
      });
      layout_->addWidget(new SettingsCard("Use this display", "Turn the monitor on or off. At least one display always stays on.", on, host_));
    }
    if (!o.enabled || o.modes.isEmpty()) return;

    // Resolution (largest first) and refresh rate for the chosen resolution.
    std::vector<std::pair<int, int>> sizes;
    for (const DisplayMode& m : o.modes) {
      const auto s = std::make_pair(m.width, m.height);
      if (std::find(sizes.begin(), sizes.end(), s) == sizes.end()) sizes.push_back(s);
    }
    std::sort(sizes.begin(), sizes.end(), [](auto a, auto b) { return a.first * a.second > b.first * b.second; });
    auto* res = new SettingsDropdown(host_);
    res->setObjectName("res:" + o.name);
    for (auto [w, h] : sizes) res->addChoice(QString("%1 x %2").arg(w).arg(h), QString("%1x%2").arg(w).arg(h));
    if (cur) res->setValueSilently(QString("%1x%2").arg(cur->width).arg(cur->height));
    layout_->addWidget(new SettingsCard("Display resolution", "Choose a resolution supported by this monitor.", res, host_));

    auto* hz = new SettingsDropdown(host_);
    hz->setObjectName("hz:" + o.name);
    std::set<double> rates;
    if (cur)
      for (const DisplayMode& m : o.modes)
        if (m.width == cur->width && m.height == cur->height && m.hz > 0) rates.insert(m.hz);
    for (auto it = rates.rbegin(); it != rates.rend(); ++it) hz->addChoice(hzText(*it), QString::number(*it, 'f', 3));
    if (cur && cur->hz > 0) hz->setValueSilently(QString::number(cur->hz, 'f', 3));
    auto* hzCard = new SettingsCard("Refresh rate", rates.empty() ? "The compositor does not report refresh rates for this display." : "Higher rates look smoother and use more power.",
                                    rates.empty() ? nullptr : hz, host_);
    if (rates.empty()) hz->deleteLater();
    layout_->addWidget(hzCard);

    connect(res, &QComboBox::activated, this, [this, res, name = o.name](int) {
      const auto parts = res->value().split('x');
      const DisplayOutput* now = control_.output(name);
      const DisplayMode* prev = now ? now->currentMode() : nullptr;
      if (!prev || parts.size() != 2) return;
      const DisplayMode before = *prev;
      const int w = parts[0].toInt(), h = parts[1].toInt();
      // Keep the current refresh rate if the new size has it, otherwise the preferred/highest one.
      double best = 0;
      for (const DisplayMode& m : now->modes)
        if (m.width == w && m.height == h) {
          if (m.preferred || best == 0) best = m.hz;
          if (qAbs(m.hz - before.hz) < 0.01) {
            best = m.hz;
            break;
          }
        }
      applyWithRevert(QString("Resolution is now %1 x %2.").arg(w).arg(h), control_.setMode(name, w, h, best),
                      [this, name, before] { return control_.setMode(name, before.width, before.height, before.hz); });
    });
    connect(hz, &QComboBox::activated, this, [this, hz, name = o.name](int) {
      const DisplayOutput* now = control_.output(name);
      const DisplayMode* prev = now ? now->currentMode() : nullptr;
      if (!prev) return;
      const DisplayMode before = *prev;
      const double rate = hz->value().toDouble();
      applyWithRevert("Refresh rate is now " + hzText(rate) + ".", control_.setMode(name, before.width, before.height, rate),
                      [this, name, before] { return control_.setMode(name, before.width, before.height, before.hz); });
    });

    auto* scale = new SettingsDropdown(host_);
    scale->setObjectName("scale:" + o.name);
    for (int pct : {100, 125, 150, 175, 200, 250, 300}) scale->addChoice(QString::number(pct) + "%", QString::number(pct / 100.0, 'f', 2));
    // A scale the compositor reports that is not in the list is still shown, never silently replaced.
    const QString curScale = QString::number(o.scale, 'f', 2);
    if (scale->findData(curScale) < 0) scale->addChoice(QString::number(qRound(o.scale * 100)) + "%", curScale);
    scale->setValueSilently(curScale);
    connect(scale, &QComboBox::activated, this, [this, scale, name = o.name, before = o.scale](int) {
      applyWithRevert("Scale is now " + scale->currentText() + ".", control_.setScale(name, scale->value().toDouble()),
                      [this, name, before] { return control_.setScale(name, before); });
    });
    layout_->addWidget(new SettingsCard("Scale", "Makes text and apps larger or smaller.", scale, host_));

    auto* orient = new SettingsDropdown(host_);
    orient->setObjectName("orient:" + o.name);
    orient->addChoice("Landscape", "normal");
    orient->addChoice("Portrait (rotated 90°)", "90");
    orient->addChoice("Landscape (flipped 180°)", "180");
    orient->addChoice("Portrait (rotated 270°)", "270");
    if (orient->findData(o.transform) < 0) orient->addChoice("Other (" + o.transform + ")", o.transform);
    orient->setValueSilently(o.transform);
    connect(orient, &QComboBox::activated, this, [this, orient, name = o.name, before = o.transform](int) {
      applyWithRevert("Orientation is now " + orient->currentText() + ".", control_.setTransform(name, orient->value()),
                      [this, name, before] { return control_.setTransform(name, before); });
    });
    layout_->addWidget(new SettingsCard("Display orientation", "Rotate the picture for a monitor that is physically turned.", orient, host_));

    if (multiple) {
      auto* arr = new SettingsDropdown(host_);
      arr->setObjectName("arrange:" + o.name);
      arr->addChoice("Choose...", "");
      for (const DisplayOutput& other : all) {
        if (other.name == o.name || !other.enabled) continue;
        for (const char* side : {"right of", "left of", "above", "below"}) arr->addChoice(QString("%1 %2").arg(side, other.name), QString("%1|%2").arg(side, other.name));
      }
      connect(arr, &QComboBox::activated, this, [this, arr, name = o.name](int) {
        const QStringList v = arr->value().split('|');
        if (v.size() != 2) return;
        const DisplayOutput* self = control_.output(name);
        const DisplayOutput* other = control_.output(v[1]);
        if (!self || !other) return;
        const DisplayMode* om = other->currentMode();
        const DisplayMode* sm = self->currentMode();
        if (!om || !sm) return;
        const double os = other->scale > 0 ? other->scale : 1.0, ss = self->scale > 0 ? self->scale : 1.0;
        const bool oRot = other->transform == "90" || other->transform == "270", sRot = self->transform == "90" || self->transform == "270";
        const int ow = static_cast<int>((oRot ? om->height : om->width) / os), oh = static_cast<int>((oRot ? om->width : om->height) / os);
        const int sw = static_cast<int>((sRot ? sm->height : sm->width) / ss), sh = static_cast<int>((sRot ? sm->width : sm->height) / ss);
        int x = other->x, y = other->y;
        if (v[0] == "right of") x += ow;
        else if (v[0] == "left of") x -= sw;
        else if (v[0] == "above") y -= sh;
        else y += oh;
        const int bx = self->x, by = self->y;
        applyWithRevert(QString("%1 is now %2 %3.").arg(name, v[0], v[1]), control_.setPosition(name, x, y),
                        [this, name, bx, by] { return control_.setPosition(name, bx, by); });
      });
      layout_->addWidget(new SettingsCard("Arrangement", "Place this display relative to another one.", arr, host_));
    }
  }

  ShellContext& ctx_;
  DisplayControl control_;
  QWidget* host_;
  QVBoxLayout* layout_;
  std::function<QString()> pendingRevert_;
  QString pendingWhat_;
};

}  // namespace

SettingsPage* createDisplayPage(ShellContext& ctx, const QString& program) { return new DisplayPage(ctx, program); }

void registerDisplayPage(Catalog& c) {
  c.add({"system.display", "System", "Display", "Monitors, resolution, refresh rate, scale, orientation", {"monitor", "screen", "resolution", "refresh", "hz", "scale", "dpi", "rotate", "orientation", "multiple displays"},
         {{"Display resolution", {"screen size"}}, {"Refresh rate", {"hz", "fps"}}, {"Scale", {"dpi", "zoom", "text size"}}, {"Display orientation", {"rotate", "portrait", "landscape"}}, {"Arrangement", {"multiple monitors", "extend"}}, {"Use this display", {"turn off monitor"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new DisplayPage(ctx); }});
}

}  // namespace screw::settings
