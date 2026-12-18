"""Test fixture for the C++ client tests: publishes real .screwapp packages into a store data dir (in-process, through the real API).
usage: fixture.py <data-dir> <app_id> <version> <package.screwapp> [--dep app:minver] [--tamper]"""
import json
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "server"))
from fastapi.testclient import TestClient  # noqa: E402

from screw_store.app import create_app  # noqa: E402
from screw_store.config import Settings  # noqa: E402

data, app_id, version, pkg = sys.argv[1:5]
deps = [a.split("=", 1)[1].split(":") for a in sys.argv[5:] if a.startswith("--dep=")]
app = create_app(Settings(data_dir=pathlib.Path(data)))
c = TestClient(app)
db = app.state.db
PW = "Passw0rd-long1"
if not db.one("SELECT 1 FROM users WHERE username='fixdev'"):
    c.post("/api/v1/auth/register", json={"username": "fixdev", "email": "fixdev@x.org", "password": PW})
    c.post("/api/v1/auth/register", json={"username": "fixadmin", "email": "fixadmin@x.org", "password": PW})
    db.run("UPDATE users SET role='admin' WHERE username='fixadmin'")
tok = lambda u: {"Authorization": "Bearer " + c.post("/api/v1/auth/login", json={"username": u, "password": PW}).json()["token"]}
dev, adm = tok("fixdev"), tok("fixadmin")
c.post("/api/v1/developer/register", headers=dev, json={"display_name": "Fixture Dev"})
r = c.post(f"/api/v1/developer/apps/{app_id}/versions", headers=dev, files={"package": (f"{app_id}.screwapp", open(pkg, "rb").read())},
           data={"changelog": f"Changes in {version}", "category": "utilities", "dependencies": json.dumps([{"app_id": a, "min_version": v} for a, v in deps])})
assert r.status_code == 201, r.text
vid = [x for x in c.get("/api/v1/admin/queue", headers=adm).json() if x["app_id"] == app_id and x["version"] == version][0]["version_id"]
assert c.post(f"/api/v1/admin/versions/{vid}/approve", headers=adm).status_code == 200
if "--tamper" in sys.argv:  # corrupt the stored package AFTER approval (simulates a compromised mirror/disk)
    row = db.one("SELECT package_path FROM versions WHERE id=?", (vid,))
    f = app.state.settings.packages_dir / row["package_path"]
    b = bytearray(f.read_bytes()); b[40] ^= 0xFF; f.write_bytes(bytes(b))
print("published", app_id, version)
