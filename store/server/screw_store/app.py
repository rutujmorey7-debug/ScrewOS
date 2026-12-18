import json
import re
import shutil
import uuid
from datetime import datetime, timedelta, timezone
from pathlib import Path
from typing import Optional

from fastapi import Depends, FastAPI, File, Form, HTTPException, Query, Request, UploadFile
from fastapi.responses import FileResponse, JSONResponse
from pydantic import BaseModel, Field

from . import __version__, pkgcheck, security
from .config import Settings
from .db import Database
from .signing import Signer

ROLE_RANK = {"user": 0, "developer": 1, "moderator": 2, "admin": 3}
DEFAULT_CATEGORIES = ["Productivity", "Development", "Graphics and Design", "Internet and Browser", "Multimedia", "Games", "Education",
                      "Utilities", "Security", "System Tools", "AI Applications"]
# The SCREW OS applications the catalogue knows about. `system` = shipped inside SCREW OS (nothing to download);
# `unavailable` = no package or build exists yet. No download is ever invented for either.
DEFAULT_APPS = [
    ("org.screwos.browser", "Kry Browse", "Internet and Browser", "system", "Web browser based on KDE Falkon. Installed from the ISO's browser package (needs Qt WebEngine); it is not an appfs package.", 0),
    ("org.screwos.kryoffice", "KryOffice", "Productivity", "system", "Office suite (modified ONLYOFFICE Desktop Editors). Installed from the ISO's KryOffice package; not an appfs package.", 0),
    ("org.screwos.settings", "SCREW Settings", "System Tools", "system", "System settings. Part of SCREW OS.", 0),
    ("org.screwos.explorer", "SCREW File Explorer", "Utilities", "system", "File manager. Part of SCREW OS.", 0),
    ("org.screwos.terminal", "SCREW Terminal", "Development", "system", "Terminal. Part of SCREW OS.", 0),
    ("org.screwos.ai", "SCREW AI", "AI Applications", "system", "AI assistant. Part of SCREW OS.", 0),
    ("org.screwos.calculator", "SCREW Calculator", "Utilities", "system", "Calculator. Part of SCREW OS.", 0),
    ("org.screwos.taskmanager", "SCREW System Monitor", "System Tools", "system", "Task Manager and system monitor. Part of SCREW OS.", 0),
    ("org.screwos.mediaplayer", "SCREW Media Player", "Multimedia", "system", "Music and video player. Part of SCREW OS.", 0),
    ("org.screwos.photos", "SCREW Photos", "Multimedia", "unavailable", "Not built yet: no package exists.", 0),
]


def slugify(s: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", s.lower()).strip("-")


def now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M:%S")


class RegisterIn(BaseModel):
    username: str = Field(min_length=3, max_length=32, pattern=r"^[A-Za-z0-9_.-]+$")
    email: str = Field(max_length=120, pattern=r"^[^@\s]+@[^@\s]+\.[^@\s]+$")
    password: str = Field(max_length=200)


class LoginIn(BaseModel):
    username: str = Field(max_length=120)
    password: str = Field(max_length=200)


class DeveloperIn(BaseModel):
    display_name: str = Field(min_length=2, max_length=60)
    website: Optional[str] = Field(None, max_length=200, pattern=r"^https?://")
    bio: str = Field("", max_length=1000)


class AppMetaIn(BaseModel):
    name: str = Field(min_length=2, max_length=60)
    summary: str = Field("", max_length=160)
    description: str = Field("", max_length=8000)
    category: str = ""
    is_game: bool = False
    min_screw_version: str = Field("", max_length=20)
    min_ram_mb: int = Field(0, ge=0, le=1_000_000)


class ReviewIn(BaseModel):
    body: str = Field(min_length=3, max_length=2000)


class RatingIn(BaseModel):
    stars: int = Field(ge=1, le=5)


class ReportIn(BaseModel):
    reason: str = Field(min_length=3, max_length=500)
    review_id: Optional[int] = None


class UpdateCheckIn(BaseModel):
    installed: list[dict] = Field(max_length=500)


class InstallRecordIn(BaseModel):
    app_id: str = Field(max_length=100)
    version: str = Field(max_length=32)
    action: str = Field(pattern="^(install|update|uninstall|failed)$")
    detail: str = Field("", max_length=300)


class RejectIn(BaseModel):
    note: str = Field(min_length=3, max_length=500)


class CategoryIn(BaseModel):
    name: str = Field(min_length=2, max_length=40)
    sort_order: int = 0


class RoleIn(BaseModel):
    role: str = Field(pattern="^(user|developer|moderator|admin)$")


def create_app(settings: Optional[Settings] = None) -> FastAPI:
    st = settings or Settings()
    st.data_dir.mkdir(parents=True, exist_ok=True)
    for d in (st.media_dir, st.packages_dir):
        d.mkdir(parents=True, exist_ok=True)
    db = Database(st.db_path)
    signer = Signer(st.key_path)
    limiter = security.RateLimiter()
    app = FastAPI(title="SCREW PLAY STORE API", version=__version__, docs_url="/api/docs", redoc_url=None)
    app.state.db, app.state.signer, app.state.settings = db, signer, st

    # ---- seed (idempotent) -----------------------------------------------------------------------------
    for i, name in enumerate(DEFAULT_CATEGORIES):
        db.run("INSERT OR IGNORE INTO categories(slug,name,sort_order) VALUES(?,?,?)", (slugify(name), name, i))
    for app_id, name, cat, av, note, game in DEFAULT_APPS:
        cid = db.one("SELECT id FROM categories WHERE name=?", (cat,))["id"]
        db.run("INSERT OR IGNORE INTO applications(app_id,name,summary,category_id,availability,availability_note,featured) VALUES(?,?,?,?,?,?,1)",
               (app_id, name, note[:160], cid, av, note))
    # Media Player shipped with the OS after the first catalogue seed: upgrade the old placeholder row.
    db.run("UPDATE applications SET availability='system', summary=?, availability_note=? WHERE app_id='org.screwos.mediaplayer' AND availability='unavailable'",
           ("Music and video player. Part of SCREW OS.", "Music and video player. Part of SCREW OS."))
    db.run("INSERT OR IGNORE INTO settings(key,value) VALUES('registration_open','1')")
    db.run("INSERT OR IGNORE INTO settings(key,value) VALUES('require_review','1')")

    # ---- helpers ---------------------------------------------------------------------------------------
    def audit(user, action, target="", detail="", request: Optional[Request] = None):
        db.run("INSERT INTO audit_log(user_id,action,target,detail,ip) VALUES(?,?,?,?,?)",
               (user["id"] if user else None, action, target[:200], detail[:500], request.client.host if request and request.client else ""))

    def notify(user_id, kind, title, body=""):
        db.run("INSERT INTO notifications(user_id,kind,title,body) VALUES(?,?,?,?)", (user_id, kind, title, body))

    @app.middleware("http")
    async def limit_and_headers(request: Request, call_next):
        ip = request.client.host if request.client else "?"
        try:
            limiter.check("g:" + ip, st.rate_limit_per_minute)
        except HTTPException as e:
            return JSONResponse({"detail": e.detail}, status_code=e.status_code)
        resp = await call_next(request)
        resp.headers["X-Content-Type-Options"] = "nosniff"
        resp.headers["Cache-Control"] = resp.headers.get("Cache-Control", "no-store")
        return resp

    def current_user(request: Request, required=True):
        auth = request.headers.get("authorization", "")
        row = None
        if auth.lower().startswith("bearer "):
            row = db.one("SELECT u.*, s.expires_at FROM sessions s JOIN users u ON u.id=s.user_id WHERE s.token_hash=?", (security.token_hash(auth[7:].strip()),))
            if row and (row["expires_at"] < now() or row["banned"]):
                row = None
        if required and not row:
            raise HTTPException(401, "Please sign in.")
        return dict(row) if row else None

    def user_dep(request: Request):
        return current_user(request, True)

    def optional_user(request: Request):
        return current_user(request, False)

    def need(role):
        def dep(user=Depends(user_dep)):
            if ROLE_RANK[user["role"]] < ROLE_RANK[role]:
                raise HTTPException(403, f"This needs the '{role}' role.")
            return user
        return dep

    def app_row(slug_or_id, visible_only=True):
        r = db.one("SELECT * FROM applications WHERE app_id=?", (slug_or_id,))
        if not r or (visible_only and r["availability"] in ("hidden", "removed")):
            raise HTTPException(404, "Application not found.")
        return r

    def latest_published(application_id):
        rows = db.all("SELECT * FROM versions WHERE application_id=? AND status='published'", (application_id,))
        return max(rows, key=lambda v: pkgcheck.version_key(v["version"]), default=None)

    def rating_info(application_id):
        r = db.one("SELECT COUNT(*) n, AVG(stars) avg FROM ratings WHERE application_id=?", (application_id,))
        return {"count": r["n"], "average": round(r["avg"], 2) if r["avg"] else None}

    def card(r):
        lv = latest_published(r["id"])
        cat = db.one("SELECT name FROM categories WHERE id=?", (r["category_id"],))
        dev = db.one("SELECT display_name, verified FROM developers WHERE id=?", (r["developer_id"],)) if r["developer_id"] else None
        return {"app_id": r["app_id"], "name": r["name"], "summary": r["summary"], "category": cat["name"] if cat else None,
                "is_game": bool(r["is_game"]), "free": bool(r["free"]), "featured": bool(r["featured"]), "availability": r["availability"],
                "availability_note": r["availability_note"], "icon": f"/media/{r['icon_path']}" if r["icon_path"] else None,
                "banner": f"/media/{r['banner_path']}" if r["banner_path"] else None, "version": lv["version"] if lv else None,
                "size_bytes": lv["size_bytes"] if lv else None, "developer": dev["display_name"] if dev else "SCREW OS",
                "rating": rating_info(r["id"]), "updated_at": r["updated_at"], "installable": bool(lv) and r["availability"] == "published"}

    LISTED = "availability NOT IN ('hidden','removed')"

    # ---- health / key --------------------------------------------------------------------------------------
    @app.get("/api/v1/health")
    def health():
        n = db.one("SELECT COUNT(*) c FROM applications")["c"]
        return {"status": "ok", "version": __version__, "applications": n, "scanner": "configured" if st.clamscan and shutil.which(st.clamscan) else "not configured"}

    @app.get("/api/v1/signing-key")
    def signing_key():
        return {"algorithm": "ed25519", "public_key_pem": signer.public_pem()}

    # ---- auth ------------------------------------------------------------------------------------------------
    @app.post("/api/v1/auth/register", status_code=201)
    def register(b: RegisterIn, request: Request):
        if db.one("SELECT value FROM settings WHERE key='registration_open'")["value"] != "1":
            raise HTTPException(403, "Registration is closed.")
        limiter.check("reg:" + request.client.host, 10)
        security.check_password_strength(b.password)
        if db.one("SELECT 1 FROM users WHERE username=? OR email=?", (b.username, b.email)):
            raise HTTPException(409, "That username or email is already registered.")
        cur = db.run("INSERT INTO users(username,email,password_hash) VALUES(?,?,?)", (b.username, b.email, security.hash_password(b.password)))
        audit({"id": cur.lastrowid}, "register", b.username, request=request)
        return {"id": cur.lastrowid, "username": b.username}

    @app.post("/api/v1/auth/login")
    def login(b: LoginIn, request: Request):
        limiter.check("login:" + request.client.host, st.login_limit_per_minute)
        u = db.one("SELECT * FROM users WHERE username=? OR email=?", (b.username, b.username))
        ok = security.verify_password(b.password, u["password_hash"]) if u else (security.verify_password(b.password, "scrypt$16384$8$1$00$00") and False)
        if not u or not ok or u["banned"]:
            audit(None, "login_failed", b.username[:60], request=request)
            raise HTTPException(401, "Wrong username or password.")
        tok = security.new_token()
        exp = (datetime.now(timezone.utc) + timedelta(days=st.session_days)).strftime("%Y-%m-%d %H:%M:%S")
        db.run("INSERT INTO sessions(token_hash,user_id,expires_at) VALUES(?,?,?)", (security.token_hash(tok), u["id"], exp))
        db.run("UPDATE users SET last_login_at=? WHERE id=?", (now(), u["id"]))
        audit(u, "login", request=request)
        return {"token": tok, "expires_at": exp, "user": {"id": u["id"], "username": u["username"], "role": u["role"]}}

    @app.post("/api/v1/auth/logout")
    def logout(request: Request, user=Depends(user_dep)):
        db.run("DELETE FROM sessions WHERE token_hash=?", (security.token_hash(request.headers["authorization"][7:].strip()),))
        return {"ok": True}

    @app.get("/api/v1/auth/me")
    def me(user=Depends(user_dep)):
        dev = db.one("SELECT id, display_name, verified FROM developers WHERE user_id=?", (user["id"],))
        return {"id": user["id"], "username": user["username"], "email": user["email"], "role": user["role"], "developer": dict(dev) if dev else None}

    @app.post("/api/v1/auth/password")
    def change_password(body: dict, request: Request, user=Depends(user_dep)):
        old, new = str(body.get("old", "")), str(body.get("new", ""))
        if not security.verify_password(old, user["password_hash"]):
            raise HTTPException(403, "The current password is wrong.")
        security.check_password_strength(new)
        db.run("UPDATE users SET password_hash=? WHERE id=?", (security.hash_password(new), user["id"]))
        db.run("DELETE FROM sessions WHERE user_id=?", (user["id"],))
        audit(user, "password_change", request=request)
        return {"ok": True}

    # ---- catalogue -------------------------------------------------------------------------------------------
    @app.get("/api/v1/categories")
    def categories():
        rows = db.all("SELECT c.*, (SELECT COUNT(*) FROM applications a WHERE a.category_id=c.id AND a.availability NOT IN ('hidden','removed')) n FROM categories c ORDER BY sort_order, name")
        return [{"slug": r["slug"], "name": r["name"], "count": r["n"]} for r in rows]

    @app.get("/api/v1/apps")
    def list_apps(q: str = Query("", max_length=80), category: str = "", games: Optional[bool] = None, free: Optional[bool] = None,
                  availability: str = "", sort: str = Query("name", pattern="^(name|updated|rating|downloads|new)$"),
                  limit: int = Query(50, ge=1, le=100), offset: int = Query(0, ge=0)):
        where, args = [LISTED], []
        if q:
            where.append("(a.name LIKE ? ESCAPE '\\' OR a.summary LIKE ? ESCAPE '\\' OR a.app_id LIKE ? ESCAPE '\\')")
            like = "%" + q.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_") + "%"
            args += [like] * 3
        if category:
            where.append("a.category_id=(SELECT id FROM categories WHERE slug=?)")
            args.append(category)
        if games is not None:
            where.append("a.is_game=?")
            args.append(int(games))
        if free is not None:
            where.append("a.free=?")
            args.append(int(free))
        if availability:
            where.append("a.availability=?")
            args.append(availability)
        order = {"name": "a.name COLLATE NOCASE", "updated": "a.updated_at DESC", "new": "a.created_at DESC",
                 "rating": "(SELECT AVG(stars) FROM ratings r WHERE r.application_id=a.id) DESC",
                 "downloads": "(SELECT COUNT(*) FROM downloads d JOIN versions v ON v.id=d.version_id WHERE v.application_id=a.id) DESC"}[sort]
        w = " AND ".join(where)
        total = db.one(f"SELECT COUNT(*) c FROM applications a WHERE {w}", args)["c"]
        rows = db.all(f"SELECT a.* FROM applications a WHERE {w} ORDER BY {order} LIMIT ? OFFSET ?", args + [limit, offset])
        return {"total": total, "items": [card(r) for r in rows]}

    @app.get("/api/v1/search/suggest")
    def suggest(q: str = Query("", min_length=1, max_length=40)):
        like = "%" + q.replace("%", "").replace("_", "") + "%"
        rows = db.all(f"SELECT name FROM applications WHERE {LISTED} AND name LIKE ? ORDER BY name COLLATE NOCASE LIMIT 8", (like,))
        return [r["name"] for r in rows]

    @app.get("/api/v1/home")
    def home():
        def pick(sql, args=()):
            return [card(r) for r in db.all(sql, args)]
        base = f"FROM applications a WHERE {LISTED}"
        return {
            "featured": pick(f"SELECT a.* {base} AND a.featured=1 ORDER BY a.updated_at DESC LIMIT 12"),
            "trending": pick(f"SELECT a.* {base} AND a.availability='published' ORDER BY (SELECT COUNT(*) FROM downloads d JOIN versions v ON v.id=d.version_id "
                             "WHERE v.application_id=a.id AND d.at > datetime('now','-7 days')) DESC LIMIT 12"),
            "recently_updated": pick(f"SELECT a.* {base} AND a.availability='published' ORDER BY a.updated_at DESC LIMIT 12"),
            "new_releases": pick(f"SELECT a.* {base} AND a.availability='published' ORDER BY a.created_at DESC LIMIT 12"),
            "categories": categories(),
            "developer_collections": [dict(r) for r in db.all(
                "SELECT d.display_name, d.verified, COUNT(a.id) apps FROM developers d JOIN applications a ON a.developer_id=d.id "
                "WHERE a.availability='published' GROUP BY d.id ORDER BY apps DESC LIMIT 6")],
        }

    @app.get("/api/v1/apps/{app_id}")
    def app_detail(app_id: str):
        r = app_row(app_id)
        out = card(r)
        lv = latest_published(r["id"])
        out.update({"description": r["description"] or r["summary"], "min_screw_version": r["min_screw_version"], "min_ram_mb": r["min_ram_mb"],
                    "screenshots": [f"/media/{s['path']}" for s in db.all("SELECT path FROM screenshots WHERE application_id=? ORDER BY sort_order,id", (r["id"],))],
                    "review_count": db.one("SELECT COUNT(*) c FROM reviews WHERE application_id=? AND hidden=0", (r["id"],))["c"],
                    "downloads": db.one("SELECT COUNT(*) c FROM downloads d JOIN versions v ON v.id=d.version_id WHERE v.application_id=?", (r["id"],))["c"],
                    "developer_info": None})
        if r["developer_id"]:
            d = db.one("SELECT display_name, website, bio, verified FROM developers WHERE id=?", (r["developer_id"],))
            out["developer_info"] = dict(d)
        if lv:
            out["latest"] = version_json(lv)
        return out

    def version_json(v, full=True):
        out = {"version": v["version"], "changelog": v["changelog"], "size_bytes": v["size_bytes"], "published_at": v["published_at"], "status": v["status"]}
        if full:
            out["permissions"] = [dict(p) for p in db.all("SELECT name, sensitive FROM permissions WHERE version_id=?", (v["id"],))]
            out["dependencies"] = [dict(d) for d in db.all("SELECT depends_on_app_id app_id, min_version FROM dependencies WHERE version_id=?", (v["id"],))]
        return out

    @app.get("/api/v1/apps/{app_id}/versions")
    def versions(app_id: str):
        r = app_row(app_id)
        rows = [v for v in db.all("SELECT * FROM versions WHERE application_id=? AND status='published'", (r["id"],))]
        rows.sort(key=lambda v: pkgcheck.version_key(v["version"]), reverse=True)
        return [version_json(v) for v in rows]

    @app.get("/api/v1/apps/{app_id}/versions/{version}/meta")
    def version_meta(app_id: str, version: str):
        r = app_row(app_id)
        v = db.one("SELECT * FROM versions WHERE application_id=? AND version=? AND status='published'", (r["id"], version))
        if not v:
            raise HTTPException(404, "That version is not available.")
        j = version_json(v)
        j.update({"app_id": r["app_id"], "sha256": v["sha256"], "signature": v["signature"], "download": f"/api/v1/apps/{r['app_id']}/versions/{version}/download"})
        return j

    @app.get("/api/v1/apps/{app_id}/versions/{version}/download")
    def download(app_id: str, version: str, request: Request, user=Depends(optional_user)):
        limiter.check("dl:" + request.client.host, 60)
        r = app_row(app_id)
        v = db.one("SELECT * FROM versions WHERE application_id=? AND version=? AND status='published'", (r["id"], version))
        if not v or r["availability"] != "published":
            raise HTTPException(404, "That package is not available for download.")
        p = st.packages_dir / v["package_path"]
        if not p.is_file():
            raise HTTPException(410, "The package file is missing on the server.")
        db.run("INSERT INTO downloads(version_id,user_id) VALUES(?,?)", (v["id"], user["id"] if user else None))
        return FileResponse(p, media_type="application/octet-stream", filename=f"{r['app_id']}-{version}.screwapp", headers={"X-Package-SHA256": v["sha256"]})

    @app.get("/media/{path:path}")
    def media(path: str):
        p = (st.media_dir / path).resolve()
        if not str(p).startswith(str(st.media_dir.resolve()) + "/") or not p.is_file():
            raise HTTPException(404, "Not found.")
        return FileResponse(p, headers={"Cache-Control": "public, max-age=3600"})

    # ---- ratings / reviews ---------------------------------------------------------------------------------------
    @app.get("/api/v1/apps/{app_id}/reviews")
    def get_reviews(app_id: str, limit: int = Query(30, ge=1, le=100), offset: int = Query(0, ge=0)):
        r = app_row(app_id)
        rows = db.all("SELECT rv.id, rv.body, rv.created_at, u.username, (SELECT stars FROM ratings WHERE user_id=u.id AND application_id=rv.application_id) stars "
                      "FROM reviews rv JOIN users u ON u.id=rv.user_id WHERE rv.application_id=? AND rv.hidden=0 ORDER BY rv.id DESC LIMIT ? OFFSET ?", (r["id"], limit, offset))
        return {"rating": rating_info(r["id"]), "items": [dict(x) for x in rows]}

    def must_have_installed_or_published(r):
        if r["availability"] not in ("published", "system"):
            raise HTTPException(409, "Only available applications can be rated.")

    @app.put("/api/v1/apps/{app_id}/rating")
    def put_rating(app_id: str, b: RatingIn, user=Depends(user_dep)):
        r = app_row(app_id)
        must_have_installed_or_published(r)
        db.run("INSERT INTO ratings(user_id,application_id,stars,updated_at) VALUES(?,?,?,?) ON CONFLICT(user_id,application_id) DO UPDATE SET stars=excluded.stars, updated_at=excluded.updated_at",
               (user["id"], r["id"], b.stars, now()))
        return rating_info(r["id"])

    @app.post("/api/v1/apps/{app_id}/reviews", status_code=201)
    def post_review(app_id: str, b: ReviewIn, request: Request, user=Depends(user_dep)):
        r = app_row(app_id)
        must_have_installed_or_published(r)
        limiter.check("rv:" + str(user["id"]), 10, 3600)
        db.run("INSERT INTO reviews(user_id,application_id,body) VALUES(?,?,?) ON CONFLICT(user_id,application_id) DO UPDATE SET body=excluded.body, hidden=0", (user["id"], r["id"], b.body))
        return {"ok": True}

    @app.post("/api/v1/apps/{app_id}/report", status_code=201)
    def report(app_id: str, b: ReportIn, user=Depends(user_dep)):
        r = app_row(app_id)
        db.run("INSERT INTO reports(user_id,application_id,review_id,reason) VALUES(?,?,?,?)", (user["id"], r["id"], b.review_id, b.reason))
        return {"ok": True}

    # ---- updates / installation records --------------------------------------------------------------------------------
    @app.post("/api/v1/updates/check")
    def updates_check(b: UpdateCheckIn):
        out = []
        for item in b.installed:
            aid, ver = str(item.get("app_id", "")), str(item.get("version", ""))
            if not pkgcheck.VER_RE.match(ver):
                continue
            r = db.one("SELECT * FROM applications WHERE app_id=? AND availability='published'", (aid,))
            lv = latest_published(r["id"]) if r else None
            if lv and pkgcheck.version_key(lv["version"]) > pkgcheck.version_key(ver):
                chain = [v for v in db.all("SELECT * FROM versions WHERE application_id=? AND status='published'", (r["id"],))
                         if pkgcheck.version_key(v["version"]) > pkgcheck.version_key(ver)]
                chain.sort(key=lambda v: pkgcheck.version_key(v["version"]), reverse=True)
                out.append({"app_id": aid, "name": r["name"], "installed": ver, "latest": lv["version"], "size_bytes": lv["size_bytes"],
                            "changelog": [{"version": v["version"], "changelog": v["changelog"]} for v in chain]})
        return {"updates": out}

    @app.post("/api/v1/installations", status_code=201)
    def record_install(b: InstallRecordIn, user=Depends(optional_user)):
        db.run("INSERT INTO installations(user_id,app_id,version,action,detail) VALUES(?,?,?,?,?)", (user["id"] if user else None, b.app_id, b.version, b.action, b.detail))
        return {"ok": True}

    @app.get("/api/v1/me/notifications")
    def my_notifications(user=Depends(user_dep)):
        return [dict(r) for r in db.all("SELECT * FROM notifications WHERE user_id=? ORDER BY id DESC LIMIT 100", (user["id"],))]

    @app.post("/api/v1/me/notifications/read")
    def read_notifications(user=Depends(user_dep)):
        db.run("UPDATE notifications SET read=1 WHERE user_id=?", (user["id"],))
        return {"ok": True}

    # ---- developer portal ---------------------------------------------------------------------------------------------------
    @app.post("/api/v1/developer/register", status_code=201)
    def dev_register(b: DeveloperIn, request: Request, user=Depends(user_dep)):
        if db.one("SELECT 1 FROM developers WHERE user_id=?", (user["id"],)):
            raise HTTPException(409, "You are already registered as a developer.")
        db.run("INSERT INTO developers(user_id,display_name,website,bio) VALUES(?,?,?,?)", (user["id"], b.display_name, b.website, b.bio))
        if user["role"] == "user":
            db.run("UPDATE users SET role='developer' WHERE id=?", (user["id"],))
        audit(user, "developer_register", b.display_name, request=request)
        return {"ok": True}

    @app.put("/api/v1/developer/profile")
    def dev_profile(b: DeveloperIn, user=Depends(need("developer"))):
        db.run("UPDATE developers SET display_name=?, website=?, bio=? WHERE user_id=?", (b.display_name, b.website, b.bio, user["id"]))
        return {"ok": True}

    def my_dev(user):
        d = db.one("SELECT * FROM developers WHERE user_id=?", (user["id"],))
        if not d:
            raise HTTPException(403, "Create a developer profile first.")
        return d

    def my_app(user, app_id):
        d = my_dev(user)
        r = db.one("SELECT * FROM applications WHERE app_id=?", (app_id,))
        if not r or (r["developer_id"] != d["id"] and user["role"] != "admin"):
            raise HTTPException(404, "Application not found in your account.")
        return r

    def category_id(name):
        if not name:
            return None
        c = db.one("SELECT id FROM categories WHERE slug=? OR name=?", (name, name))
        if not c:
            raise HTTPException(422, f"Unknown category '{name}'.")
        return c["id"]

    @app.get("/api/v1/developer/apps")
    def dev_apps(user=Depends(need("developer"))):
        d = my_dev(user)
        out = []
        for r in db.all("SELECT * FROM applications WHERE developer_id=? AND availability!='removed' ORDER BY id DESC", (d["id"],)):
            c = card(r)
            c["versions"] = [version_json(v, False) | {"review_note": v["review_note"], "scan": v["scan_result"]} for v in db.all("SELECT * FROM versions WHERE application_id=? ORDER BY id DESC", (r["id"],))]
            c["downloads"] = db.one("SELECT COUNT(*) c FROM downloads dl JOIN versions v ON v.id=dl.version_id WHERE v.application_id=?", (r["id"],))["c"]
            out.append(c)
        return out

    @app.get("/api/v1/developer/apps/{app_id}/stats")
    def dev_stats(app_id: str, user=Depends(need("developer"))):
        r = my_app(user, app_id)
        per_day = db.all("SELECT substr(dl.at,1,10) day, COUNT(*) n FROM downloads dl JOIN versions v ON v.id=dl.version_id WHERE v.application_id=? AND dl.at > datetime('now','-30 days') GROUP BY day ORDER BY day", (r["id"],))
        per_ver = db.all("SELECT v.version, COUNT(dl.id) n FROM versions v LEFT JOIN downloads dl ON dl.version_id=v.id WHERE v.application_id=? GROUP BY v.id", (r["id"],))
        return {"downloads_total": sum(x["n"] for x in per_ver), "per_day": [dict(x) for x in per_day], "per_version": [dict(x) for x in per_ver],
                "installs": db.one("SELECT COUNT(*) c FROM installations WHERE app_id=? AND action='install'", (app_id,))["c"],
                "uninstalls": db.one("SELECT COUNT(*) c FROM installations WHERE app_id=? AND action='uninstall'", (app_id,))["c"], "rating": rating_info(r["id"])}

    @app.post("/api/v1/developer/apps/{app_id}/versions", status_code=201)
    async def upload_version(app_id: str, request: Request, package: UploadFile = File(...), changelog: str = Form("", max_length=4000),
                             name: str = Form(""), summary: str = Form("", max_length=160), description: str = Form("", max_length=8000),
                             category: str = Form(""), is_game: bool = Form(False), dependencies: str = Form("[]"),
                             min_screw_version: str = Form("", max_length=20), min_ram_mb: int = Form(0, ge=0, le=1_000_000),
                             user=Depends(need("developer"))):
        d = my_dev(user)
        limiter.check("up:" + str(user["id"]), 20, 3600)
        data = await package.read(st.max_package_bytes + 1)
        if len(data) > st.max_package_bytes:
            raise HTTPException(413, f"The package is larger than the {st.max_package_bytes // (1024 * 1024)} MiB limit.")
        if not (package.filename or "").endswith(".screwapp"):
            raise HTTPException(415, "Upload a .screwapp package.")
        try:
            chk = pkgcheck.check_package(data, st.clamscan, st.require_scan)
        except pkgcheck.PackageError as e:
            audit(user, "upload_rejected", app_id, str(e), request)
            raise HTTPException(422, str(e))
        except UnicodeDecodeError:
            raise HTTPException(422, "The package contains an invalid file name.")
        m = chk.manifest
        if m["id"] != app_id:
            raise HTTPException(422, f"The package id '{m['id']}' does not match '{app_id}'.")
        try:
            deps = json.loads(dependencies)
            assert isinstance(deps, list) and len(deps) <= 20
            deps = [(str(x["app_id"]), str(x.get("min_version", ""))) for x in deps]
            assert all(pkgcheck.ID_RE.match(a) and (not mv or pkgcheck.VER_RE.match(mv)) for a, mv in deps)
        except Exception:
            raise HTTPException(422, "dependencies must be a JSON list of {app_id, min_version}.")
        r = db.one("SELECT * FROM applications WHERE app_id=?", (app_id,))
        if r and r["developer_id"] != d["id"]:
            raise HTTPException(409, "This application id belongs to another developer.")
        if r and r["availability"] in ("system", "unavailable"):
            raise HTTPException(409, "This id is reserved for a SCREW OS application.")
        if r and db.one("SELECT 1 FROM versions WHERE application_id=? AND version=?", (r["id"], m["version"])):
            raise HTTPException(409, f"Version {m['version']} already exists. Versions cannot be replaced; publish a new version number.")
        if r:
            newest = max((pkgcheck.version_key(v["version"]) for v in db.all("SELECT version FROM versions WHERE application_id=? AND status!='rejected'", (r["id"],))), default=None)
            if newest and pkgcheck.version_key(m["version"]) < newest:
                raise HTTPException(409, "The version must be newer than your existing versions.")
        if not r:
            cur = db.run("INSERT INTO applications(app_id,developer_id,category_id,name,summary,description,is_game,availability,min_screw_version,min_ram_mb) VALUES(?,?,?,?,?,?,?,'hidden',?,?)",
                         (app_id, d["id"], category_id(category), name or m["name"], summary or m.get("description", "")[:160], description or m.get("description", ""), int(is_game), min_screw_version, min_ram_mb))
            aid = cur.lastrowid
        else:
            aid = r["id"]
            db.run("UPDATE applications SET name=COALESCE(NULLIF(?,''),name), summary=COALESCE(NULLIF(?,''),summary), description=COALESCE(NULLIF(?,''),description), min_screw_version=?, min_ram_mb=?, is_game=?, category_id=COALESCE(?,category_id) WHERE id=?",
                   (name, summary, description, min_screw_version or r["min_screw_version"], min_ram_mb or r["min_ram_mb"], int(is_game), category_id(category), aid))
        fn = f"{uuid.uuid4().hex}.screwapp"
        (st.packages_dir / fn).write_bytes(data)
        cur = db.run("INSERT INTO versions(application_id,version,changelog,package_path,size_bytes,sha256,permissions,status,scan_result) VALUES(?,?,?,?,?,?,?,'pending',?)",
                     (aid, m["version"], changelog, fn, chk.size, chk.sha256, json.dumps(chk.permissions), chk.scan))
        vid = cur.lastrowid
        for p in chk.permissions:
            db.run("INSERT INTO permissions(version_id,name,sensitive) VALUES(?,?,?)", (vid, p, int(pkgcheck.PERMISSIONS[p])))
        for a, mv in deps:
            db.run("INSERT OR IGNORE INTO dependencies(version_id,depends_on_app_id,min_version) VALUES(?,?,?)", (vid, a, mv))
        audit(user, "upload", app_id, f"{m['version']} sha256={chk.sha256} scan={chk.scan}", request)
        for adm in db.all("SELECT id FROM users WHERE role IN ('admin','moderator')"):
            notify(adm["id"], "review", f"New version to review: {m['name']} {m['version']}", app_id)
        return {"app_id": app_id, "version": m["version"], "status": "pending", "sha256": chk.sha256, "scan": chk.scan, "permissions": chk.permissions}

    async def save_image(data: bytes) -> str:
        if len(data) > st.max_image_bytes:
            raise HTTPException(413, "Images may be at most 4 MiB.")
        try:
            ext = pkgcheck.image_ext(data)
        except pkgcheck.PackageError as e:
            raise HTTPException(415, str(e))
        name = f"{uuid.uuid4().hex}.{ext}"
        (st.media_dir / name).write_bytes(data)
        return name

    @app.post("/api/v1/developer/apps/{app_id}/icon")
    async def upload_icon(app_id: str, file: UploadFile = File(...), user=Depends(need("developer"))):
        r = my_app(user, app_id)
        db.run("UPDATE applications SET icon_path=? WHERE id=?", (await save_image(await file.read(st.max_image_bytes + 1)), r["id"]))
        return {"ok": True}

    @app.post("/api/v1/developer/apps/{app_id}/banner")
    async def upload_banner(app_id: str, file: UploadFile = File(...), user=Depends(need("developer"))):
        r = my_app(user, app_id)
        db.run("UPDATE applications SET banner_path=? WHERE id=?", (await save_image(await file.read(st.max_image_bytes + 1)), r["id"]))
        return {"ok": True}

    @app.post("/api/v1/developer/apps/{app_id}/screenshots", status_code=201)
    async def upload_screenshot(app_id: str, file: UploadFile = File(...), caption: str = Form("", max_length=120), user=Depends(need("developer"))):
        r = my_app(user, app_id)
        if db.one("SELECT COUNT(*) c FROM screenshots WHERE application_id=?", (r["id"],))["c"] >= 8:
            raise HTTPException(409, "At most 8 screenshots.")
        db.run("INSERT INTO screenshots(application_id,path,caption) VALUES(?,?,?)", (r["id"], await save_image(await file.read(st.max_image_bytes + 1)), caption))
        return {"ok": True}

    @app.put("/api/v1/developer/apps/{app_id}")
    def update_meta(app_id: str, b: AppMetaIn, user=Depends(need("developer"))):
        r = my_app(user, app_id)
        db.run("UPDATE applications SET name=?, summary=?, description=?, category_id=?, is_game=?, min_screw_version=?, min_ram_mb=?, updated_at=? WHERE id=?",
               (b.name, b.summary, b.description, category_id(b.category), int(b.is_game), b.min_screw_version, b.min_ram_mb, now(), r["id"]))
        return {"ok": True}

    @app.delete("/api/v1/developer/apps/{app_id}")
    def dev_unpublish(app_id: str, request: Request, user=Depends(need("developer"))):
        r = my_app(user, app_id)
        db.run("UPDATE applications SET availability='hidden' WHERE id=?", (r["id"],))
        audit(user, "unpublish", app_id, request=request)
        return {"ok": True}

    # ---- administrator --------------------------------------------------------------------------------------------------------
    admin = need("admin")
    mod = need("moderator")

    @app.get("/api/v1/admin/users")
    def admin_users(q: str = "", user=Depends(admin)):
        like = f"%{q}%"
        return [dict(r) for r in db.all("SELECT id,username,email,role,banned,created_at,last_login_at FROM users WHERE username LIKE ? OR email LIKE ? ORDER BY id LIMIT 200", (like, like))]

    @app.patch("/api/v1/admin/users/{uid}/role")
    def admin_role(uid: int, b: RoleIn, request: Request, user=Depends(admin)):
        if uid == user["id"]:
            raise HTTPException(409, "You cannot change your own role.")
        db.run("UPDATE users SET role=? WHERE id=?", (b.role, uid))
        audit(user, "set_role", str(uid), b.role, request)
        return {"ok": True}

    @app.post("/api/v1/admin/users/{uid}/ban")
    def admin_ban(uid: int, request: Request, unban: bool = False, user=Depends(admin)):
        if uid == user["id"]:
            raise HTTPException(409, "You cannot ban yourself.")
        db.run("UPDATE users SET banned=? WHERE id=?", (0 if unban else 1, uid))
        if not unban:
            db.run("DELETE FROM sessions WHERE user_id=?", (uid,))
        audit(user, "unban" if unban else "ban", str(uid), request=request)
        return {"ok": True}

    @app.get("/api/v1/admin/developers")
    def admin_devs(user=Depends(admin)):
        return [dict(r) for r in db.all("SELECT d.*, u.username FROM developers d JOIN users u ON u.id=d.user_id ORDER BY d.id")]

    @app.post("/api/v1/admin/developers/{did}/verify")
    def admin_verify(did: int, verified: bool = True, user=Depends(admin)):
        db.run("UPDATE developers SET verified=? WHERE id=?", (int(verified), did))
        return {"ok": True}

    @app.get("/api/v1/admin/queue")
    def admin_queue(user=Depends(mod)):
        rows = db.all("SELECT v.*, a.app_id, a.name, d.display_name FROM versions v JOIN applications a ON a.id=v.application_id LEFT JOIN developers d ON d.id=a.developer_id WHERE v.status='pending' ORDER BY v.id")
        return [{"version_id": r["id"], "app_id": r["app_id"], "name": r["name"], "version": r["version"], "developer": r["display_name"], "size_bytes": r["size_bytes"],
                 "sha256": r["sha256"], "scan": r["scan_result"], "permissions": json.loads(r["permissions"]), "changelog": r["changelog"], "uploaded": r["created_at"]} for r in rows]

    @app.post("/api/v1/admin/versions/{vid}/approve")
    def admin_approve(vid: int, request: Request, user=Depends(mod)):
        v = db.one("SELECT v.*, a.app_id, a.name, a.developer_id, a.id aid FROM versions v JOIN applications a ON a.id=v.application_id WHERE v.id=?", (vid,))
        if not v or v["status"] != "pending":
            raise HTTPException(404, "No pending version with that id.")
        p = st.packages_dir / v["package_path"]
        if not p.is_file() or pkgcheck.hashlib.sha256(p.read_bytes()).hexdigest() != v["sha256"]:
            raise HTTPException(409, "The stored package no longer matches its checksum. Reject it.")
        sig = signer.sign(v["app_id"], v["version"], v["sha256"])
        prev = latest_published(v["aid"])
        db.run("UPDATE versions SET status='published', signature=?, published_at=? WHERE id=?", (sig, now(), vid))
        db.run("UPDATE applications SET availability='published', updated_at=? WHERE id=?", (now(), v["aid"]))
        db.run("INSERT INTO update_history(application_id,from_version,to_version,changelog) VALUES(?,?,?,?)", (v["aid"], prev["version"] if prev else None, v["version"], v["changelog"]))
        audit(user, "approve", v["app_id"], v["version"], request)
        dev = db.one("SELECT user_id FROM developers WHERE id=?", (v["developer_id"],))
        if dev:
            notify(dev["user_id"], "published", f"{v['name']} {v['version']} is published")
        return {"ok": True, "signature": sig}

    @app.post("/api/v1/admin/versions/{vid}/reject")
    def admin_reject(vid: int, b: RejectIn, request: Request, user=Depends(mod)):
        v = db.one("SELECT v.*, a.app_id, a.name, a.developer_id FROM versions v JOIN applications a ON a.id=v.application_id WHERE v.id=?", (vid,))
        if not v or v["status"] != "pending":
            raise HTTPException(404, "No pending version with that id.")
        db.run("UPDATE versions SET status='rejected', review_note=? WHERE id=?", (b.note, vid))
        audit(user, "reject", v["app_id"], v["version"] + ": " + b.note, request)
        dev = db.one("SELECT user_id FROM developers WHERE id=?", (v["developer_id"],))
        if dev:
            notify(dev["user_id"], "rejected", f"{v['name']} {v['version']} was rejected", b.note)
        return {"ok": True}

    @app.post("/api/v1/admin/versions/{vid}/remove")
    def admin_remove_version(vid: int, b: RejectIn, request: Request, user=Depends(admin)):
        v = db.one("SELECT v.*, a.app_id FROM versions v JOIN applications a ON a.id=v.application_id WHERE v.id=?", (vid,))
        if not v:
            raise HTTPException(404, "Version not found.")
        db.run("UPDATE versions SET status='removed', review_note=? WHERE id=?", (b.note, vid))
        (st.packages_dir / v["package_path"]).unlink(missing_ok=True)
        audit(user, "remove_version", v["app_id"], f"{v['version']}: {b.note}", request)
        return {"ok": True}

    @app.post("/api/v1/admin/apps/{app_id}/takedown")
    def admin_takedown(app_id: str, b: RejectIn, request: Request, user=Depends(admin)):
        r = app_row(app_id, False)
        if r["availability"] == "system":
            raise HTTPException(409, "SCREW OS system applications cannot be taken down here.")
        db.run("UPDATE applications SET availability='removed', featured=0 WHERE id=?", (r["id"],))
        for v in db.all("SELECT * FROM versions WHERE application_id=? AND status IN ('published','pending')", (r["id"],)):
            db.run("UPDATE versions SET status='removed', review_note=? WHERE id=?", (b.note, v["id"]))
            (st.packages_dir / v["package_path"]).unlink(missing_ok=True)
        audit(user, "takedown", app_id, b.note, request)
        return {"ok": True}

    @app.post("/api/v1/admin/apps/{app_id}/feature")
    def admin_feature(app_id: str, featured: bool = True, user=Depends(admin)):
        r = app_row(app_id, False)
        db.run("UPDATE applications SET featured=? WHERE id=?", (int(featured), r["id"]))
        return {"ok": True}

    @app.post("/api/v1/admin/categories", status_code=201)
    def admin_cat_add(b: CategoryIn, user=Depends(admin)):
        if db.one("SELECT 1 FROM categories WHERE slug=?", (slugify(b.name),)):
            raise HTTPException(409, "That category exists.")
        db.run("INSERT INTO categories(slug,name,sort_order) VALUES(?,?,?)", (slugify(b.name), b.name, b.sort_order))
        return {"ok": True}

    @app.delete("/api/v1/admin/categories/{slug}")
    def admin_cat_del(slug: str, user=Depends(admin)):
        c = db.one("SELECT id FROM categories WHERE slug=?", (slug,))
        if not c:
            raise HTTPException(404, "No such category.")
        if db.one("SELECT 1 FROM applications WHERE category_id=?", (c["id"],)):
            raise HTTPException(409, "Move the applications out of this category first.")
        db.run("DELETE FROM categories WHERE id=?", (c["id"],))
        return {"ok": True}

    @app.get("/api/v1/admin/reports")
    def admin_reports(status: str = "open", user=Depends(mod)):
        return [dict(r) for r in db.all("SELECT r.*, a.app_id, u.username FROM reports r LEFT JOIN applications a ON a.id=r.application_id LEFT JOIN users u ON u.id=r.user_id WHERE r.status=? ORDER BY r.id DESC LIMIT 200", (status,))]

    @app.post("/api/v1/admin/reports/{rid}/resolve")
    def admin_resolve(rid: int, dismiss: bool = False, user=Depends(mod)):
        db.run("UPDATE reports SET status=? WHERE id=?", ("dismissed" if dismiss else "resolved", rid))
        return {"ok": True}

    @app.post("/api/v1/admin/reviews/{rid}/hide")
    def admin_hide_review(rid: int, hidden: bool = True, request: Request = None, user=Depends(mod)):
        db.run("UPDATE reviews SET hidden=? WHERE id=?", (int(hidden), rid))
        audit(user, "hide_review", str(rid), request=request)
        return {"ok": True}

    @app.get("/api/v1/admin/audit")
    def admin_audit(limit: int = Query(100, ge=1, le=500), user=Depends(admin)):
        return [dict(r) for r in db.all("SELECT a.*, u.username FROM audit_log a LEFT JOIN users u ON u.id=a.user_id ORDER BY a.id DESC LIMIT ?", (limit,))]

    @app.get("/api/v1/admin/analytics")
    def admin_analytics(user=Depends(admin)):
        one = lambda s: db.one(s)["c"]
        return {"users": one("SELECT COUNT(*) c FROM users"), "developers": one("SELECT COUNT(*) c FROM developers"),
                "applications_published": one("SELECT COUNT(*) c FROM applications WHERE availability='published'"),
                "pending_versions": one("SELECT COUNT(*) c FROM versions WHERE status='pending'"), "downloads_total": one("SELECT COUNT(*) c FROM downloads"),
                "downloads_7d": one("SELECT COUNT(*) c FROM downloads WHERE at > datetime('now','-7 days')"), "open_reports": one("SELECT COUNT(*) c FROM reports WHERE status='open'"),
                "top_apps": [dict(r) for r in db.all("SELECT a.app_id, a.name, COUNT(d.id) downloads FROM downloads d JOIN versions v ON v.id=d.version_id JOIN applications a ON a.id=v.application_id GROUP BY a.id ORDER BY downloads DESC LIMIT 10")],
                "installs_by_action": [dict(r) for r in db.all("SELECT action, COUNT(*) n FROM installations GROUP BY action")]}

    @app.get("/api/v1/admin/health")
    def admin_health(user=Depends(admin)):
        disk = shutil.disk_usage(st.data_dir)
        return {"status": "ok", "version": __version__, "db_bytes": st.db_path.stat().st_size, "disk_free_bytes": disk.free,
                "packages_dir_bytes": sum(f.stat().st_size for f in st.packages_dir.glob("*")), "scanner": "configured" if st.clamscan and shutil.which(st.clamscan) else "not configured",
                "migrations": [r["name"] for r in db.all("SELECT name FROM schema_migrations ORDER BY name")]}

    @app.get("/api/v1/admin/settings")
    def admin_get_settings(user=Depends(admin)):
        return {r["key"]: r["value"] for r in db.all("SELECT * FROM settings")}

    @app.put("/api/v1/admin/settings/{key}")
    def admin_set_setting(key: str, body: dict, request: Request, user=Depends(admin)):
        if key not in ("registration_open", "require_review"):
            raise HTTPException(404, "Unknown setting.")
        v = str(body.get("value", ""))
        if v not in ("0", "1"):
            raise HTTPException(422, "value must be '0' or '1'.")
        if key == "require_review" and v == "0":
            raise HTTPException(409, "Review of uploaded packages cannot be disabled: uploads are never trusted automatically.")
        db.run("UPDATE settings SET value=? WHERE key=?", (v, key))
        audit(user, "setting", key, v, request)
        return {"ok": True}

    return app
