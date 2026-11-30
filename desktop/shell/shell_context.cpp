#include "shell_context.h"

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
