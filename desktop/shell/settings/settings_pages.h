#pragma once

#include <QString>

#include "settings_catalog.h"

namespace screw::settings {

class SettingsPage;
/// Pages that talk to external tools can be created with a fake tool in tests.
SettingsPage* createDisplayPage(shell::ShellContext& ctx, const QString& wlrRandrPath);
SettingsPage* createSoundPage(shell::ShellContext& ctx, const QString& wpctlPath);
void registerDisplayPage(Catalog& catalog);
void registerSoundPage(Catalog& catalog);

/// Each function registers the pages of one area. Only fully working pages are registered.
void registerSystemPages(Catalog& catalog);
void registerPersonalizationPages(Catalog& catalog);

/// Registers every implemented page, in sidebar order.
inline void registerAllPages(Catalog& catalog) {
  registerDisplayPage(catalog);
  registerSoundPage(catalog);
  registerSystemPages(catalog);
  registerPersonalizationPages(catalog);
}

}  // namespace screw::settings
