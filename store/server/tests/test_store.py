import hashlib

from conftest import make_package
from screw_store import pkgcheck
from screw_store.signing import verify

API = "/api/v1"


def publish(e, dev, admin, app_id="com.test.notes", version="1.0.0", **kw):
    r = e.client.post(f"{API}/developer/apps/{app_id}/versions", headers=dev, files={"package": (f"{app_id}.screwapp", kw.pop("data", make_package(app_id, version)))},
                      data={"changelog": "first", "category": "utilities", **kw})
    assert r.status_code == 201, r.text
    q = e.client.get(f"{API}/admin/queue", headers=admin).json()
    vid = [x for x in q if x["app_id"] == app_id and x["version"] == version][0]["version_id"]
    a = e.client.post(f"{API}/admin/versions/{vid}/approve", headers=admin)
    assert a.status_code == 200, a.text
    return vid


def test_migrations_and_seed(env):
    names = [r["name"] for r in env.app.state.db.all("SELECT name FROM schema_migrations")]
    assert names == ["001_init.sql"]
    cats = env.client.get(f"{API}/categories").json()
    assert len(cats) == 11 and cats[0]["slug"] == "productivity"
    items = env.client.get(f"{API}/apps", params={"limit": 100}).json()["items"]
    by = {i["app_id"]: i for i in items}
    assert by["org.screwos.photos"]["availability"] == "unavailable" and not by["org.screwos.photos"]["installable"]
    assert by["org.screwos.mediaplayer"]["availability"] == "system" and not by["org.screwos.mediaplayer"]["installable"]
    assert by["org.screwos.settings"]["availability"] == "system" and by["org.screwos.settings"]["version"] is None
    # no invented packages
    assert env.client.get(f"{API}/apps/org.screwos.photos/versions").json() == []
    assert env.client.get(f"{API}/apps/org.screwos.photos/versions/1.0.0/download").status_code == 404


def test_auth_rules(env):
    c = env.client
    assert c.post(f"{API}/auth/register", json={"username": "bob", "email": "b@x.org", "password": "weak"}).status_code == 422
    env.mk("alice")
    assert c.post(f"{API}/auth/register", json={"username": "ALICE", "email": "other@x.org", "password": "Passw0rd-long1"}).status_code == 409
    assert c.post(f"{API}/auth/login", json={"username": "alice", "password": "wrong"}).status_code == 401
    assert c.get(f"{API}/auth/me").status_code == 401
    h = env.mk("carol")
    assert c.get(f"{API}/auth/me", headers=h).json()["username"] == "carol"
    assert c.get(f"{API}/admin/users", headers=h).status_code == 403          # RBAC
    assert c.get(f"{API}/developer/apps", headers=h).status_code == 403
    stored = env.app.state.db.one("SELECT password_hash FROM users WHERE username='alice'")["password_hash"]
    assert stored.startswith("scrypt$") and "Passw0rd" not in stored
    assert env.app.state.db.one("SELECT COUNT(*) c FROM sessions")["c"] >= 1 and "token" not in env.app.state.db.all("SELECT * FROM sessions")[0].keys()


def test_login_rate_limit(env):
    codes = [env.client.post(f"{API}/auth/login", json={"username": "nobody", "password": "x"}).status_code for _ in range(12)]
    assert codes[0] == 401 and codes[-1] == 429


def test_publish_review_sign_download_flow(env):
    dev = env.mk("dev1", "user")
    adm = env.mk("root", "admin")
    assert env.client.post(f"{API}/developer/register", headers=dev, json={"display_name": "Dev One", "website": "https://dev.example"}).status_code == 201
    vid = publish(env, dev, adm)
    meta = env.client.get(f"{API}/apps/com.test.notes/versions/1.0.0/meta").json()
    pub = env.client.get(f"{API}/signing-key").json()["public_key_pem"]
    data = env.client.get(f"{API}/apps/com.test.notes/versions/1.0.0/download").content
    assert hashlib.sha256(data).hexdigest() == meta["sha256"]
    assert verify(pub, "com.test.notes", "1.0.0", meta["sha256"], meta["signature"])
    assert not verify(pub, "com.test.other", "1.0.0", meta["sha256"], meta["signature"])   # signature binds the identity
    assert not verify(pub, "com.test.notes", "1.0.0", "0" * 64, meta["signature"])
    det = env.client.get(f"{API}/apps/com.test.notes").json()
    assert det["installable"] and det["downloads"] == 1 and det["latest"]["permissions"][0]["name"] == "storage"
    # new version -> update check with changelog
    publish(env, dev, adm, version="1.1.0")
    up = env.client.post(f"{API}/updates/check", json={"installed": [{"app_id": "com.test.notes", "version": "1.0.0"}, {"app_id": "x.y", "version": "bad"}]}).json()["updates"]
    assert len(up) == 1 and up[0]["latest"] == "1.1.0" and up[0]["changelog"][0]["version"] == "1.1.0"
    assert env.client.post(f"{API}/updates/check", json={"installed": [{"app_id": "com.test.notes", "version": "1.1.0"}]}).json()["updates"] == []
    stats = env.client.get(f"{API}/developer/apps/com.test.notes/stats", headers=dev).json()
    assert stats["downloads_total"] == 1
    # notifications for the developer
    assert any(n["kind"] == "published" for n in env.client.get(f"{API}/me/notifications", headers=dev).json())


def test_upload_validation_rejects_bad_packages(env):
    dev = env.mk("dev2")
    env.client.post(f"{API}/developer/register", headers=dev, json={"display_name": "Dev Two"})

    def up(data, app_id="com.test.notes", name="p.screwapp"):
        return env.client.post(f"{API}/developer/apps/{app_id}/versions", headers=dev, files={"package": (name, data)})
    good = make_package()
    assert up(b"not a package").status_code == 422
    assert up(good[:-1] + b"0").status_code == 422                                   # checksum trailer
    assert up(make_package(exe=False)).status_code == 422                            # entry not executable
    assert up(make_package(extra=[("../evil", False, b"x")])).status_code == 422     # traversal
    assert up(make_package(extra=[("/abs", False, b"x")])).status_code == 422
    assert up(make_package(extra=[("etc/passwd", False, b"x")])).status_code == 422  # disallowed top-level dir
    assert up(make_package(manifest_extra={"bogus": 1})).status_code == 422          # unknown manifest key
    assert up(make_package(perms=("root",))).status_code == 422
    assert up(make_package(version="1.0")).status_code == 422
    assert up(good, app_id="com.test.other").status_code == 422                      # id mismatch
    assert up(good, name="p.zip").status_code == 415
    assert up(good).status_code == 201
    assert up(good).status_code == 409                                               # versions are immutable
    assert env.client.get(f"{API}/apps/com.test.notes").status_code == 404           # hidden until approved
    assert env.client.get(f"{API}/apps/com.test.notes/versions/1.0.0/download").status_code == 404
    assert env.client.post(f"{API}/developer/apps/org.screwos.settings/versions", headers=dev, files={"package": ("a.screwapp", make_package("org.screwos.settings"))}).status_code == 409


def test_oversize_and_image_validation(env):
    env.st.max_package_bytes = 2000
    dev = env.mk("dev3")
    env.client.post(f"{API}/developer/register", headers=dev, json={"display_name": "Dev Three"})
    big = make_package(extra=[("assets/big.bin", False, b"0" * 5000)])
    assert env.client.post(f"{API}/developer/apps/com.test.notes/versions", headers=dev, files={"package": ("a.screwapp", big)}).status_code == 413
    env.st.max_package_bytes = 64 * 1024 * 1024
    assert env.client.post(f"{API}/developer/apps/com.test.notes/versions", headers=dev, files={"package": ("a.screwapp", make_package())}).status_code == 201
    r = env.client.post(f"{API}/developer/apps/com.test.notes/icon", headers=dev, files={"file": ("i.png", b"<svg onload=alert(1)>")})
    assert r.status_code == 415
    png = b"\x89PNG\r\n\x1a\n" + b"0" * 50
    assert env.client.post(f"{API}/developer/apps/com.test.notes/icon", headers=dev, files={"file": ("i.png", png)}).status_code == 200
    assert env.client.post(f"{API}/developer/apps/com.test.notes/screenshots", headers=dev, files={"file": ("s.png", png)}, data={"caption": "c"}).status_code == 201
    assert env.client.get("/media/../../etc/passwd").status_code == 404


def test_reject_takedown_and_audit(env):
    dev, adm = env.mk("dev4"), env.mk("root2", "admin")
    env.client.post(f"{API}/developer/register", headers=dev, json={"display_name": "Dev Four"})
    env.client.post(f"{API}/developer/apps/com.test.notes/versions", headers=dev, files={"package": ("a.screwapp", make_package())})
    vid = env.client.get(f"{API}/admin/queue", headers=adm).json()[0]["version_id"]
    assert env.client.post(f"{API}/admin/versions/{vid}/reject", headers=adm, json={"note": "not acceptable"}).status_code == 200
    assert env.client.post(f"{API}/admin/versions/{vid}/approve", headers=adm).status_code == 404
    publish(env, dev, adm, version="1.0.1")
    assert env.client.post(f"{API}/admin/apps/com.test.notes/takedown", headers=adm, json={"note": "malware"}).status_code == 200
    assert env.client.get(f"{API}/apps/com.test.notes").status_code == 404
    assert env.client.post(f"{API}/admin/apps/org.screwos.settings/takedown", headers=adm, json={"note": "xyz"}).status_code == 409
    actions = [a["action"] for a in env.client.get(f"{API}/admin/audit", headers=adm).json()]
    assert {"upload", "reject", "approve", "takedown"} <= set(actions)
    assert env.client.put(f"{API}/admin/settings/require_review", headers=adm, json={"value": "0"}).status_code == 409


def test_tampered_stored_package_cannot_be_approved(env):
    dev, adm = env.mk("dev5"), env.mk("root3", "admin")
    env.client.post(f"{API}/developer/register", headers=dev, json={"display_name": "Dev Five"})
    env.client.post(f"{API}/developer/apps/com.test.notes/versions", headers=dev, files={"package": ("a.screwapp", make_package())})
    for f in env.st.packages_dir.glob("*.screwapp"):
        f.write_bytes(f.read_bytes() + b"x")
    vid = env.client.get(f"{API}/admin/queue", headers=adm).json()[0]["version_id"]
    assert env.client.post(f"{API}/admin/versions/{vid}/approve", headers=adm).status_code == 409


def test_ratings_reviews_search_sort(env):
    dev, adm, u = env.mk("dev6"), env.mk("root4", "admin"), env.mk("reader")
    env.client.post(f"{API}/developer/register", headers=dev, json={"display_name": "Dev Six"})
    publish(env, dev, adm)
    assert env.client.put(f"{API}/apps/com.test.notes/rating", headers=u, json={"stars": 6}).status_code == 422
    assert env.client.put(f"{API}/apps/com.test.notes/rating", headers=u, json={"stars": 4}).json() == {"count": 1, "average": 4.0}
    assert env.client.put(f"{API}/apps/com.test.notes/rating", headers=u, json={"stars": 2}).json()["average"] == 2.0   # one rating per user
    assert env.client.post(f"{API}/apps/com.test.notes/reviews", headers=u, json={"body": "works well"}).status_code == 201
    rv = env.client.get(f"{API}/apps/com.test.notes/reviews").json()
    assert rv["items"][0]["body"] == "works well" and rv["items"][0]["stars"] == 2
    assert env.client.post(f"{API}/apps/org.screwos.photos/reviews", headers=u, json={"body": "nope"}).status_code == 409
    env.client.post(f"{API}/admin/reviews/{rv['items'][0]['id']}/hide", headers=adm)
    assert env.client.get(f"{API}/apps/com.test.notes/reviews").json()["items"] == []
    assert env.client.get(f"{API}/apps", params={"q": "test"}).json()["total"] == 1
    assert env.client.get(f"{API}/apps", params={"q": "%"}).json()["total"] == 0      # LIKE wildcards are escaped
    assert env.client.get(f"{API}/apps", params={"q": "x'; DROP TABLE users;--"}).json()["total"] == 0
    assert env.client.get(f"{API}/search/suggest", params={"q": "test"}).json() == ["Test Notes"]
    for s in ("name", "updated", "rating", "downloads", "new"):
        assert env.client.get(f"{API}/apps", params={"sort": s}).status_code == 200
    assert env.client.get(f"{API}/apps", params={"sort": "evil"}).status_code == 422
    h = env.client.get(f"{API}/home").json()
    assert {"featured", "trending", "recently_updated", "new_releases", "categories", "developer_collections"} <= set(h)
    assert h["developer_collections"][0]["display_name"] == "Dev Six"
    assert env.client.get(f"{API}/apps", params={"games": True}).json()["total"] == 0


def test_version_ordering_and_downgrade_refusal(env):
    dev, adm = env.mk("dev7"), env.mk("root5", "admin")
    env.client.post(f"{API}/developer/register", headers=dev, json={"display_name": "Dev Seven"})
    publish(env, dev, adm, version="1.10.0")
    r = env.client.post(f"{API}/developer/apps/com.test.notes/versions", headers=dev, files={"package": ("a.screwapp", make_package(version="1.2.0"))})
    assert r.status_code == 409
    assert pkgcheck.version_key("1.10.0") > pkgcheck.version_key("1.9.0")
