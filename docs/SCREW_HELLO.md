# SCREW OS HELLO – first-time setup

## How it works
1. `getty@tty1` runs `/usr/lib/screw/tty1-login`. Live ISO → user `screw` (as before). Installed system with no user and no
   `hello.done` → the locked account `screw-hello`. `/etc/screw/autologin` (written only if the user ticks automatic sign-in) → that user.
   Otherwise a normal password prompt (PAM `login`).
2. `~/.bash_profile` of `screw-hello` starts `labwc` with only `screw-hello` – no taskbar, no desktop.
3. `screw-hello` (Qt 6, unprivileged) collects everything in memory. On "Set up SCREW OS" it runs
   `pkexec /usr/libexec/screw-hello-helper apply` and sends `key=value` lines on stdin.
4. The helper validates **all** input first (`hello/helper/hello_validate.h`), refuses unknown keys, then: `useradd` (argv, no shell),
   password hashed with `openssl passwd -6` and stored with `chpasswd -e` (never logged, never in argv), hostname, locale, time zone,
   keyboard, NTP, per-user `~/.config/screw/screw.conf` (allow-listed keys only), `mimeapps.list`, optional `~/.face`, autologin file,
   locks `screw-hello` to `nologin`, and writes `/var/lib/screw/hello.done`.
5. "Finish and Enter SCREW OS" ends the setup session; the user signs in with the new password and gets the normal desktop.

## Safety properties
- Helper refuses when setup is done, when a human user (uid 1000–59999) exists, or when the name already exists (unless it is the
  account that an interrupted run of the helper itself created – then setup resumes).
- Systems that already have users never see the wizard (`status` = `done`). Existing installs keep their behaviour.
- Polkit: action `org.screwos.hello.apply`, passwordless only for `screw-hello` in its local active session.
- `screw-install --hello` installs without creating a user and removes the passwordless live user `screw` from the target.
- Kernel option `screw.nohello=1` skips the first-boot autologin.

## Pages
Welcome/language · time zone, keyboard, clock, NTP · Wi-Fi/Ethernet (nmcli; password to nmcli on stdin; may skip) · account + login options ·
privacy (informational) · accessibility (text size, reduced motion) · appearance (mode, accent, wallpaper) · default browser/office + storage
info · summary/finish.

## Not implemented (deliberately, would be fake)
Email setup (no mail client exists), import from another Linux, optional app installation, screen reader, on-screen keyboard,
high-contrast theme, separate date/number formats and cursor theme (nothing in SCREW OS reads them), license acceptance (no license text
exists in the repository; the page shows `/usr/share/screw/LICENSE` if present), display-language translation (UI is English only).
Keyboard layout applies at the next sign-in. Resetting setup is manual: remove `/var/lib/screw/hello.done` – the helper still refuses
while a user account exists.

## Tests
`hello_helper` (ctest): real useradd/chpasswd/usermod against a scratch root – success, hashing, no password leak, 15 rejected inputs,
refusal after done, existing-user migration, resume after interruption, duplicate name.
`hello_wizard_e2e`: the real wizard offscreen (validation, accessibility shortcut, skip network, apply through the real helper).
Needs root (skips otherwise). **Not tested**: a real boot (getty wrapper was exercised with stubbed paths only), pkexec/polkit rule,
real Wi-Fi connection, `screw-install --hello` (syntax-checked only), `timedatectl`, locale list on an ISO with generated locales.
