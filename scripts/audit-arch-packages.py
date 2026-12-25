#!/usr/bin/env python3
"""Audit that every package in the SCREW OS package lists exists for a given Ubuntu architecture.

usage: audit-arch-packages.py ARCH LIST [LIST...]

Reads the noble Packages indexes (release, -updates, -security; main+universe) for ARCH from the
matching Ubuntu mirror (archive.ubuntu.com for amd64, ports.ubuntu.com for arm64) and reports every
listed name that is neither a real package nor a virtual package (Provides) there.
Exit 0 = all present, 1 = something is missing, 2 = index download failed.
"""
import gzip, re, sys, urllib.request

def main():
    if len(sys.argv) < 3:
        print(__doc__); return 2
    arch, lists = sys.argv[1], sys.argv[2:]
    base = "http://archive.ubuntu.com/ubuntu" if arch in ("amd64", "i386") else "http://ports.ubuntu.com/ubuntu-ports"
    names, arch_of = set(), {}
    for suite in ("noble", "noble-updates", "noble-security"):
        for comp in ("main", "universe"):
            url = f"{base}/dists/{suite}/{comp}/binary-{arch}/Packages.gz"
            try:
                data = gzip.decompress(urllib.request.urlopen(url, timeout=120).read()).decode("utf-8", "replace")
            except Exception as e:
                print(f"cannot fetch {url}: {e}", file=sys.stderr); return 2
            for stanza in data.split("\n\n"):
                m = re.search(r"^Package: (\S+)", stanza, re.M)
                if not m: continue
                p = m.group(1); names.add(p)
                a = re.search(r"^Architecture: (\S+)", stanza, re.M)
                arch_of[p] = a.group(1) if a else "?"
                pr = re.search(r"^Provides: (.*)$", stanza, re.M)
                if pr:
                    for v in pr.group(1).split(","):
                        names.add(v.split("(")[0].split(":")[0].strip())
    missing = []
    for f in lists:
        for line in open(f):
            line = line.split("#", 1)[0]
            for p in line.split():
                if p not in names: missing.append((f, p))
    for f, p in missing: print(f"MISSING on {arch}: {p}  ({f})")
    if not missing: print(f"all packages in {', '.join(lists)} exist for {arch}")
    return 1 if missing else 0

sys.exit(main())
