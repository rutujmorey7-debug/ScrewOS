import json
import pathlib
import struct
import hashlib
import sys

import pytest

sys.path.insert(0, str(pathlib.Path(__file__).parent.parent))
from fastapi.testclient import TestClient  # noqa: E402

from screw_store import security  # noqa: E402
from screw_store.app import create_app  # noqa: E402
from screw_store.config import Settings  # noqa: E402


def make_package(app_id="com.test.notes", version="1.0.0", extra=None, exe=True, manifest_extra=None, entry="bin/main", icon="resources/icon.png", perms=("storage",)):
    files = [("bin/main", exe, b"#!/bin/sh\necho hi\n"), ("resources/icon.png", False, b"\x89PNG\r\n\x1a\nxx")] + (extra or [])
    m = {"id": app_id, "name": "Test Notes", "version": version, "author": "T", "description": "d", "entry": entry, "icon": icon, "permissions": list(perms)}
    m.update(manifest_extra or {})
    files.append(("manifest.json", False, json.dumps(m).encode()))
    body = b"SCREWPKG" + struct.pack("<II", 1, len(files))
    for p, e, c in files:
        pb = p.encode()
        body += struct.pack("<HBQ", len(pb), 1 if e else 0, len(c)) + pb + c
    return body + hashlib.sha256(body).hexdigest().encode()


@pytest.fixture()
def env(tmp_path):
    st = Settings(data_dir=tmp_path / "data")
    app = create_app(st)
    c = TestClient(app)

    def mk(username, role="user", pw="Passw0rd-long1"):
        r = c.post("/api/v1/auth/register", json={"username": username, "email": f"{username}@x.org", "password": pw})
        assert r.status_code == 201, r.text
        if role != "user":
            app.state.db.run("UPDATE users SET role=? WHERE username=?", (role, username))
        tok = c.post("/api/v1/auth/login", json={"username": username, "password": pw}).json()["token"]
        return {"Authorization": f"Bearer {tok}"}

    class E:
        pass
    e = E()
    e.client, e.app, e.mk, e.st = c, app, mk, st
    return e
