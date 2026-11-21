# cad2dagmc User Guide

`cad2dagmc` turns CAD assemblies (STEP, IGES, BREP, STL, OBJ, PLY, OFF) into **watertight DAGMC `.h5m` models** for OpenMC, DAG-MCNP, FLUKA, and Geant4 — with zero conda or MOAB runtime dependency.

## 1. CLI Quick Start

```bash
# Inspect a CAD or faceted file
cad2dagmc inspect model.step

# Convert STEP -> watertight DAGMC .h5m with materials, graveyard, VTK & JSON report
cad2dagmc convert model.step model.h5m \
  --material "breeder*=Li4SiO4" \
  --material "shield*=EUROFER97" \
  --deflection 1e-3 \
  --overlaps priority \
  --graveyard \
  --vtk model.vtk \
  --report report.json

# Run a declarative recipe file
cad2dagmc run recipe.yaml

# Verify an existing .h5m file (watertight + BVH ray-parity + overlaps)
cad2dagmc verify model.h5m --rays 10000 --json verify.json

# Retag materials in an existing .h5m without refaceting
cad2dagmc retag model.h5m -o model_v2.h5m --rename fuel=MOX --vol 2=water
```

## 2. Python API

```python
import cad2dagmc

p = cad2dagmc.Project(units="cm")
p.import_cad("blanket.step")
p.heal(tolerance=1e-6)
p.imprint(fuzzy=0.0, overlaps="error")  # error | ignore | priority | split

p.assign_from_cad_names()
p.assign_material_by_glob("breeder*", "Li4SiO4")
p.assign_material([2], "EUROFER97")
p.assign_bc_by_plane((0, 0, 0), (1, 0, 0), kind="Reflecting")
p.add_graveyard(margin_fraction=0.20, thickness=5.0)

p.facet(deflection=1e-3, angular_deg=15.0)
report = p.verify(ray_samples=10_000)
assert report.watertight and report.passed

nodes, tris = p.triangles()  # NumPy (N,3) float64, (M,3) uint32
p.export_dagmc("blanket.h5m", vtk_path="blanket.vtk", report_json_path="report.json")
```

## 3. Declarative Recipe (`recipe.yaml`)

```yaml
units: cm
input: blanket.step
heal: true
heal_tolerance: 1e-6
imprint: true
fuzzy: auto
overlaps: priority
material: breeder*=Li4SiO4
material: shield*=EUROFER97
graveyard: true
graveyard_margin: 0.20
graveyard_thickness: 5.0
deflection: 1e-3
angular_deg: 15.0
ray_samples: 10000
output: blanket.h5m
output_vtk: blanket.vtk
output_report: report.json
```

## 4. Desktop GUI (`cad2dagmc-gui`)

Launch the production engineering desktop workspace:

```bash
cad2dagmc-gui [optional_model.step|.h5m|.vtk|.stl]
```

### Workspace Layout & Golden Path
1. **Top Engineering Toolbar (44 px)**: `Import CAD / Mesh (Ctrl+I)`, `Open Project (Ctrl+O)`, `Save Project (Ctrl+S)`, primary `Run All (F5)`, `Verify (F7)`, `Export .h5m (Ctrl+E)`, `Fit View (F)`, `Pick: Volume (V) | Surface (S) | Measure (M)`, and `Light / Dark Theme Toggle`.
2. **Left Explorer Dock (`Ctrl+B`, Search `Ctrl+F`)**:
   - **Volumes Tab**: Virtualized 2-level tree (`Volume -> Surfaces`) with visibility checkboxes, material color swatches, inline material/BC combo editing, and quick filter pills (`All | Unassigned | Issues | Hidden`).
   - **Materials & BCs Tab**: Material registry with custom color picker (`double-click`), live 27-char DAGMC tag validation, `Auto-Assign Rules...` preview/conflict dialog, and Plane Boundary Condition assignment (`X/Y/Z = const` or `From Selected Surface`).
3. **Central 3D OpenGL 3.3 Viewport**:
   - **Top Floating HUD**: `Edges | Shaded | Wire | X-Ray` display modes, `Color: Volume | Material | Status | BC | CAD`, interactive section/clipping plane with 3D gizmo, real-world `cm` coordinate readout, `Flip`, `Grid (G)`, and `Ortho (5)`.
   - **Left Viewport Toolbar**: Quick pick modes (`V`, `S`, `M`), standard views (`Fit`, `Iso`, `Front`, `Right`, `Top`), and `Save PNG Screenshot`.
   - **Navigation & Picking**: Cursor-centered scroll zoom, `Shift`+drag box selection, 60 Hz BVH hover tooltip, clickable 3D View Cube v2 (faces, corners, `Home / Iso`), and bottom-left XYZ triad + `cm` scale bar.
4. **Right Pipeline & Inspector Dock**:
   - **7-Step Pipeline Stepper**: `1. Import` -> `2. Heal` -> `3. Imprint & Merge` -> `4. Materials, BCs & Graveyard` -> `5. Faceting & Mesh Size` (`Medium | Coarse | Fine | Custom` + removable local override chips) -> `6. Verify` -> `7. Export` with live status badges (`Blocked`, `Ready`, `Preview`, `Running`, `Done`, `Warning`, `Failed`, `Stale`), timings, and `Run From Here`.
   - **Context Inspector**: Automatically switches between *Project Summary*, *Single Volume*, *Multi-Volume*, and *Surface* views.
5. **Bottom Console & Diagnostics Dock (`F12`)**:
   - Collapsed by default; auto-opens on verification or error. Includes `Console` (`cad2dagmc>` REPL with `Tab` completion, `Replay:` history, `Copy/Save Log`), `Problems` (severity filter + one-click `Quick Fix` buttons), `Script`, and `Report` (executive KPI tiles + per-volume status table + JSON/HTML/TXT export).

### Keyboard Shortcuts
| Shortcut | Action |
| :--- | :--- |
| `Ctrl+I` / `Ctrl+O` / `Ctrl+S` | Import CAD/Mesh / Open Project / Save Project |
| `Ctrl+E` | Export DAGMC `.h5m` (with Preflight Checklist) |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo metadata changes |
| `Ctrl+A` / `Esc` | Select All Volumes / Clear Selection |
| `Ctrl+B` / `Ctrl+F` / `F12` | Toggle Explorer / Focus Explorer Search / Toggle Console |
| `F5` / `F7` | Run All Pipeline / Verify Watertightness |
| `V` / `S` / `M` | Pick Volume / Pick Surface / 3D Measure Tool |
| `F` / `1` / `3` / `7` / `5` | Fit View / Front (`+X`) / Right (`+Y`) / Top (`+Z`) / Ortho |
| `W` / `X` / `G` | Wireframe / X-Ray / Ground Grid |
| `H` / `Shift+H` / `I` | Hide Selected / Show All / Isolate Selected |

### Configuration & Settings
- User preferences (theme, window geometry, dock state, recent files) are stored via `QSettings("cad2dagmc", "cad2dagmc-gui")` (`~/.config/cad2dagmc/cad2dagmc-gui.conf` on Linux).
- Saved project folders (`.cad2dagmc`) store B-Rep/faceted geometry alongside a `gui_state.ini` sidecar preserving pipeline settings and hidden volumes.
