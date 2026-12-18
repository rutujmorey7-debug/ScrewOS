# Kry Browse (rebrand of Falkon)

Based on KDE's Falkon (GPL-3.0-or-later; see COPYING). Original copyright headers are kept.
Changed: user-visible product name in dialogs, window titles, About text, .desktop and AppStream display name, CMake project name.
Deliberately unchanged (internal identifiers; renaming them needs a full build and test): executable/target `falkon`, `falkon:` URL scheme, install paths,
plugin IIDs and `X-Falkon-*` metadata keys, keyring entries, X11 window class, D-Bus id, translations (.po).
Not compiled: Qt WebEngine and KDE Frameworks 6 are not available in the SCREW OS build container.
