"""Validation of uploaded .screwapp packages. Mirrors packaging/src/package.cpp (SCREW archive container, magic SCREWPKG)."""
import hashlib
import json
import re
import shutil
import struct
import subprocess
import tempfile
from dataclasses import dataclass

MAGIC = b"SCREWPKG"
MAX_FILES, MAX_TOTAL, MAX_FILE = 5000, 64 * 1024 * 1024, 32 * 1024 * 1024
ALLOWED_TOP = {"bin", "resources", "modules", "assets"}
PERMISSIONS = {"storage": False, "filesystem.documents": False, "filesystem.home": True, "network": True, "audio": False,
               "camera": True, "notifications": False, "clipboard": True, "system.info": False}
MANIFEST_KEYS = {"id", "name", "version", "author", "description", "entry", "icon", "permissions", "storage"}
ID_RE = re.compile(r"^[a-z0-9_-]+(\.[a-z0-9_-]+)+$")
VER_RE = re.compile(r"^\d{1,6}\.\d{1,6}\.\d{1,6}$")


class PackageError(Exception):
    pass


@dataclass
class Checked:
    manifest: dict
    sha256: str
    size: int
    permissions: list
    file_count: int
    scan: str


def safe_path(p: str) -> bool:
    return bool(p) and len(p) <= 255 and not p.startswith("/") and "\\" not in p and "\0" not in p and all(s not in ("", ".", "..") for s in p.split("/"))


def parse_archive(data: bytes):
    if len(data) < 8 + 8 + 64 or data[:8] != MAGIC:
        raise PackageError("This is not a SCREW package (bad header).")
    body, trailer = data[:-64], data[-64:]
    if hashlib.sha256(body).hexdigest().encode() != trailer:
        raise PackageError("The package is corrupted (internal checksum mismatch).")
    fmt, count = struct.unpack_from("<II", body, 8)
    if fmt != 1:
        raise PackageError("Unsupported package format version.")
    if count > MAX_FILES:
        raise PackageError("The package contains too many files.")
    pos, files, total = 16, [], 0
    for _ in range(count):
        if pos + 11 > len(body):
            raise PackageError("Truncated package.")
        plen, flags, size = struct.unpack_from("<HBQ", body, pos)
        pos += 11
        if flags & ~1 or plen == 0 or plen > 255 or pos + plen > len(body):
            raise PackageError("Malformed package entry.")
        path = body[pos:pos + plen].decode("utf-8", "strict")
        pos += plen
        if size > len(body) - pos or size > MAX_FILE:
            raise PackageError(f"File '{path}' is too large or truncated.")
        total += size
        if total > MAX_TOTAL:
            raise PackageError("The package is larger than the allowed total size.")
        files.append((path, bool(flags & 1), body[pos:pos + size]))
        pos += size
    if pos != len(body):
        raise PackageError("Unexpected data after the last file.")
    return files


def scan_with_clam(data: bytes, scanner: str) -> str:
    if not scanner or not shutil.which(scanner):
        return "not_scanned"
    with tempfile.NamedTemporaryFile(suffix=".screwapp") as f:
        f.write(data)
        f.flush()
        r = subprocess.run([scanner, "--no-summary", f.name], capture_output=True, text=True, timeout=120)
    if r.returncode == 0:
        return "clean"
    if r.returncode == 1:
        raise PackageError("The malware scanner flagged this package: " + r.stdout.strip()[:200])
    return "scan_error"


def check_package(data: bytes, scanner: str = "", require_scan: bool = False) -> Checked:
    files = parse_archive(data)
    seen, by_path = set(), {}
    for path, exe, content in files:
        if not safe_path(path):
            raise PackageError(f"Unsafe path in package: '{path}'.")
        if path.lower() in seen:
            raise PackageError(f"Duplicate path in package: '{path}'.")
        seen.add(path.lower())
        top = path.split("/")[0]
        if ("/" not in path and path != "manifest.json") or ("/" in path and top not in ALLOWED_TOP):
            raise PackageError(f"'{path}' is not allowed: only manifest.json and the bin/, resources/, modules/, assets/ folders.")
        by_path[path] = (exe, content)
    if "manifest.json" not in by_path:
        raise PackageError("The package has no manifest.json.")
    try:
        m = json.loads(by_path["manifest.json"][1].decode())
    except Exception:
        raise PackageError("manifest.json is not valid JSON.")
    if not isinstance(m, dict):
        raise PackageError("manifest.json must be an object.")
    errs = [f"unknown key '{k}'" for k in m if k not in MANIFEST_KEYS]
    for k in ("id", "name", "version", "entry"):
        if not isinstance(m.get(k), str) or not m.get(k):
            errs.append(f"'{k}' is required")
    if isinstance(m.get("id"), str) and not (5 <= len(m["id"]) <= 100 and ID_RE.match(m["id"])):
        errs.append("id must be lower-case reverse-DNS, e.g. com.example.notes")
    if isinstance(m.get("version"), str) and not VER_RE.match(m["version"]):
        errs.append("version must look like 1.2.3")
    perms = m.get("permissions", [])
    if not isinstance(perms, list) or any(p not in PERMISSIONS for p in perms):
        errs.append("permissions contain an unknown value")
    if errs:
        raise PackageError("Invalid manifest: " + "; ".join(errs))
    entry = m["entry"]
    if entry not in by_path or not entry.startswith("bin/"):
        raise PackageError(f"The entry '{entry}' must be an executable file below bin/.")
    if not by_path[entry][0]:
        raise PackageError(f"The entry '{entry}' is not marked executable.")
    icon = m.get("icon")
    if icon and icon not in by_path:
        raise PackageError(f"The icon '{icon}' is not in the package.")
    scan = scan_with_clam(data, scanner)
    if require_scan and scan != "clean":
        raise PackageError("A malware scan is required but could not be completed.")
    return Checked(m, hashlib.sha256(data).hexdigest(), len(data), sorted(set(perms)), len(files), scan)


def version_key(v: str):
    return tuple(int(x) for x in v.split("."))


IMAGE_MAGIC = {b"\x89PNG\r\n\x1a\n": "png", b"\xff\xd8\xff": "jpg"}


def image_ext(data: bytes):
    for magic, ext in IMAGE_MAGIC.items():
        if data.startswith(magic):
            return ext
    raise PackageError("Only PNG and JPEG images are accepted.")
