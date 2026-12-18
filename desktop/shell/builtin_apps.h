#pragma once

namespace screw::shell {

class ShellContext;

/// Registers the applications that ship with the desktop: Finder (the Explorer), System (Control
/// Center), Task Manager, Appearance, Applications (installed ScrewAppFS apps) and About.
void registerBuiltinApps(ShellContext& context);

}  // namespace screw::shell
