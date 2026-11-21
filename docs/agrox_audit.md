# AGroX Audit (`Step 0.8`)

Audited `/home/hridoy/Drive/AGroX` on Ubuntu 24.04 (existing build at `/home/hridoy/Drive/AGroX/build`).

## 1. Test Results
Ran all 8 tests covering geometry, imprint, CAD import, and DAGMC:

```bash
ctest --test-dir /home/hridoy/Drive/AGroX/build -R "geom|phase11|phase15|phase16|phase38|phase39|phase41|phase44" --output-on-failure
```

| Test | Result | Time |
| :--- | :--- | :--- |
| `test_geom` | PASS | 0.78 s |
| `test_phase11` | PASS | 0.18 s |
| `test_phase15` | PASS | 0.54 s |
| `test_phase16` | PASS | 0.11 s |
| `test_phase38` | PASS | 0.18 s |
| `test_phase39` | PASS | 0.11 s |
| `test_phase41` | PASS | 0.09 s |
| `test_phase44` | PASS | 0.26 s |

**Summary**: 8/8 passed (2.30 s total). Note: AGroX's DAGMC tests only round-trip through AGroX's own `dagmc_h5m_read.cpp`, not real MOAB/DAGMC.

## 2. Module Line Counts (Candidates to Port / Reference)

| Group | Files | Total Lines | Reuse Verdict |
| :--- | :--- | ---: | :--- |
| DAGMC I/O (`src/io/dagmc_*`) | 6 files (`122–455` lines each) | 1,633 | **Reference & harden** (fix H5M schema bugs in Phase 1) |
| CAD I/O (`src/io/cad_*`) | 7 files (`65–489` lines each) | 1,202 | **Port OCCT STEP/IGES & faceted** (`cad_step_occt.cpp` is 72 lines, very clean) |
| OCCT Geom (`imprint_occt`, `occt_*`, `healer`) | 6 files (`86–497` lines each) | 1,898 | **Port & simplify** (drop dual `GeometryDatabase`, add `BRepTools_History`) |
| Render (`src/render/*`, `include/agrox/render/*`) | 13 files (`18–497` lines each) | 2,931 | **Port in Phase 11** (decouple `cmd`/`mesh`, rewrite GL on Qt6) |

## 3. Concrete Findings & Risks Confirmed

### A. `dagmc_h5m_write.cpp` (371 lines) — Probable MOAB/DAGMC Incompatibilities
1. **Tolerance tag**: writes `FACETING_TOLERANCE` with `default`/`global` as 1D datasets instead of scalar attributes; MOAB/DAGMC expects `FACETING_TOL` (and `GEOMETRY_RESABS`).
2. **Group-to-volume parent links**: lines 251–254 add material groups into `set_parents` of volumes. In MOAB/DAGMC, groups *contain* volumes via `contents`, not parent/child topology links — this may break `get_parent_meshsets`.
3. **Missing Curve (dim 1) and Vertex (dim 0) sets**: only Surface (dim 2), Volume (dim 3), and Group (dim 4) sets are written.
4. **Missing `default` attribute on `GEOM_SENSE_2`**: should be checked against reference MOAB files in Phase 1.2.
5. **Fixed 32-byte `NAME` tag**: names longer than 31 bytes are silently truncated.

### B. `dagmc_watertight.cpp` (455 lines) — Reusable Fallback & Audit Logic
- `VertexWelder`, `count_volume_open_edges`, `seal_volume_tjunctions`, and `orient_model_watertight` are concise and clean.
- Worth porting (in simplified form) as our **geometric fallback** (Step 6.3) and **watertight audit** (Step 8.1), while keeping **shared-edge tessellation** (ADR-2) as our primary path.

### C. `imprint_occt.cpp` (497 lines) — History Gap
- Uses `BOPAlgo_Builder` with `SetFuzzyValue`, `SetRunParallel`, and `SetNonDestructive` (good).
- **Gap**: restores volume names only by index (`orig_names[i] -> new_vols[i]`), which breaks if a solid splits or reorders during fuse. `cad2dagmc` must use `BRepTools_History` (Step 2.1 / 4.2).
- Also tightly coupled to AGroX's dual `GeometryDatabase`; writing `cad2dagmc_geom` directly on `TopoDS_Shape` will be much simpler and shorter.

## 4. Conclusion
AGroX's code compiles and passes its own tests, and its `dagmc_watertight.cpp`, `cad_step_occt.cpp`, and `render/` modules are valuable references. However, `dagmc_h5m_write.cpp` has concrete MOAB/DAGMC schema issues that **confirm Phase 1 (De-risk Spike against real MOAB/DAGMC/OpenMC)** is essential before building the rest of `cad2dagmc`.
