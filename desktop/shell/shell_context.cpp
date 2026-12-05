#include "shell_context.h"
#include "sound_player.h"
#include "theme_manager.h"

#include "ai_service.h"

namespace screw::shell {

appfs::ScrewAppFS* ShellContext::appfs() {
  if (!appfs_) {
    auto fs = std::make_unique<appfs::ScrewAppFS>();
    if (auto s = fs->initialize(); !s.isOk()) {
      appfsError_ = QString::fromStdString(s.message());
      return nullptr;
    }
    appfs_ = std::move(fs);
  }
  return appfs_.get();
}

AiService* ShellContext::ai() {
  if (ai_ == nullptr) ai_ = new AiService(themes_, this);
  return ai_;
}

}  // namespace screw::shell

namespace screw::shell {
void ShellContext::setSoundPlayer(SoundPlayer* p) {
  if (sounds_ && sounds_ != p) sounds_->deleteLater();
  sounds_ = p;
  if (p) {
    p->setParent(this);
    p->setEnabledProvider([this] { return themes_.config().getString("sound.ui.enabled") != "0"; });
  }
}

SoundPlayer* ShellContext::sounds() {
  if (!sounds_) {
    sounds_ = new SoundPlayer({}, {}, this);
    sounds_->setEnabledProvider([this] { return themes_.config().getString("sound.ui.enabled") != "0"; });
  }
  return sounds_;
}
}  // namespace screw::shell
