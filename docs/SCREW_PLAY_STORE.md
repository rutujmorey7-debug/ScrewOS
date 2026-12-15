# SCREW PLAY STORE

A native Qt Widgets software marketplace for SCREW OS (`screw-store`, also the shell app `org.screwos.store`) with a real Python backend. Installs go through the existing ScrewAppFS package manager.

## Layout

```
store/
  server/            FastAPI + SQLite backend (screw_store/, tests/, requirements.txt)
  client/            screw::store_core  - API client, download manager, Ed25519 verification, installer
  app/               screw::store_ui + screw-store  - Qt Widgets UI (Home, Applications, Games, Categories,
                     Downloads, Library, Settings, App details, Search, Developer portal, Administration)
  tests/fixture.py   publishes a real .screwapp through the API (used by the C++ tests)
tests/test_store_core.cpp, tests/test_store_ui.cpp
```

## Build

`cmake -S . -B build/gui && cmake --build build/gui -j2` builds `screw-store`; the desktop shell links the same widget.
Needs Qt 6 Widgets/Network and OpenSSL (Ed25519).

## Backend

```
cd store/server && python3 -m venv .venv && . .venv/bin/activate && pip install -r requirements.txt
export SCREW_STORE_DATA=/var/lib/screw-store        # DB, packages, media, signing key (keep private, never commit)
python -m screw_store.cli init                      # creates DB, applies migrations, seeds categories + SCREW OS entries
python -m screw_store.cli create-admin <name> <email>
python -m screw_store.cli public-key                # PEM + fingerprint to publish to users
python -m screw_store.cli run --host 0.0.0.0 --port 8443 --ssl-keyfile key.pem --ssl-certfile cert.pem
```
Or run behind a TLS reverse proxy. Clients require https (plain http only to localhost for development).
Distribute the public key to clients as `/etc/screw/store/trusted-keys/<name>.pem`, or users trust it in Settings after comparing the fingerprint (there is no trust-on-first-use).

## Security model

scrypt password hashing; opaque bearer tokens stored hashed; login rate limiting; roles user/developer/moderator/admin; audit log; uploads validated (size, safe paths, manifest, executable entry, image magic) and **always reviewed by a moderator** before the server signs `SCREWSTORE1\n<id>\n<version>\n<sha256>\n` with Ed25519. The client verifies SHA-256 and the signature against a trusted key before ScrewAppFS installs; failed files are deleted. Versions are immutable; downgrades are refused. Optional ClamAV scan hook (off unless configured).
Installs run as the user (never root); permissions are shown before install.

## Catalogue

Seeded entries are only SCREW OS parts that exist (Kry Browse, KryOffice, Settings, File Explorer, Terminal, AI, Calculator, System Monitor = "Part of SCREW OS") plus Media Player and Photos marked **Not available yet**. No packages are invented; Games is empty until developers publish.

## Tests (run here)

- `store/server`: `python3 -m pytest -q tests` - 10 passed.
- `test_store_core` - end-to-end against a live uvicorn + real ScrewAppFS: install, signature failures, trust, update, rollback, uninstall, tamper, dependencies, resume, offline reinstall.
- `test_store_ui` - the real window offscreen against the live backend: catalogue, search, empty Games, unavailable entry not installable, untrusted key refused, trusted install, Library/Downloads, signed-out gating.
- Real labwc compositor screenshots of Home, Applications, Categories, Settings.

## Not done / limits

- SQLite only; PostgreSQL is not implemented.
- No malware scanner configured (hook only); no sandbox beyond ScrewAppFS permissions.
- No production server or third-party catalogue exists; password reset by email and payments are not implemented (all apps are free).
- Developer/Admin UI pages compile and are wired to the API but were only exercised through the API tests, not clicked through in the GUI.
- Screenshots/ratings/reviews UI is covered by the API tests; details-page rendering with real screenshots was not visually verified.
