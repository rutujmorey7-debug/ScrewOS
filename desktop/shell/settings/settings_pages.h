#pragma once

#include "settings_catalog.h"

namespace screw::settings {

/// Each function registers the pages of one area. Only fully working pages are registered.
void registerSystemPages(Catalog& catalog);
void registerPersonalizationPages(Catalog& catalog);

/// Registers every implemented page, in sidebar order.
inline void registerAllPages(Catalog& catalog) {
  registerSystemPages(catalog);
  registerPersonalizationPages(catalog);
}

}  // namespace screw::settings
