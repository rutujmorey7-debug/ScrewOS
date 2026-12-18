# KryOffice in SCREW OS

KryOffice is a rebranded, modified build of the real ONLYOFFICE Desktop Editors (AGPLv3 with additional terms by Ascensio System SIA).
Everything lives in `kryoffice/`; upstream is not vendored, it is fetched at a pinned tag so updates stay mergeable
(change `KRYOFFICE_UPSTREAM_TAG`, rebuild, re-apply `kryoffice/patches/`).

Legal: the About notice naming ONLYOFFICE / Ascensio System SIA as original developer and stating that this is a modified version
must stay (additional terms 1-3). The ONLYOFFICE name and logos are not licensed for use (term 4); KryOffice uses its own name and icon.

Flow: `kryoffice/scripts/build.sh` -> `kryoffice/scripts/package.sh <tree> <version>` -> `KRYOFFICE_DEB=... scripts/build-iso.sh`.
Current state, including what is not built or tested yet: `kryoffice/BUILD_STATUS.md`.
