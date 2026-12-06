# KryOffice build status (2026-12-06)

| Item | State |
|---|---|
| Upstream sources identified | Done: ONLYOFFICE/build_tools (fetches core, sdkjs, web-apps, desktop-apps, desktop-sdk, dictionaries), DesktopEditors, desktop-apps. Based on tag v9.4.0 |
| Upstream licence/attribution | Kept: `UPSTREAM_LICENSE` (AGPLv3 + additional terms), shipped as /usr/share/doc/kryoffice/LICENSE; `branding/ABOUT_NOTICE.txt` states origin and modification as the additional terms require |
| **Compiled** | **NO.** The sandbox (2 cores, 7 GB RAM, 23 GB disk) is far below upstream's tested build machine (4 cores, 8 GB + 4 GB swap, 100 GB, hours). `scripts/build.sh` has never been run |
| Source rebranding | Two patches written against the real upstream trees (`git apply --check` passes): names/About/titles in desktop-apps, titles + loading animations in web-apps. The animated loading skeleton was rendered in Chromium and the shimmer is visible. **Not seen inside the built app.** Still missing: built-in logos/favicons in web-apps, a native splash image |
| Branding overlay for build_tools | Written (`branding/`), **untested** against a real build |
| Desktop entries (KryOffice, KryWriter, KrySheets, KrySlides, KryPDF) | Written. They use upstream's real flags `--new:word/cell/slide`. KryWriter/KrySheets/KrySlides/KryPDF are launcher entries of one application, not four programs. No "KryOffice Home" launcher exists apart from the main entry (upstream's start screen) |
| Icon | Original KryOffice icon (SVG + 6 PNG sizes) |
| Default file associations | `/etc/xdg/mimeapps.list` in the package; per-user choices in Settings > Default apps override it. Untested with a real install |
| Package | `scripts/package.sh` builds a .deb. **Verified only with a stub binary** (control file, file layout, extraction) |
| ISO | `build-iso.sh` has a `kryoffice` stage that installs `$KRYOFFICE_DEB`; without it the ISO is built without KryOffice and says so. Untested |
| Settings > Installed apps | Will list the entries through the normal `.desktop` scan once installed (not seen with real entries) |
| Phase 8 sizes/RAM, Phase 9 tests (DOCX/XLSX/PPTX/PDF, double-click, reboot) | **Not possible until a real build exists** |

Next step: run `kryoffice/scripts/build.sh` on a suitable machine (or CI), then `package.sh <tree> <version>`, then fix whatever the first real build reports.
