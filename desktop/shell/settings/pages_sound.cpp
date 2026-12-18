// Sound page: output/input devices, volume, mute, test sound and interface sounds, through wpctl (PipeWire).
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include "../shell_context.h"
#include "../sound_player.h"
#include "../theme_manager.h"
#include "audio_control.h"
#include "settings_components.h"
#include "settings_pages.h"

namespace screw::settings {

using shell::ShellContext;
using shell::SoundPlayer;

namespace {

class SoundPage : public SettingsPage {
 public:
  explicit SoundPage(ShellContext& ctx, QString program = {})
      : SettingsPage("Sound", "Volume, output and input devices, and interface sounds."), ctx_(ctx), audio_(std::move(program), this) {
    host_ = new QWidget(widget());
    host_->setObjectName("pageHost");
    layout_ = new QVBoxLayout(host_);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(8);
    addCard(host_);

    note_ = new SettingsCard("Audio is not available", audio_.unavailableReason(), nullptr, host_);
    note_->setObjectName("settingsCard");
    layout_->addWidget(note_);

    outLabel_ = section("Output");
    layout_->addWidget(outLabel_);
    noOut_ = new QLabel("No output device found.", host_);
    noOut_->setObjectName("muted");
    layout_->addWidget(noOut_);
    outDev_ = new SettingsDropdown(host_);
    outDev_->setObjectName("outputDevice");
    outDevCard_ = new SettingsCard("Output device", "Where sound is played.", outDev_, host_);
    layout_->addWidget(outDevCard_);
    outVol_ = new SettingsSlider(0, 100, " %", host_);
    outVol_->setObjectName("outputVolume");
    outVolCard_ = new SettingsCard("Volume", "Master volume of the selected output device.", outVol_, host_);
    layout_->addWidget(outVolCard_);
    outMute_ = new SettingsToggle(host_);
    outMute_->setObjectName("outputMute");
    outMuteCard_ = new SettingsCard("Mute", "Silences the selected output device.", outMute_, host_);
    layout_->addWidget(outMuteCard_);
    test_ = new QPushButton("Play test sound", host_);
    test_->setObjectName("testSound");
    testCard_ = new SettingsCard("Test output", "Plays a short sound through the default output device.", test_, host_);
    layout_->addWidget(testCard_);

    inLabel_ = section("Input");
    layout_->addWidget(inLabel_);
    noIn_ = new QLabel("No input device found.", host_);
    noIn_->setObjectName("muted");
    layout_->addWidget(noIn_);
    inDev_ = new SettingsDropdown(host_);
    inDev_->setObjectName("inputDevice");
    inDevCard_ = new SettingsCard("Input device", "The microphone used by apps.", inDev_, host_);
    layout_->addWidget(inDevCard_);
    inVol_ = new SettingsSlider(0, 100, " %", host_);
    inVol_->setObjectName("inputVolume");
    inVolCard_ = new SettingsCard("Input volume", "Microphone level of the selected input device.", inVol_, host_);
    layout_->addWidget(inVolCard_);
    inMute_ = new SettingsToggle(host_);
    inMute_->setObjectName("inputMute");
    inMuteCard_ = new SettingsCard("Mute microphone", "Stops the selected input device from recording.", inMute_, host_);
    layout_->addWidget(inMuteCard_);

    layout_->addWidget(section("Interface sounds"));
    ui_ = new SettingsToggle(host_);
    ui_->setObjectName("uiSounds");
    auto* uiCard = new SettingsCard("Play interface sounds", "Short sounds for volume changes, unmuting, devices and notifications.", ui_, host_);
    uiCard->setObjectName("settingsCard");
    auto* previews = new QWidget(host_);
    auto* pl = new QHBoxLayout(previews);
    pl->setContentsMargins(0, 0, 0, 0);
    for (SoundPlayer::Event e : SoundPlayer::allEvents()) {
      if (e == SoundPlayer::Event::Test) continue;
      auto* b = new QPushButton(SoundPlayer::eventName(e), previews);
      b->setObjectName("preview:" + SoundPlayer::fileName(e));
      connect(b, &QPushButton::clicked, this, [this, e] { play(e); });
      pl->addWidget(b);
    }
    pl->addStretch(1);
    uiCard->addAdvanced(previews);
    layout_->addWidget(uiCard);
    soundNote_ = new QLabel(host_);
    soundNote_->setObjectName("muted");
    soundNote_->setWordWrap(true);
    layout_->addWidget(soundNote_);

    connect(&audio_, &AudioControl::refreshed, this, [this] { update(); });
    connect(&audio_, &AudioControl::applied, this, [this](bool ok, const QString& err) {
      if (!ok) {
        SettingsDialog::error(this, "Sound change failed", err);
        ctx_.sounds()->play(SoundPlayer::Event::Error);
      }
    });
    connect(outDev_, &QComboBox::activated, this, [this](int) { chooseDevice(AudioControl::Kind::Output, outDev_); });
    connect(inDev_, &QComboBox::activated, this, [this](int) { chooseDevice(AudioControl::Kind::Input, inDev_); });
    connect(outVol_, &SettingsSlider::valueChanged, this, [this](int v) {
      const QString e = audio_.setVolume(AudioControl::Kind::Output, v);
      if (!e.isEmpty()) SettingsDialog::error(this, "Cannot change volume", e);
      else play(SoundPlayer::Event::VolumeChange, false);
    });
    connect(inVol_, &SettingsSlider::valueChanged, this, [this](int v) {
      const QString e = audio_.setVolume(AudioControl::Kind::Input, v);
      if (!e.isEmpty()) SettingsDialog::error(this, "Cannot change volume", e);
    });
    connect(outMute_, &QAbstractButton::toggled, this, [this](bool on) {
      const QString e = audio_.setMuted(AudioControl::Kind::Output, on);
      if (!e.isEmpty()) SettingsDialog::error(this, "Cannot change mute", e);
      else if (!on) play(SoundPlayer::Event::Unmute, false);
    });
    connect(inMute_, &QAbstractButton::toggled, this, [this](bool on) {
      const QString e = audio_.setMuted(AudioControl::Kind::Input, on);
      if (!e.isEmpty()) SettingsDialog::error(this, "Cannot change mute", e);
    });
    connect(test_, &QPushButton::clicked, this, [this] { play(SoundPlayer::Event::Test, true); });
    connect(ui_, &QAbstractButton::toggled, this, [this](bool on) { ctx_.themes().setSetting("sound.ui.enabled", on ? "1" : "0"); });

    poll_.setInterval(3000);
    connect(&poll_, &QTimer::timeout, this, [this] { audio_.refresh(); });
    update();
  }

  void refresh() override {
    ui_->setCheckedSilently(ctx_.themes().config().getString("sound.ui.enabled") != "0");
    audio_.refresh();
  }

 protected:
  void showEvent(QShowEvent* e) override {
    SettingsPage::showEvent(e);
    poll_.start();  // notices devices being plugged in or removed while the page is open
  }
  void hideEvent(QHideEvent* e) override {
    SettingsPage::hideEvent(e);
    poll_.stop();
  }

 private:
  QLabel* section(const QString& t) {
    auto* l = new QLabel(t, host_);
    l->setObjectName("sectionTitle");
    return l;
  }

  void play(SoundPlayer::Event e, bool force = false) {
    SoundPlayer* sp = ctx_.sounds();
    if (!sp->play(e, force) && force) SettingsDialog::error(this, "Cannot play the test sound", sp->available() ? "Playback could not be started." : sp->unavailableReason());
  }

  void chooseDevice(AudioControl::Kind k, SettingsDropdown* box) {
    if (box->value().toInt() < 0) return;
    const QString e = audio_.setDefault(k, box->value().toInt());
    if (!e.isEmpty()) SettingsDialog::error(this, "Cannot change device", e);
  }

  void fillDevices(AudioControl::Kind k, SettingsDropdown* box) {
    QSignalBlocker b(box);
    box->clear();
    const AudioDevice* def = audio_.defaultDevice(k);
    if (!def && !audio_.devices(k).isEmpty()) box->addChoice("Select a device...", "-1");  // never show a device as selected when none is
    for (const AudioDevice& d : audio_.devices(k)) box->addChoice(d.name, QString::number(d.id));
    if (def) box->setValueSilently(QString::number(def->id));
  }

  void update() {
    const bool known = audio_.known();
    note_->setVisible(!known);
    if (!known) note_->setDescription(audio_.unavailableReason());
    const bool haveOut = known && audio_.defaultDevice(AudioControl::Kind::Output) != nullptr;
    const bool haveIn = known && audio_.defaultDevice(AudioControl::Kind::Input) != nullptr;
    const bool listOut = known && !audio_.devices(AudioControl::Kind::Output).isEmpty();
    const bool listIn = known && !audio_.devices(AudioControl::Kind::Input).isEmpty();
    outLabel_->setVisible(known);
    inLabel_->setVisible(known);
    noOut_->setVisible(known && !listOut);
    noIn_->setVisible(known && !listIn);
    outDevCard_->setVisible(listOut);
    inDevCard_->setVisible(listIn);
    outVolCard_->setVisible(haveOut);
    outMuteCard_->setVisible(haveOut);
    inVolCard_->setVisible(haveIn);
    inMuteCard_->setVisible(haveIn);
    // The test button needs a working output and a player; say what is missing instead of failing silently.
    SoundPlayer* sp = ctx_.sounds();
    test_->setEnabled(haveOut && sp->available());
    testCard_->setVisible(known);
    testCard_->setDescription(!sp->available() ? "Not available: " + sp->unavailableReason()
                              : !haveOut        ? (listOut ? "Not available: no default output device is set. Choose one above." : "Not available: no output device.")
                                                : "Plays a short sound through the default output device.");
    soundNote_->setText(sp->available() ? QString("Sounds are played with %1.").arg(sp->playerName()) : "Interface sounds are not available: " + sp->unavailableReason());
    ui_->setCheckedSilently(ctx_.themes().config().getString("sound.ui.enabled") != "0");
    if (!known) return;

    // Device connected/removed feedback: compare with the previous list.
    QSet<int> ids;
    for (auto k : {AudioControl::Kind::Output, AudioControl::Kind::Input})
      for (const AudioDevice& d : audio_.devices(k)) ids.insert(d.id);
    if (haveSeen_) {
      if (!(ids - lastIds_).isEmpty()) ctx_.sounds()->play(SoundPlayer::Event::DeviceAdded);
      else if (!(lastIds_ - ids).isEmpty()) ctx_.sounds()->play(SoundPlayer::Event::DeviceRemoved);
    }
    lastIds_ = ids;
    haveSeen_ = true;

    fillDevices(AudioControl::Kind::Output, outDev_);
    fillDevices(AudioControl::Kind::Input, inDev_);
    if (const AudioDevice* d = audio_.defaultDevice(AudioControl::Kind::Output)) {
      if (!outVol_->slider()->isSliderDown()) outVol_->setValueSilently(qBound(0, d->volumePercent < 0 ? 0 : d->volumePercent, 100));
      outMute_->setCheckedSilently(d->muted);
      outVolCard_->setDescription(d->volumePercent < 0 ? "The device does not report its volume." : "Master volume of the selected output device.");
    }
    if (const AudioDevice* d = audio_.defaultDevice(AudioControl::Kind::Input)) {
      if (!inVol_->slider()->isSliderDown()) inVol_->setValueSilently(qBound(0, d->volumePercent < 0 ? 0 : d->volumePercent, 100));
      inMute_->setCheckedSilently(d->muted);
    }
  }

  ShellContext& ctx_;
  AudioControl audio_;
  QWidget* host_;
  QVBoxLayout* layout_;
  SettingsCard *note_, *outDevCard_, *outVolCard_, *outMuteCard_, *testCard_, *inDevCard_, *inVolCard_, *inMuteCard_;
  SettingsDropdown *outDev_, *inDev_;
  SettingsSlider *outVol_, *inVol_;
  SettingsToggle *outMute_, *inMute_, *ui_;
  QPushButton* test_;
  QLabel *soundNote_, *inLabel_, *outLabel_, *noIn_, *noOut_;
  QTimer poll_;
  QSet<int> lastIds_;
  bool haveSeen_ = false;
};

}  // namespace

SettingsPage* createSoundPage(ShellContext& ctx, const QString& program) { return new SoundPage(ctx, program); }

void registerSoundPage(Catalog& c) {
  c.add({"system.sound", "System", "Sound", "Volume, output and input devices, test sound, interface sounds", {"audio", "speaker", "headphones", "microphone", "mic", "volume", "mute", "output", "input", "bluetooth audio"},
         {{"Output device", {"speakers", "headphones"}}, {"Volume", {"loudness"}}, {"Mute", {"silence"}}, {"Test output", {"test sound", "beep"}}, {"Input device", {"microphone"}}, {"Input volume", {"microphone level"}}, {"Mute microphone", {"mic"}}, {"Play interface sounds", {"system sounds", "ui sounds", "notification sound"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new SoundPage(ctx); }});
}

}  // namespace screw::settings
