#include "shell_context.h"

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

}  // namespace screw::shell
