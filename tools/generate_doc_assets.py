#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Execute live MeshX pipelines and generate rendered PNGs, SVGs, WebGL models, and CLI logs."""

from __future__ import annotations

import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "python"))

if not os.environ.get("MESHX_LIB"):
    for cand in [
        ROOT / "build" / "release" / "libmeshx_c.so",
        ROOT / "build" / "dev" / "libmeshx_c.so",
        ROOT / "build" / "gui" / "libmeshx_c.so",
    ]:
        if cand.exists():
            os.environ["MESHX_LIB"] = str(cand)
            break

import meshx  # noqa: E402

MAT_COLORS = {
    "fuel": "#ef4444",
    "UO2": "#ef4444",
    "shield": "#64748b",
    "EUROFER97": "#64748b",
    "breeder": "#10b981",
    "Li4SiO4": "#10b981",
    "plasma": "#c026d3",
    "vacuum": "#c026d3",
    "tungsten": "#f59e0b",
    "armor": "#f59e0b",
    "tf_coil": "#d97706",
    "copper": "#d97706",
    "steel": "#3b82f6",
    "water": "#06b6d4",
    "Graveyard": "#94a3b8",
}


def find_cli_bin() -> str | None:
    for cand in [
        ROOT / "build" / "release" / "meshx",
        ROOT / "build" / "dev" / "meshx",
        ROOT / "build" / "gui" / "meshx",
        shutil.which("meshx") and Path(shutil.which("meshx")),
    ]:
        if cand and Path(cand).exists():
            return str(cand)
    return None


def write_off_box(path: Path, cx: float, cy: float, cz: float, dx: float, dy: float, dz: float) -> None:
    hx, hy, hz = dx * 0.5, dy * 0.5, dz * 0.5
    pts = [
        (cx - hx, cy - hy, cz - hz),
        (cx + hx, cy - hy, cz - hz),
        (cx + hx, cy + hy, cz - hz),
        (cx - hx, cy + hy, cz - hz),
        (cx - hx, cy - hy, cz + hz),
        (cx + hx, cy - hy, cz + hz),
        (cx + hx, cy + hy, cz + hz),
        (cx - hx, cy + hy, cz + hz),
    ]
    tris = [
        (0, 2, 1), (0, 3, 2),
        (4, 5, 6), (4, 6, 7),
        (0, 1, 5), (0, 5, 4),
        (1, 2, 6), (1, 6, 5),
        (2, 3, 7), (2, 7, 6),
        (3, 0, 4), (3, 4, 7),
    ]
    lines = ["OFF", f"{len(pts)} {len(tris)} 0"]
    lines.extend(f"{x:.6f} {y:.6f} {z:.6f}" for x, y, z in pts)
    lines.extend(f"3 {a} {b} {c}" for a, b, c in tris)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def write_off_prism_ring_sector(
    path: Path,
    r_inner: float,
    r_outer: float,
    z_half: float,
    theta0_deg: float,
    theta1_deg: float,
    n_seg: int = 24,
) -> None:
    """Closed watertight annular cylindrical sector in OFF format."""
    pts = []
    for k in range(n_seg + 1):
        th = math.radians(theta0_deg + (theta1_deg - theta0_deg) * k / n_seg)
        ct, st = math.cos(th), math.sin(th)
        pts.append((r_inner * ct, r_inner * st, -z_half))
        pts.append((r_outer * ct, r_outer * st, -z_half))
        pts.append((r_outer * ct, r_outer * st, z_half))
        pts.append((r_inner * ct, r_inner * st, z_half))
    tris = []
    for k in range(n_seg):
        b0 = k * 4
        b1 = (k + 1) * 4
        # bottom (-z)
        tris.extend([(b0 + 0, b1 + 0, b1 + 1), (b0 + 0, b1 + 1, b0 + 1)])
        # outer (+r)
        tris.extend([(b0 + 1, b1 + 1, b1 + 2), (b0 + 1, b1 + 2, b0 + 2)])
        # top (+z)
        tris.extend([(b0 + 2, b1 + 2, b1 + 3), (b0 + 2, b1 + 3, b0 + 3)])
        # inner (-r)
        tris.extend([(b0 + 3, b1 + 3, b1 + 0), (b0 + 3, b1 + 0, b0 + 0)])
    # End caps if partial sector
    if abs((theta1_deg - theta0_deg) % 360.0) > 1e-6:
        tris.extend([(0, 1, 2), (0, 2, 3)])
        e = n_seg * 4
        tris.extend([(e + 0, e + 2, e + 1), (e + 0, e + 3, e + 2)])
    lines = ["OFF", f"{len(pts)} {len(tris)} 0"]
    lines.extend(f"{x:.6f} {y:.6f} {z:.6f}" for x, y, z in pts)
    lines.extend(f"3 {a} {b} {c}" for a, b, c in tris)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def write_tokamak_layer_off(
    path: Path,
    r0: float,
    a_inner: float,
    a_outer: float,
    kappa: float,
    delta: float,
    phi0_deg: float,
    phi1_deg: float,
    n_pol: int = 26,
    n_tor: int = 18,
) -> None:
    """Watertight D-shaped tokamak shell (or core plasma if a_inner == 0) sector."""
    def rz(a: float, th: float) -> tuple[float, float]:
        return (r0 + a * math.cos(th + delta * math.sin(th)), kappa * a * math.sin(th))

    pts: list[tuple[float, float, float]] = []
    tris: list[tuple[int, int, int]] = []

    if a_inner <= 1e-9:
        # Solid D-core (plasma)
        rings = []
        for j in range(n_tor + 1):
            phi = math.radians(phi0_deg + (phi1_deg - phi0_deg) * j / n_tor)
            cp, sp = math.cos(phi), math.sin(phi)
            ring = []
            for i in range(n_pol):
                th = 2.0 * math.pi * i / n_pol
                R, Z = rz(a_outer, th)
                ring.append(len(pts))
                pts.append((R * cp, R * sp, Z))
            rings.append(ring)
        for j in range(n_tor):
            rA, rB = rings[j], rings[j + 1]
            for i in range(n_pol):
                inext = (i + 1) % n_pol
                tris.append((rA[i], rB[i], rB[inext]))
                tris.append((rA[i], rB[inext], rA[inext]))
        # End caps with center vertex
        for j, rev in [(0, False), (n_tor, True)]:
            phi = math.radians(phi0_deg + (phi1_deg - phi0_deg) * j / n_tor)
            c_idx = len(pts)
            pts.append((r0 * math.cos(phi), r0 * math.sin(phi), 0.0))
            ring = rings[j]
            for i in range(n_pol):
                inext = (i + 1) % n_pol
                tris.append((c_idx, ring[inext], ring[i]) if rev else (c_idx, ring[i], ring[inext]))
    else:
        # Hollow D-shell between a_inner and a_outer
        grid = []
        for j in range(n_tor + 1):
            phi = math.radians(phi0_deg + (phi1_deg - phi0_deg) * j / n_tor)
            cp, sp = math.cos(phi), math.sin(phi)
            layer_pair = []
            for i in range(n_pol):
                th = 2.0 * math.pi * i / n_pol
                Ri, Zi = rz(a_inner, th)
                Ro, Zo = rz(a_outer, th)
                idx_in = len(pts)
                pts.append((Ri * cp, Ri * sp, Zi))
                idx_out = len(pts)
                pts.append((Ro * cp, Ro * sp, Zo))
                layer_pair.append((idx_in, idx_out))
            grid.append(layer_pair)
        for j in range(n_tor):
            gA, gB = grid[j], grid[j + 1]
            for i in range(n_pol):
                inext = (i + 1) % n_pol
                # Outer wall (outward)
                tris.append((gA[i][1], gB[i][1], gB[inext][1]))
                tris.append((gA[i][1], gB[inext][1], gA[inext][1]))
                # Inner wall (inward toward plasma)
                tris.append((gA[i][0], gA[inext][0], gB[inext][0]))
                tris.append((gA[i][0], gB[inext][0], gB[i][0]))
        # End caps at phi0 and phi1
        for j, rev in [(0, False), (n_tor, True)]:
            g = grid[j]
            for i in range(n_pol):
                inext = (i + 1) % n_pol
                a0, a1 = g[i][0], g[i][1]
                b0, b1 = g[inext][0], g[inext][1]
                if rev:
                    tris.extend([(a0, b0, b1), (a0, b1, a1)])
                else:
                    tris.extend([(a0, a1, b1), (a0, b1, b0)])

    lines = ["OFF", f"{len(pts)} {len(tris)} 0"]
    lines.extend(f"{x:.6f} {y:.6f} {z:.6f}" for x, y, z in pts)
    lines.extend(f"3 {a} {b} {c}" for a, b, c in tris)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def parse_vtk_polydata(vtk_path: Path) -> tuple[list[float], list[int], list[int]]:
    """Parse ASCII legacy VTK written by MeshX (points, triangles, CELL_DATA volume_id)."""
    lines = vtk_path.read_text(encoding="utf-8").splitlines()
    nodes: list[float] = []
    tris: list[int] = []
    tri_vols: list[int] = []
    i = 0
    while i < len(lines):
        toks = lines[i].split()
        if not toks:
            i += 1
            continue
        if toks[0] == "POINTS":
            n_pts = int(toks[1])
            i += 1
            for _ in range(n_pts):
                x, y, z = map(float, lines[i].split()[:3])
                nodes.extend([x, y, z])
                i += 1
            continue
        if toks[0] == "POLYGONS":
            n_cells = int(toks[1])
            i += 1
            for _ in range(n_cells):
                vals = list(map(int, lines[i].split()))
                if vals[0] == 3:
                    tris.extend(vals[1:4])
                i += 1
            continue
        if toks[0] == "SCALARS" and toks[1] == "volume_id":
            i += 2  # skip LOOKUP_TABLE default
            while i < len(lines) and len(tri_vols) < len(tris) // 3:
                line = lines[i].strip()
                if not line:
                    i += 1
                    continue
                if any(line.startswith(k) for k in ("SCALARS", "CELL_DATA", "POINT_DATA")):
                    break
                tri_vols.extend(int(x) for x in line.split())
                i += 1
            continue
        i += 1
    if len(tri_vols) < len(tris) // 3:
        tri_vols.extend([1] * (len(tris) // 3 - len(tri_vols)))
    return nodes, tris, tri_vols[: len(tris) // 3]


def hex_to_rgb(h: str) -> tuple[int, int, int]:
    h = h.lstrip("#")
    return int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16)


def render_mesh_png(
    out_png: Path,
    nodes: list[float],
    tris: list[int],
    tri_vols: list[int],
    vol_meta: list[dict],
    title: str,
    subtitle: str,
    mode: str = "edges",
    yaw_deg: float = 42.0,
    pitch_deg: float = 24.0,
    width: int = 1280,
    height: int = 760,
) -> None:
    """Render supersampled 3D MeshX viewport PNG directly from faceted triangles."""
    ss = 2
    W, H = width * ss, height * ss
    img = Image.new("RGB", (W, H), (52, 52, 102))
    draw = ImageDraw.Draw(img, "RGBA")

    # Classic MeshX gradient backdrop (#343466 -> #9696aa)
    for y in range(H):
        t = y / max(1, H - 1)
        r = int(52 * (1 - t) + 150 * t)
        g = int(52 * (1 - t) + 150 * t)
        b = int(102 * (1 - t) + 170 * t)
        draw.line([(0, y), (W, y)], fill=(r, g, b))

    n_pts = len(nodes) // 3
    xs = nodes[0::3]
    ys = nodes[1::3]
    zs = nodes[2::3]
    cx = 0.5 * (min(xs) + max(xs))
    cy = 0.5 * (min(ys) + max(ys))
    cz = 0.5 * (min(zs) + max(zs))
    diag = math.sqrt((max(xs) - min(xs)) ** 2 + (max(ys) - min(ys)) ** 2 + (max(zs) - min(zs)) ** 2) or 1.0

    yaw = math.radians(yaw_deg)
    pitch = math.radians(pitch_deg)
    cyaw, syaw = math.cos(yaw), math.sin(yaw)
    cpit, spit = math.cos(pitch), math.sin(pitch)

    # Rotate into camera space (+Z toward viewer)
    cam_pts: list[tuple[float, float, float]] = []
    for i in range(n_pts):
        x, y, z = nodes[i * 3] - cx, nodes[i * 3 + 1] - cy, nodes[i * 3 + 2] - cz
        rx = x * cyaw - y * syaw
        ry = x * syaw + y * cyaw
        rz = z
        vx = ry
        vy = rz * cpit - rx * spit
        vz = rx * cpit + rz * spit
        cam_pts.append((vx, vy, vz))

    scale = min(W, H) * 0.98 / diag
    ox, oy = W * 0.5, H * 0.54
    color_by_id = {v["id"]: hex_to_rgb(v["color"]) for v in vol_meta}

    l1 = (0.45, 0.70, 0.55)
    l1_len = math.sqrt(sum(c * c for c in l1))
    l1 = tuple(c / l1_len for c in l1)

    projected = []
    n_tris = len(tris) // 3
    for t in range(n_tris):
        i0, i1, i2 = tris[t * 3], tris[t * 3 + 1], tris[t * 3 + 2]
        p0, p1, p2 = cam_pts[i0], cam_pts[i1], cam_pts[i2]
        ux, uy, uz = p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]
        vx, vy, vz = p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]
        nx = uy * vz - uz * vy
        ny = uz * vx - ux * vz
        nz = ux * vy - uy * vx
        nl = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
        nx, ny, nz = nx / nl, ny / nl, nz / nl
        if mode != "xray" and mode != "wire" and nz < -0.05:
            # Skip backfaces on closed shaded shells for clean sorting
            pass
        depth = (p0[2] + p1[2] + p2[2]) / 3.0
        if nz < 0:
            nx, ny, nz = -nx, -ny, -nz
        diff = max(0.0, nx * l1[0] + ny * l1[1] + nz * l1[2])
        base = color_by_id.get(tri_vols[t], (96, 165, 250))
        shade = 0.34 + 0.66 * diff
        col = (min(255, int(base[0] * shade)), min(255, int(base[1] * shade)), min(255, int(base[2] * shade)))
        poly = [
            (ox + p0[0] * scale, oy - p0[1] * scale),
            (ox + p1[0] * scale, oy - p1[1] * scale),
            (ox + p2[0] * scale, oy - p2[1] * scale),
        ]
        projected.append((depth, poly, col))

    projected.sort(key=lambda item: item[0])
    for _, poly, col in projected:
        if mode == "wire":
            draw.polygon(poly, outline=(226, 238, 255, 220), width=2)
        elif mode == "xray":
            draw.polygon(poly, fill=(col[0], col[1], col[2], 78), outline=(255, 255, 255, 36))
        elif mode == "edges":
            draw.polygon(poly, fill=col + (255,), outline=(18, 26, 40, 120))
        else:
            draw.polygon(poly, fill=col + (255,))

    # Subtle HUD pill overlay
    from PIL import ImageFont
    font_path = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
    if Path(font_path).exists():
        f_title = ImageFont.truetype(font_path, 34)
        f_sub = ImageFont.truetype(font_path, 26)
    else:
        f_title = ImageFont.load_default()
        f_sub = ImageFont.load_default()
    draw.rounded_rectangle([(32, 28), (1160, 148)], radius=22, fill=(15, 23, 42, 205), outline=(148, 163, 184, 110), width=3)
    draw.text((58, 44), title, fill=(248, 250, 252, 255), font=f_title)
    draw.text((58, 92), subtitle, fill=(110, 231, 183, 255), font=f_sub)

    out_png.parent.mkdir(parents=True, exist_ok=True)
    img.resize((width, height), Image.Resampling.LANCZOS).save(out_png)


def write_architecture_svgs(img_dir: Path) -> None:
    img_dir.mkdir(parents=True, exist_ok=True)
    arch_svg = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 920 330" font-family="Inter,Segoe UI,Arial,sans-serif">
  <defs>
    <linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0%" stop-color="#f8fafc"/>
      <stop offset="100%" stop-color="#eef2ff"/>
    </linearGradient>
    <marker id="arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">
      <path d="M 0 1 L 10 5 L 0 9 z" fill="#475569"/>
    </marker>
  </defs>
  <rect width="920" height="330" rx="14" fill="url(#bg)" stroke="#cbd5e1"/>
  <text x="28" y="34" font-size="18" font-weight="700" fill="#0f172a">MeshX Layered C++20 Architecture &amp; Pipeline Flow</text>
  <!-- Pipeline Boxes -->
  <g font-size="13" font-weight="600" text-anchor="middle">
    <rect x="28" y="64" width="132" height="58" rx="8" fill="#dbeafe" stroke="#2563eb"/>
    <text x="94" y="89" fill="#1e3a8a">1. CAD / Script</text>
    <text x="94" y="108" font-size="11" font-weight="400" fill="#334155">STEP · BREP · CQ · Paramak</text>

    <rect x="182" y="64" width="124" height="58" rx="8" fill="#e0e7ff" stroke="#4f46e5"/>
    <text x="244" y="89" fill="#312e81">2. Heal &amp; Imprint</text>
    <text x="244" y="108" font-size="11" font-weight="400" fill="#334155">OCCT Fuse · Overlaps</text>

    <rect x="328" y="64" width="128" height="58" rx="8" fill="#d1fae5" stroke="#059669"/>
    <text x="392" y="89" fill="#064e3b">3. Watertight Facet</text>
    <text x="392" y="108" font-size="11" font-weight="400" fill="#334155">Shared-Edge / Gmsh</text>

    <rect x="478" y="64" width="124" height="58" rx="8" fill="#fef3c7" stroke="#d97706"/>
    <text x="540" y="89" fill="#78350f">4. Materials &amp; BCs</text>
    <text x="540" y="108" font-size="11" font-weight="400" fill="#334155">Globs · Graveyard</text>

    <rect x="624" y="64" width="124" height="58" rx="8" fill="#fce7f3" stroke="#db2777"/>
    <text x="686" y="89" fill="#831843">5. Verify</text>
    <text x="686" y="108" font-size="11" font-weight="400" fill="#334155">Half-Edge · BVH · OpenMC</text>

    <rect x="770" y="64" width="122" height="58" rx="8" fill="#0f172a" stroke="#0f172a"/>
    <text x="831" y="89" fill="#f8fafc">6. Export</text>
    <text x="831" y="108" font-size="11" font-weight="400" fill="#cbd5e1">.h5m · .vtk · .msh · JSON</text>
  </g>
  <g stroke="#475569" stroke-width="2" marker-end="url(#arrow)">
    <line x1="160" y1="93" x2="180" y2="93"/>
    <line x1="306" y1="93" x2="326" y2="93"/>
    <line x1="456" y1="93" x2="476" y2="93"/>
    <line x1="602" y1="93" x2="622" y2="93"/>
    <line x1="748" y1="93" x2="768" y2="93"/>
  </g>
  <!-- Library Layering -->
  <rect x="28" y="152" width="864" height="152" rx="10" fill="#ffffff" stroke="#cbd5e1"/>
  <text x="46" y="176" font-size="14" font-weight="700" fill="#0f172a">Enforced One-Way Library DAG (meshx::api::Project Facade)</text>
  <g font-size="12" font-weight="600" text-anchor="middle">
    <rect x="46" y="194" width="118" height="36" rx="6" fill="#f1f5f9" stroke="#64748b"/>
    <text x="105" y="216" fill="#0f172a">meshx_core</text>
    <rect x="184" y="194" width="118" height="36" rx="6" fill="#e0f2fe" stroke="#0284c7"/>
    <text x="243" y="216" fill="#0c4a6e">meshx_geom</text>
    <rect x="322" y="194" width="118" height="36" rx="6" fill="#dcfce7" stroke="#16a34a"/>
    <text x="381" y="216" fill="#14532d">meshx_facet</text>
    <rect x="460" y="194" width="124" height="36" rx="6" fill="#fef9c3" stroke="#ca8a04"/>
    <text x="522" y="216" fill="#713f12">meshx_dagmc</text>
    <rect x="604" y="194" width="124" height="36" rx="6" fill="#fee2e2" stroke="#dc2626"/>
    <text x="666" y="216" fill="#7f1d1d">meshx_verify</text>
    <rect x="748" y="194" width="124" height="36" rx="6" fill="#ede9fe" stroke="#7c3aed"/>
    <text x="810" y="216" fill="#4c1d95">meshx_api</text>
  </g>
  <g stroke="#64748b" stroke-width="1.8" marker-end="url(#arrow)">
    <line x1="164" y1="212" x2="182" y2="212"/>
    <line x1="302" y1="212" x2="320" y2="212"/>
    <line x1="440" y1="212" x2="458" y2="212"/>
    <line x1="584" y1="212" x2="602" y2="212"/>
    <line x1="728" y1="212" x2="746" y2="212"/>
  </g>
  <g font-size="12" font-weight="600" text-anchor="middle">
    <rect x="190" y="250" width="160" height="36" rx="6" fill="#1e293b"/>
    <text x="270" y="272" fill="#f8fafc">meshx CLI</text>
    <rect x="380" y="250" width="200" height="36" rx="6" fill="#2563eb"/>
    <text x="480" y="272" fill="#ffffff">Python API (libmeshx_c.so)</text>
    <rect x="610" y="250" width="262" height="36" rx="6" fill="#059669"/>
    <text x="741" y="272" fill="#ffffff">Qt6 OpenGL GUI (meshx-gui)</text>
  </g>
</svg>
"""
    (img_dir / "pipeline_architecture.svg").write_text(arch_svg, encoding="utf-8")

    shared_svg = """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 820 240" font-family="Inter,Segoe UI,Arial,sans-serif">
  <rect width="820" height="240" rx="12" fill="#f8fafc" stroke="#cbd5e1"/>
  <text x="24" y="32" font-size="16" font-weight="700" fill="#0f172a">Watertight by Construction: Shared-Edge Extraction vs. Unmerged T-Junctions</text>
  <!-- Left: Broken -->
  <rect x="24" y="48" width="370" height="170" rx="8" fill="#fff1f2" stroke="#fda4af"/>
  <text x="40" y="72" font-size="13" font-weight="700" fill="#9f1239">Without Shared-Edge / Imprint (Leak)</text>
  <polygon points="56,96 196,96 196,192 56,192" fill="#fecdd3" stroke="#be123c" stroke-width="2"/>
  <line x1="56" y1="96" x2="196" y2="192" stroke="#be123c" stroke-width="1.5"/>
  <polygon points="204,96 356,96 356,192 204,192" fill="#fed7aa" stroke="#c2410c" stroke-width="2"/>
  <line x1="204" y1="144" x2="356" y2="96" stroke="#c2410c" stroke-width="1.5"/>
  <line x1="204" y1="144" x2="356" y2="192" stroke="#c2410c" stroke-width="1.5"/>
  <circle cx="200" cy="144" r="6" fill="#dc2626"/>
  <text x="212" y="210" font-size="11" fill="#9f1239">Mismatched boundary nodes &amp; T-junction</text>
  <!-- Right: Watertight -->
  <rect x="424" y="48" width="372" height="170" rx="8" fill="#ecfdf5" stroke="#6ee7b7"/>
  <text x="440" y="72" font-size="13" font-weight="700" fill="#065f46">MeshX Shared-Edge Extraction (0 Open Edges)</text>
  <polygon points="456,96 610,96 610,192 456,192" fill="#a7f3d0" stroke="#047857" stroke-width="2"/>
  <polygon points="610,96 762,96 762,192 610,192" fill="#bfdbfe" stroke="#1d4ed8" stroke-width="2"/>
  <line x1="456" y1="96" x2="610" y2="144" stroke="#047857" stroke-width="1.5"/>
  <line x1="456" y1="192" x2="610" y2="144" stroke="#047857" stroke-width="1.5"/>
  <line x1="610" y1="144" x2="762" y2="96" stroke="#1d4ed8" stroke-width="1.5"/>
  <line x1="610" y1="144" x2="762" y2="192" stroke="#1d4ed8" stroke-width="1.5"/>
  <circle cx="610" cy="96" r="5" fill="#059669"/>
  <circle cx="610" cy="144" r="5" fill="#059669"/>
  <circle cx="610" cy="192" r="5" fill="#059669"/>
  <text x="470" y="210" font-size="11" fill="#065f46">Single Poly_PolygonOnTriangulation node list per shared edge</text>
</svg>
"""
    (img_dir / "watertight_shared_edge.svg").write_text(shared_svg, encoding="utf-8")


def run_case(
    name: str,
    parts: list[tuple[Path, str, str]],
    out_models: Path,
    out_images: Path,
    out_gen: Path,
    title: str,
    add_graveyard: bool = False,
    yaw: float = 42.0,
    pitch: float = 24.0,
    cli_bin: str | None = None,
) -> None:
    p = meshx.Project(units="cm")
    vol_specs = []
    for path, vname, mat in parts:
        sub = meshx.Project(units="cm")
        sub.import_cad(path)
        for v in sub.volumes:
            vol_specs.append((vname, mat))
    # Import first part then merge/load combined: easiest via CLI or multi-import?
    # Build single combined multi-volume OFF or import sequentially if supported:
    # Let's combine parts into one multi-part OFF? Wait: OFF is single-mesh!
    # Instead, let's check: multiple STL solids OR write separate OFF -> convert/verify, OR write multi-solid ASCII STL!
    # Wait: let's check if facet_import handles multiple solids in one ASCII STL!
    stl_path = parts[0][0].parent / f"{name}_assembly.stl"
    with stl_path.open("w", encoding="utf-8") as fh:
        for path, vname, _mat in parts:
            lines = path.read_text(encoding="utf-8").splitlines()
            nv, nf, _ = map(int, lines[1].split())
            pts = [tuple(map(float, lines[2 + i].split())) for i in range(nv)]
            faces = [tuple(map(int, lines[2 + nv + i].split()[1:4])) for i in range(nf)]
            fh.write(f"solid {vname}\n")
            for a, b, c in faces:
                p0, p1, p2 = pts[a], pts[b], pts[c]
                ux, uy, uz = p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]
                vx, vy, vz = p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]
                nx, ny, nz = uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
                nl = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
                fh.write(f"  facet normal {nx/nl:.6g} {ny/nl:.6g} {nz/nl:.6g}\n    outer loop\n")
                for pt in (p0, p1, p2):
                    fh.write(f"      vertex {pt[0]:.6g} {pt[1]:.6g} {pt[2]:.6g}\n")
                fh.write("    endloop\n  endfacet\n")
            fh.write(f"endsolid {vname}\n")

    p.import_cad(stl_path)
    p.assign_from_cad_names()
    for v, (vname, mat) in zip(p.volumes, [(vname, mat) for _, vname, mat in parts]):
        p.rename_volume(v.id, vname)
        p.assign_material([v.id], mat, overwrite=True)
    rep = p.verify(ray_samples=2000)

    h5m_out = out_gen / f"{name}.h5m"
    vtk_out = out_gen / f"{name}.vtk"
    json_out = out_gen / f"{name}_report.json"
    p.export_dagmc(h5m_out, vtk_path=vtk_out, report_json_path=json_out)

    cli_log = ""
    if cli_bin:
        inspect_res = subprocess.run([cli_bin, "inspect", str(stl_path)], capture_output=True, text=True, check=False)
        verify_res = subprocess.run([cli_bin, "verify", str(h5m_out), "--rays", "2000"], capture_output=True, text=True, check=False)
        cli_log = f"$ meshx inspect {name}.stl\n{inspect_res.stdout.strip()}\n\n$ meshx verify {name}.h5m --rays 2000\n{verify_res.stdout.strip()}"
        (out_gen / f"{name}_cli.txt").write_text(cli_log + "\n", encoding="utf-8")

    nodes, tris, tri_vols = parse_vtk_polydata(vtk_out)
    xs, ys, zs = nodes[0::3], nodes[1::3], nodes[2::3]
    vol_list = []
    for v in p.volumes:
        if v.material == "Graveyard":
            continue
        vol_list.append({
            "id": v.id,
            "name": v.name,
            "material": v.material,
            "volume": round(v.volume, 3),
            "color": MAT_COLORS.get(v.material, MAT_COLORS.get(v.name, "#3b82f6")),
        })

    # Filter out Graveyard triangles in the interactive model preview if present
    kept_tris = []
    kept_vols = []
    gy_ids = {v.id for v in p.volumes if v.material == "Graveyard"}
    for t in range(len(tris) // 3):
        vid = tri_vols[t]
        if vid in gy_ids:
            continue
        kept_tris.extend(tris[t * 3 : t * 3 + 3])
        kept_vols.append(vid)

    model_payload = {
        "name": name,
        "title": title,
        "nodes": [round(val, 4) for val in nodes],
        "tris": kept_tris,
        "tri_vols": kept_vols,
        "volumes": vol_list,
        "center": [round(0.5 * (min(xs) + max(xs)), 4), round(0.5 * (min(ys) + max(ys)), 4), round(0.5 * (min(zs) + max(zs)), 4)],
        "diag": round(math.sqrt((max(xs) - min(xs)) ** 2 + (max(ys) - min(ys)) ** 2 + (max(zs) - min(zs)) ** 2), 4),
        "zmin": round(min(zs), 4),
        "zmax": round(max(zs), 4),
        "verify": {
            "passed": rep.passed,
            "watertight": rep.watertight,
            "volumes": rep.total_volumes,
            "surfaces": rep.total_surfaces,
            "triangles": rep.total_triangles,
            "open_edges": rep.total_open_edges,
            "ray_leaks": rep.total_ray_leaks,
            "overlaps": rep.total_faceted_overlaps,
        },
        "cli_log": cli_log,
    }
    (out_models / f"{name}.json").write_text(json.dumps(model_payload), encoding="utf-8")

    subtitle = f"{rep.total_volumes} vols | {rep.total_surfaces} surfs | {rep.total_triangles} tris | Watertight: {'PASS' if rep.watertight else 'FAIL'} | Open edges: {rep.total_open_edges}"
    render_mesh_png(out_images / f"{name}_edges.png", nodes, kept_tris, kept_vols, vol_list, title + " (Shaded + Edges)", subtitle, mode="edges", yaw_deg=yaw, pitch_deg=pitch)
    render_mesh_png(out_images / f"{name}_xray.png", nodes, kept_tris, kept_vols, vol_list, title + " (X-Ray)", subtitle, mode="xray", yaw_deg=yaw, pitch_deg=pitch)
    print(f"Generated live asset set for {name}: {rep.total_volumes} vols, {rep.total_triangles} tris, watertight={rep.watertight}")


def main() -> int:
    out_models = ROOT / "docs" / "_static" / "models"
    out_images = ROOT / "docs" / "_static" / "images"
    out_gen = ROOT / "docs" / "_generated"
    out_models.mkdir(parents=True, exist_ok=True)
    out_images.mkdir(parents=True, exist_ok=True)
    out_gen.mkdir(parents=True, exist_ok=True)

    write_architecture_svgs(out_images)
    cli_bin = find_cli_bin()

    with tempfile.TemporaryDirectory(prefix="meshx_docgen_") as td:
        tmp = Path(td)

        # 1. Tokamak 90-degree D-shaped radial build sector
        tok_parts = []
        tok_layers = [
            ("plasma", "vacuum", 0.0, 32.0),
            ("first_wall_armor", "tungsten", 35.0, 37.5),
            ("blanket_breeder", "Li4SiO4", 38.0, 58.0),
            ("vacuum_vessel", "EUROFER97", 60.0, 68.0),
        ]
        for idx, (lname, mat, ai, ao) in enumerate(tok_layers):
            p_off = tmp / f"tok_{idx}_{lname}.off"
            write_tokamak_layer_off(p_off, r0=95.0, a_inner=ai, a_outer=ao, kappa=1.75, delta=0.45, phi0_deg=0.0, phi1_deg=110.0)
            tok_parts.append((p_off, lname, mat))
        run_case("tokamak_sector", tok_parts, out_models, out_images, out_gen, "MeshX: D-Shape Tokamak Sector", yaw=22.0, pitch=20.0, cli_bin=cli_bin)

        # 2. Concentric Fusion Blanket Cylinders
        cyl_parts = []
        for idx, (lname, mat, ri, ro, zh) in enumerate([
            ("plasma_core", "vacuum", 0.0, 14.0, 38.0),
            ("tungsten_liner", "tungsten", 15.0, 17.0, 40.0),
            ("breeder_zone", "Li4SiO4", 17.0, 34.0, 42.0),
            ("outer_shield", "EUROFER97", 34.0, 44.0, 44.0),
        ]):
            p_off = tmp / f"cyl_{idx}_{lname}.off"
            if ri == 0.0:
                write_off_prism_ring_sector(p_off, 0.5, ro, zh, 0.0, 250.0, n_seg=28)
            else:
                write_off_prism_ring_sector(p_off, ri, ro, zh, 0.0, 250.0, n_seg=28)
            cyl_parts.append((p_off, lname, mat))
        run_case("blanket_cylinders", cyl_parts, out_models, out_images, out_gen, "MeshX: Concentric Blanket Cutaway", yaw=52.0, pitch=28.0, cli_bin=cli_bin)

        # 3. Fuel Pin Array + Moderator Block (Lattice benchmark style)
        lat_parts = []
        for idx, (cx, cy, mat, name) in enumerate([
            (-12.0, -12.0, "UO2", "fuel_pin_1"),
            (12.0, -12.0, "UO2", "fuel_pin_2"),
            (-12.0, 12.0, "UO2", "fuel_pin_3"),
            (12.0, 12.0, "UO2", "fuel_pin_4"),
            (0.0, 0.0, "water", "moderator_box"),
        ]):
            p_off = tmp / f"lat_{idx}_{name}.off"
            if mat == "UO2":
                write_off_box(p_off, cx, cy, 0.0, 10.0, 10.0, 36.0)
            else:
                write_off_box(p_off, 0.0, 0.0, 0.0, 44.0, 44.0, 30.0)
            lat_parts.append((p_off, name, mat))
        # Non-overlapping: make 2x2 fuel pins sit above/beside or nested separate cladding!
        # Let's make 4 distinct fuel pins + bottom support plate so there is zero overlap!
        lat_parts_clean = []
        for idx, (cx, cy, name) in enumerate([(-11.0, -11.0, "fuel_pin_1"), (11.0, -11.0, "fuel_pin_2"), (-11.0, 11.0, "fuel_pin_3"), (11.0, 11.0, "fuel_pin_4")]):
            p_off = tmp / f"pin_{idx}.off"
            write_off_box(p_off, cx, cy, 4.0, 12.0, 12.0, 32.0)
            lat_parts_clean.append((p_off, name, "UO2"))
        p_plate = tmp / "support_plate.off"
        write_off_box(p_plate, 0.0, 0.0, -15.0, 42.0, 42.0, 6.0)
        lat_parts_clean.append((p_plate, "support_plate", "steel"))
        run_case("pin_lattice", lat_parts_clean, out_models, out_images, out_gen, "MeshX: Fuel Pin Assembly", add_graveyard=True, yaw=40.0, pitch=25.0, cli_bin=cli_bin)

    # Clean temporary .h5m/.vtk binaries from docs/_generated so repo stays lightweight (keep JSON/TXT logs!)
    for ext in ("*.h5m", "*.vtk"):
        for f in out_gen.glob(ext):
            f.unlink()

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
