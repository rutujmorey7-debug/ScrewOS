#!/usr/bin/env python3
"""Generates the SCREW OS application logos as SVG (256x256 viewBox, rounded-square tile, gradient + soft lighting).
Every logo is hand-composed vector artwork (no text, letters or emoji). Run build_icons.sh to render PNG sizes."""
import math, os, sys
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "svg")

def tile(c1, c2, body, extra_defs=""):
    return f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256" width="256" height="256">
<defs>
<linearGradient id="bg" x1="0.1" y1="0" x2="0.9" y2="1"><stop offset="0" stop-color="{c1}"/><stop offset="1" stop-color="{c2}"/></linearGradient>
<linearGradient id="gloss" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity="0.34"/><stop offset="1" stop-color="#fff" stop-opacity="0"/></linearGradient>
<linearGradient id="rim" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity="0.55"/><stop offset="0.5" stop-color="#fff" stop-opacity="0.05"/><stop offset="1" stop-color="#000" stop-opacity="0.25"/></linearGradient>
<linearGradient id="wh" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffffff"/><stop offset="1" stop-color="#dfe8f5"/></linearGradient>
<filter id="sh" x="-20%" y="-20%" width="140%" height="150%"><feDropShadow dx="0" dy="5" stdDeviation="5" flood-color="#000" flood-opacity="0.32"/></filter>
<filter id="tsh" x="-10%" y="-10%" width="120%" height="130%"><feDropShadow dx="0" dy="6" stdDeviation="6" flood-color="#000" flood-opacity="0.28"/></filter>
{extra_defs}
</defs>
<rect x="12" y="12" width="232" height="232" rx="58" fill="url(#bg)" filter="url(#tsh)"/>
<path d="M70 12h116a58 58 0 0 1 58 58v18C186 112 70 112 12 88V70A58 58 0 0 1 70 12z" fill="url(#gloss)" opacity="0.75"/>
<rect x="13" y="13" width="230" height="230" rx="57" fill="none" stroke="url(#rim)" stroke-width="2"/>
<g filter="url(#sh)">
{body}
</g>
</svg>
'''

def gear(cx, cy, r_out, r_in, teeth, hole, tw=0.42):
    pts = []
    step = 2 * math.pi / teeth
    for i in range(teeth):
        a = i * step
        for da, r in ((-tw * step / 2 - 0.10, r_in), (-tw * step / 2, r_out), (tw * step / 2, r_out), (tw * step / 2 + 0.10, r_in)):
            pts.append((cx + r * math.cos(a + da), cy + r * math.sin(a + da)))
    d = "M" + " L".join(f"{x:.1f} {y:.1f}" for x, y in pts) + "z"
    d += f" M{cx - hole} {cy} a{hole} {hole} 0 1 0 {2*hole} 0 a{hole} {hole} 0 1 0 {-2*hole} 0z"
    return d

def star(cx, cy, r, k=0.18):
    # four-point sparkle with concave sides
    p = []
    for i in range(4):
        a = i * math.pi / 2
        p.append((cx + r * math.cos(a - math.pi / 2), cy + r * math.sin(a - math.pi / 2)))
    d = f"M{p[0][0]:.1f} {p[0][1]:.1f}"
    for i in range(4):
        n = p[(i + 1) % 4]
        c = (cx + (cx - cx) , cy)
        d += f" Q{cx:.1f} {cy:.1f} {n[0]:.1f} {n[1]:.1f}"
    return d + "z"

W = "url(#wh)"
icons = {}

# ---- File Explorer: folder
icons["explorer"] = tile("#3b82f6", "#1d4ed8", '''
<path d="M50 88a14 14 0 0 1 14-14h40l18 18h72a14 14 0 0 1 14 14v78a14 14 0 0 1-14 14H64a14 14 0 0 1-14-14z" fill="#d98e04"/>
<rect x="58" y="104" width="140" height="22" rx="6" fill="#fff" opacity="0.9"/>
<path d="M44 112a14 14 0 0 1 14-14h140a14 14 0 0 1 14 14l-8 62a14 14 0 0 1-14 12H66a14 14 0 0 1-14-12z" fill="url(#fy)"/>
<path d="M44 112a14 14 0 0 1 14-14h140a14 14 0 0 1 14 14v6H44z" fill="#fff" opacity="0.28"/>
''', '<linearGradient id="fy" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffd966"/><stop offset="1" stop-color="#f6a609"/></linearGradient>')

# ---- Settings: gear
icons["settings"] = tile("#94a3b8", "#475569", f'''
<path d="{gear(128,128,76,58,10,22)}" fill="url(#wh)" fill-rule="evenodd"/>
<circle cx="128" cy="128" r="40" fill="none" stroke="#94a3b8" stroke-width="5" opacity="0.5"/>
''')

# ---- Terminal
icons["terminal"] = tile("#374151", "#0b1220", '''
<rect x="38" y="52" width="180" height="152" rx="20" fill="#0a0f1a" stroke="#6ee7b7" stroke-opacity="0.35" stroke-width="3"/>
<path d="M38 72a20 20 0 0 1 20-20h140a20 20 0 0 1 20 20v8H38z" fill="#1f2a3d"/>
<circle cx="60" cy="66" r="5.5" fill="#ff6b6b"/><circle cx="78" cy="66" r="5.5" fill="#ffd166"/><circle cx="96" cy="66" r="5.5" fill="#4ade80"/>
<path d="M66 110l34 26-34 26" fill="none" stroke="#4ade80" stroke-width="14" stroke-linecap="round" stroke-linejoin="round"/>
<rect x="116" y="160" width="62" height="13" rx="6.5" fill="#67e8f9"/>
''')

# ---- Task Manager: performance graph
icons["taskmanager"] = tile("#34d399", "#047857", '''
<rect x="40" y="48" width="176" height="160" rx="20" fill="#06281f" opacity="0.88"/>
<g stroke="#34d399" stroke-opacity="0.22" stroke-width="2"><path d="M56 88h144M56 118h144M56 148h144M56 178h144"/></g>
<path d="M56 170l26-8 22 12 26-52 22 26 20-46 28 18v60H56z" fill="#6ee7b7" opacity="0.28"/>
<path d="M56 170l26-8 22 12 26-52 22 26 20-46 28 18" fill="none" stroke="#a7f3d0" stroke-width="10" stroke-linecap="round" stroke-linejoin="round"/>
<circle cx="196" cy="102" r="9" fill="#fff"/>
''')

# ---- Appearance: theme half-moon palette
icons["appearance"] = tile("#c084fc", "#6d28d9", '''
<circle cx="128" cy="128" r="70" fill="url(#wh)"/>
<path d="M128 58a70 70 0 0 1 0 140z" fill="#2e1065"/>
<circle cx="104" cy="104" r="12" fill="#f472b6"/><circle cx="96" cy="138" r="10" fill="#38bdf8"/><circle cx="118" cy="168" r="9" fill="#facc15"/>
<circle cx="164" cy="112" r="6" fill="#fff"/><circle cx="168" cy="146" r="4" fill="#fff" opacity="0.8"/>
''')

# ---- Applications: grid of app tiles with a plus
icons["applications"] = tile("#2dd4bf", "#0f766e", '''
<rect x="48" y="48" width="74" height="74" rx="18" fill="url(#wh)"/>
<rect x="134" y="48" width="74" height="74" rx="18" fill="url(#wh)" opacity="0.92"/>
<rect x="48" y="134" width="74" height="74" rx="18" fill="url(#wh)" opacity="0.92"/>
<rect x="134" y="134" width="74" height="74" rx="18" fill="#fde68a"/>
<path d="M171 153v36M153 171h36" stroke="#b45309" stroke-width="10" stroke-linecap="round"/>
''')

# ---- System information: CPU chip
icons["sysinfo"] = tile("#38bdf8", "#1e40af", '''
<g stroke="url(#wh)" stroke-width="9" stroke-linecap="round">
<path d="M98 40v28M128 40v28M158 40v28M98 188v28M128 188v28M158 188v28M40 98h28M40 128h28M40 158h28M188 98h28M188 128h28M188 158h28"/></g>
<rect x="64" y="64" width="128" height="128" rx="22" fill="url(#wh)"/>
<rect x="92" y="92" width="72" height="72" rx="12" fill="#1e3a8a"/>
<rect x="108" y="108" width="40" height="40" rx="7" fill="#7dd3fc"/>
''')

# ---- SCREW AI: sparkles + orbit
icons["ai"] = tile("#8b5cf6", "#0891b2", f'''
<path d="M128 40Q132 124 216 128Q132 132 128 216Q124 132 40 128Q124 124 128 40z" fill="url(#wh)"/>
<path d="M190 38Q192 60 214 62Q192 64 190 86Q188 64 166 62Q188 60 190 38z" fill="#fff" opacity="0.95"/>
<path d="M70 168Q72 184 88 186Q72 188 70 204Q68 188 52 186Q68 184 70 168z" fill="#e0f2fe"/>
<circle cx="128" cy="128" r="12" fill="#7c3aed" opacity="0.9"/>
''')

# ---- Notepad: spiral note pad
icons["notepad"] = tile("#fbbf24", "#d97706", '''
<rect x="62" y="52" width="132" height="164" rx="16" fill="url(#wh)"/>
<path d="M62 68a16 16 0 0 1 16-16h100a16 16 0 0 1 16 16v26H62z" fill="#ef4444"/>
<g stroke="#9ca3af" stroke-width="8" stroke-linecap="round"><path d="M84 124h88M84 148h88M84 172h56"/></g>
<g fill="#374151"><rect x="82" y="38" width="10" height="28" rx="5"/><rect x="123" y="38" width="10" height="28" rx="5"/><rect x="164" y="38" width="10" height="28" rx="5"/></g>
''')

# ---- Calculator
keys = ''.join(f'<rect x="{78+i*34}" y="{128+j*32}" width="26" height="22" rx="7" fill="#cbd5e1"/>' for j in range(3) for i in range(3))
icons["calculator"] = tile("#fb923c", "#c2410c", f'''
<rect x="56" y="38" width="144" height="180" rx="22" fill="url(#wh)"/>
<rect x="72" y="54" width="112" height="46" rx="10" fill="#1f2937"/>
<path d="M82 90h64" stroke="#34d399" stroke-width="7" stroke-linecap="round"/>
{keys}
<rect x="180" y="128" width="2" height="0" />
''')
icons["calculator"] = icons["calculator"].replace('<rect x="146" y="192"', '<rect x="146" y="192"')

# ---- Paint: palette
icons["paint"] = tile("#f472b6", "#be123c", '''
<path d="M128 44c-47 0-84 33-84 78 0 46 37 82 84 82 14 0 20-9 15-20-5-10 1-22 14-22h24c20 0 31-12 31-30 0-48-36-88-84-88z" fill="url(#wh)"/>
<circle cx="92" cy="112" r="14" fill="#ef4444"/><circle cx="130" cy="82" r="14" fill="#facc15"/>
<circle cx="172" cy="104" r="14" fill="#22c55e"/><circle cx="82" cy="156" r="14" fill="#3b82f6"/>
<ellipse cx="164" cy="170" rx="13" ry="11" fill="#cbd5e1"/>
''')

# ---- Browser: globe + compass needle
icons["browser"] = tile("#38bdf8", "#1d4ed8", '''
<circle cx="128" cy="128" r="78" fill="#0b3b9a" opacity="0.55"/>
<circle cx="128" cy="128" r="72" fill="none" stroke="url(#wh)" stroke-width="10"/>
<ellipse cx="128" cy="128" rx="30" ry="72" fill="none" stroke="#fff" stroke-width="7" opacity="0.9"/>
<path d="M58 106h140M58 150h140M128 56v144" stroke="#fff" stroke-width="7" opacity="0.9" fill="none"/>
<path d="M176 80l-24 72-48 24 24-72z" fill="#fb923c" stroke="#fff" stroke-width="6" stroke-linejoin="round"/>
<circle cx="128" cy="128" r="8" fill="#fff"/>
''')

# ---- Media Player
icons["mediaplayer"] = tile("#fb7185", "#9f1239", '''
<circle cx="128" cy="116" r="66" fill="url(#wh)"/>
<path d="M112 84l50 32-50 32z" fill="#e11d48" stroke="#e11d48" stroke-width="8" stroke-linejoin="round"/>
<rect x="52" y="204" width="152" height="12" rx="6" fill="#fff" opacity="0.3"/>
<rect x="52" y="204" width="86" height="12" rx="6" fill="#fff"/>
''')

# ---- Image Viewer
icons["imageviewer"] = tile("#34d399", "#0e7490", '''
<rect x="44" y="56" width="168" height="144" rx="18" fill="url(#wh)"/>
<rect x="56" y="68" width="144" height="120" rx="10" fill="#7dd3fc"/>
<circle cx="164" cy="100" r="15" fill="#fde047"/>
<path d="M56 188v-24l42-44 36 38 22-24 44 40v14a10 10 0 0 1-10 10H66a10 10 0 0 1-10-10z" fill="#15803d"/>
<path d="M98 120l36 38H70z" fill="#22c55e" opacity="0.8"/>
''')

# ---- Software Store: shopping bag
icons["store"] = tile("#f97316", "#c026d3", '''
<path d="M92 96v-12a36 36 0 0 1 72 0v12" fill="none" stroke="#fff" stroke-width="12" stroke-linecap="round"/>
<path d="M56 96h144l10 104a16 16 0 0 1-16 18H62a16 16 0 0 1-16-18z" fill="url(#wh)"/>
<path d="M128 126l9 18 20 3-14 14 3 20-18-10-18 10 3-20-14-14 20-3z" fill="#f97316"/>
''')

# ---- Windows compatibility (runs Windows programs)
win = '''<rect x="44" y="52" width="168" height="152" rx="18" fill="url(#wh)"/>
<path d="M44 70a18 18 0 0 1 18-18h132a18 18 0 0 1 18 18v14H44z" fill="#1e3a8a"/>
<circle cx="62" cy="68" r="5" fill="#93c5fd"/><circle cx="78" cy="68" r="5" fill="#93c5fd"/>'''
icons["wincompat"] = tile("#60a5fa", "#4338ca", win + '''
<path d="M72 130h112M164 112l20 18-20 18M184 164H72M92 146l-20 18 20 18" fill="none" stroke="#4338ca" stroke-width="10" stroke-linecap="round" stroke-linejoin="round"/>''')
icons["wincompat-open"] = tile("#818cf8", "#1e1b4b", win + '''
<path d="M88 112h60l24 24v44a8 8 0 0 1-8 8H88a8 8 0 0 1-8-8v-60a8 8 0 0 1 8-8z" fill="#c7d2fe"/>
<path d="M148 112v24h24" fill="#818cf8"/>
<path d="M118 172h46M148 156l16 16-16 16" fill="none" stroke="#4338ca" stroke-width="9" stroke-linecap="round" stroke-linejoin="round"/>''')

# ---- AppImage launcher: cube with launch arrow
cube = '''<path d="M128 44l72 38v82l-72 38-72-38V82z" fill="#bbf7d0"/>
<path d="M128 44l72 38-72 38-72-38z" fill="#fff"/>
<path d="M128 120v82l-72-38V82z" fill="#86efac"/>
<path d="M128 120v82l72-38V82z" fill="#4ade80"/>'''
icons["appimage-launcher"] = tile("#4ade80", "#15803d", cube + '''
<path d="M128 186v-44M108 160l20-20 20 20" fill="none" stroke="#166534" stroke-width="11" stroke-linecap="round" stroke-linejoin="round"/>''')

# ---- Package installer: box with download arrow
icons["pkg-installer"] = tile("#c084fc", "#7e22ce", '''
<path d="M52 118h152l-12 84a12 12 0 0 1-12 10H76a12 12 0 0 1-12-10z" fill="#d6a56a"/>
<path d="M52 118h152l-8 20H60z" fill="#ecc489"/>
<path d="M88 118V92l40-18 40 18v26z" fill="#f2d3a1"/>
<path d="M128 40v66M104 84l24 24 24-24" fill="none" stroke="#fff" stroke-width="13" stroke-linecap="round" stroke-linejoin="round"/>
<rect x="104" y="150" width="48" height="12" rx="6" fill="#a97a43"/>''')

# ---- KryOffice suite and apps
page = '<path d="M70 40h78l46 46v114a16 16 0 0 1-16 16H70a16 16 0 0 1-16-16V56a16 16 0 0 1 16-16z" fill="url(#wh)"/><path d="M148 40v34a12 12 0 0 0 12 12h34z" fill="#c7d2e6"/>'
icons["kryoffice"] = tile("#3b82f6", "#1e3a8a", '''
<rect x="42" y="74" width="106" height="132" rx="14" fill="#93c5fd" transform="rotate(-9 95 140)"/>
<rect x="150" y="70" width="64" height="136" rx="12" fill="#86efac" transform="rotate(8 182 138)"/>
<rect x="66" y="48" width="124" height="164" rx="16" fill="url(#wh)"/>
<g stroke="#2563eb" stroke-width="9" stroke-linecap="round"><path d="M88 88h80M88 116h80M88 144h54"/></g>
<circle cx="164" cy="176" r="14" fill="#f59e0b"/>''')
icons["kryoffice-writer"] = tile("#60a5fa", "#1d4ed8", page + '''
<g stroke="#2563eb" stroke-width="9" stroke-linecap="round"><path d="M80 112h96M80 136h96M80 160h60"/></g>
<path d="M172 176l20-20 12 12-20 20-18 6z" fill="#f59e0b"/>''')
icons["kryoffice-sheets"] = tile("#4ade80", "#15803d", '''
<rect x="46" y="48" width="164" height="160" rx="18" fill="url(#wh)"/>
<path d="M46 66a18 18 0 0 1 18-18h128a18 18 0 0 1 18 18v22H46z" fill="#16a34a"/>
<g stroke="#16a34a" stroke-width="7" opacity="0.75"><path d="M46 122h164M46 158h164M100 88v120M156 88v120"/></g>
<rect x="104" y="126" width="48" height="28" fill="#bbf7d0" opacity="0.8"/>''')
icons["kryoffice-slides"] = tile("#fb923c", "#c2410c", '''
<rect x="42" y="50" width="172" height="112" rx="14" fill="url(#wh)"/>
<path d="M128 70a36 36 0 1 0 36 36h-36z" fill="#f97316"/><path d="M136 62a36 36 0 0 1 36 36h-36z" fill="#fdba74"/>
<path d="M128 162v36M92 214l36-30 36 30" fill="none" stroke="#fff" stroke-width="11" stroke-linecap="round" stroke-linejoin="round"/>''')
icons["kryoffice-pdf"] = tile("#f87171", "#b91c1c", page + '''
<path d="M150 150h30v64l-15-12-15 12z" fill="#dc2626"/>
<g stroke="#dc2626" stroke-width="9" stroke-linecap="round"><path d="M80 112h92M80 136h60"/></g>
<circle cx="98" cy="176" r="16" fill="none" stroke="#dc2626" stroke-width="9"/>''')

# ---- generic file (search results)
icons["file"] = tile("#94a3b8", "#475569", page + '<g stroke="#64748b" stroke-width="9" stroke-linecap="round"><path d="M82 130h92M82 154h92M82 178h56"/></g>')

# clean the ai star helper unused var warning
os.makedirs(OUT, exist_ok=True)
for name, svg in icons.items():
    with open(os.path.join(OUT, f"{name}.svg"), "w") as f:
        f.write(svg)
print(len(icons), "svg written")
