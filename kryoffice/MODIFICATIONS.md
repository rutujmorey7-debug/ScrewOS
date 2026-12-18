# KryOffice modifications to ONLYOFFICE Desktop Editors

KryOffice is based on ONLYOFFICE Desktop Editors (https://github.com/ONLYOFFICE/DesktopEditors) by Ascensio System SIA,
upstream release tag v9.4.0. Upstream copyright and licence notices are kept unchanged in the source and in
/usr/share/doc/kryoffice/LICENSE.

Modification log (dates are when the change was made):

| Date | Change |
|---|---|
| 2026-12-06 | Branding overlay (names, icon, About notice), desktop entries, default associations, packaging scripts |
| 2026-12-06 | `patches/0001-desktop-apps-*.patch`: product/window/data-dir/desktop-file names -> KryOffice, "KryOffice by KRYVONIX" About name, origin + modified-version notice added to the About page, AI Tools caption. Upstream copyright strings left unchanged |
| 2026-12-06 | `patches/0002-web-apps-*.patch`: editor titles (KryWriter / KrySheets / KrySlides) and loading-screen animations (fade-in, rise, shimmer sweep; off with prefers-reduced-motion) |

Not changed on purpose: copyright/licence strings, the `oo-office`/`onlyoffice://` internal URL schemes, plugin and server-side names.
Not done yet: replacing the built-in logos/favicons inside web-apps and a native splash image (needs a built tree to see where each is used).
