# SCREW OS 2 – Phase 3: Windows Compatibility Manager

Wine (Ubuntu's `wine`, 9.0 here) is the compatibility layer; it is NOT in the base ISO. `screw-wincompat` offers "Install Wine" (and 32-bit Wine,
winetricks) through the privileged helper. Compatibility is never guaranteed and the UI says so.

* `screw-wincompat FILE` (default handler for EXE/MSI/BAT/REG): identifies the file from its contents, shows architecture/subsystem/SHA-256,
  warnings and blockers, and asks for a prefix. Nothing runs until you press the action button and confirm (Cancel is the default). Scripts and
  .reg files are shown, never run on open. PS1/DLL/INI/CAB/MSU are shown only (Wine has no PowerShell; MSU is unsupported).
* `screw-wincompat` (Compatibility Center): Overview (Wine/32-bit/winetricks/Proton status), Prefixes (create 32/64-bit, Windows version,
  virtual desktop, DPI, Direct3D renderer, audio driver, Z: isolation, winetricks dependencies, back up, restore, delete, winecfg),
  Applications (programs found by difference from a fresh prefix; run, uninstall via Wine's uninstaller), History and logs.
* Wine always starts with a sanitized environment (your PC's MALLOC_* tuning makes Wine crash; LD_* are never passed on).
* Per-prefix state lives in `~/.local/share/screw/wine`; logs in `logs/`, history in `history.jsonl`.

## Verified here (real Wine 9.0 + mingw-built EXE)
create prefix, run a Windows program (exit code and output captured), Windows version changes what the program sees, DPI value lands in the registry,
Z: removal (program still runs, Wine does not re-add it), backup, deletion that does not follow links out of the prefix, restore, hostile-backup refusal,
and the same flow through the real GUI (confirmation, prefix creation, run, log).

## Not verified / not implemented
* 32-bit programs and prefixes (wine32:i386 not installed here; the enabling step is only tested in simulate mode).
* MSI install, .reg import and .bat run use the standard `wine msiexec /i`, `regedit /S`, `cmd /c` calls but were not run (no real MSI available).
* winetricks dependency installs (needs the internet and winetricks) and GUI Windows apps (only a console program was run).
* Proton: detection and listing only; nothing is launched through Proton.
* No kernel-level sandbox: isolation is "remove Z:" only; a Windows program can still reach your home folder through links Wine creates in the prefix profile.
* The windows use the default widget style, not the dark Windows 11 look.
