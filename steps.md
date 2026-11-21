# cad2dagmc Implementation Plan (`steps.md`)

**cad2dagmc** is a focused tool that turns CAD geometry into **watertight DAGMC `.h5m` models** for Monte Carlo particle transport (OpenMC, MCNP via DAG-MCNP, FLUKA, Geant4, etc.).

- **Core**: C++20 (`src/`)
- **User API**: Python (`import cad2dagmc`, nanobind)
- **Interfaces**: Python API, CLI, and a desktop GUI
- **Pipeline**: read CAD -> heal -> imprint & merge -> assign material tags -> facet -> seal & verify -> write `.h5m`

This plan was written after reading the sibling **AGroX** repository (`/home/hridoy/Drive/AGroX`): its docs, `CMakeLists.txt`, DAGMC pipeline (`docs/dagmc.rst`, `src/io/dagmc_*`), geometry/imprint headers, render headers, GUI entry point, CI, and its own `steps.md` / `new_steps.md`. Section 2 lists what is reusable and what is not.

> **Honesty note.** I could only read files; I did not compile or run AGroX. Reuse judgments below come from headers, docs and the top of `desktop_app.cpp`, not from running the code. AGroX status markers are self-reported. Phase 0 and Phase 1 exist to verify these claims before cad2dagmc is built on top of them.

---

## 0. How to Read This File

### Status legend
| Mark | Meaning |
| :--- | :--- |
| `[x]` | Done to spec (meets the Definition of Done below). |
| `[~]` | Prototype: works on simple cases, known gaps noted. |
| `[ ]` | Not started. |

### Coding Philosophy: Always Keep It Simple
"Simple" means **simple coding style, never simple/dumbed-down algorithms**. The geometry, topology, and verification algorithms should be rigorous and robust, while the code itself stays easy to read and understand:
- **Plain, direct C++20 and Python**: prefer simple data structs and free functions over deep class hierarchies, abstract factories, or heavy template metaprogramming.
- **Flat control flow**: short, focused functions with early returns and minimal nesting.
- **Avoid premature abstraction**: only introduce a polymorphic interface when there are genuinely multiple interchangeable implementations in active use.
- **Readable over clever**: clear names, explicit types where `auto` obscures meaning, and brief comments explaining *why* (especially for geometry/topology invariants), not *what*.

### Definition of Done (applies to every step)
1. **General, not special-cased**: no logic keyed off entity names, file names or hard-coded bounding boxes.
2. **Tests**: unit test + at least one degenerate/robustness test + at least one golden-model test. Steps that touch faceting or the writer also pass a **real DAGMC load test** (when DAGMC is installed in CI).
3. **Exposed**: reachable from the C++ facade, Python and CLI; and from the GUI when user-facing (once those frontends exist, starting in Phases 9/10/11).
4. **Docs**: page or docstring updated.
5. **Hygiene**: every `.cpp`/`.hpp` <= 500 lines, SPDX header present, sanitizer builds clean, `tools/check_repo_hygiene.py` passes, and code follows the "always keep it simple" style.
6. **Explicit units and tolerances**: no hidden defaults inside algorithms; every operation taking > 1 s accepts a progress sink and cancel token.
7. **Performance**: compute-heavy steps record a baseline in `benchmarks/`.

### Effort tags
`S` = days, `M` = 1-2 weeks, `L` = several weeks, `XL` = a month or more (single developer + LLM agents). These are rough and should be re-baselined after Phase 1.

---

## 1. Scope

### In scope
- Import CAD from many formats (tiered, see Phase 3), preserve names/colors/units.
- Heal and validate geometry; detect and resolve overlaps, gaps and near-miss interfaces.
- **Imprint and merge** multi-volume assemblies so touching volumes share identical faces.
- **Material tags** (`mat:<name>`), graveyard, implicit complement, surface boundary-condition groups, extra tags.
- **Faceting** with user-controlled tolerances; **watertight by construction**; orientation and sense tags.
- **Verification**: watertight, orientation, topology, overlap, ray-parity leak test, faceting accuracy; optional external DAGMC/OpenMC checks.
- Read and retag existing `.h5m` files.
- Python API, CLI (headless batch), and a GUI for the whole workflow.

### Explicitly out of scope
- Volumetric meshing (tet/hex), Sculpt, boundary layers, mesh quality/smoothing.
- Cubit Command Language, APREPRO, journals.
- FEA/CFD solver exports (Exodus, Abaqus, Fluent, ...).
- General CAD modeling (create primitives, webcut, fillets). Only repair and preparation operations that DAGMC workflows need.

### Realistic meaning of "any CAD file type"
No tool reads every proprietary format natively. cad2dagmc supports tiers (details in Phase 3):

| Tier | Formats | How |
| :--- | :--- | :--- |
| 1 | STEP (AP203/214/242), IGES, OCCT BREP | Native via OpenCASCADE XCAF |
| 2 | STL, OBJ, PLY, OFF (faceted) | Native parsers; single or pre-conformal volumes |
| 3 | ACIS SAT, FreeCAD `.FCStd`, Gmsh `.geo/.xao`, Parasolid, CATIA, NX, SolidWorks, Inventor, Creo, ... | **Importer-plugin / external-converter hook** that produces STEP/BREP. Proprietary formats need a converter the user already has or licenses. |
| 4 | Python objects (CadQuery, build123d) | In-memory BREP hand-off |
| 5 (backlog) | Existing meshes (Exodus, Gmsh `.msh`, VTK) | Mesh-skin path ported from AGroX |

---

## 2. What AGroX Gives Us (and What It Does Not)

### 2.1 Relevant things that already exist in AGroX
| Capability | AGroX location | Notes |
| :--- | :--- | :--- |
| Watertight DAGMC pipeline (imprint -> weld -> T-junction seal -> orient -> audit -> write) | `docs/dagmc.rst`, `src/io/dagmc_watertight.{cpp,hpp}`, `dagmc_sizing.cpp`, `dagmc_mesh_extract.cpp`, `dagmc_h5m_write.cpp`, `dagmc_h5m_read.cpp`, `include/agrox/io/solver_io_formats2.hpp` (`DagmcExportOptions`, `DagmcExportStats`) | Zero-MOAB design: direct HDF5 `/tstt` writer/reader. Most valuable asset. |
| OCCT imprint / general fuse | `src/geom/imprint_occt.cpp`, `occt_bridge.cpp`, `occt_booleans.cpp`, `include/agrox/geom/imprint_occt.hpp` | `imprint_occt_database`, `imprint_occt_volumes`, `retessellate_occt_database`. |
| Imprint/merge fallback (analytic + BVH) | `src/geom/imprint_merge.cpp`, `imprint_contact.cpp` | Needed only when no OCCT shape exists. cad2dagmc makes OCCT mandatory. |
| CAD import | `src/io/cad_step_occt.cpp`, `cad_iges_occt.cpp`, `xcaf_occt_helper.hpp`, `cad_facet.cpp`, `cad_sat.cpp`, `include/agrox/io/cad_io.hpp` (`CadImportOptions` incl. `unit_scale`) | XCAF preserves names/colors per `new_steps.md` Phase 38.2. |
| Healing | `src/geom/healer.cpp` | ShapeFix-based. |
| Core utilities | `include/agrox/core/{entity_id,containers,math,result,logger,progress,bvh,predicates}.hpp` | Small, generic. |
| Render scene layer | `include/agrox/render/viewport_scene.hpp` (`ViewportController`, `SceneBuffers`, picking, box-select, clipping plane, quality heat-map), `camera`, `mesh_skin`, `viewport_picking`, `selection_ext` | Toolkit-independent concepts. |
| UX concepts | `new_steps.md` Phases 35-37: model tree with search and state badges, properties table, hover pre-highlight, box select, right-click menus, Power Tools diagnose lists, ITEM guided wizard | Excellent spec for the cad2dagmc GUI. |
| Repo hygiene + CI | `tools/check_repo_hygiene.py`, `tools/release_gate.py`, `.github/workflows/ci.yml`, `AGENT.md` | Adapt as-is. |

### 2.2 Concerns found while reading (each is addressed by a step)
1. **GUI is GTK3 loaded via `dlopen` with hand-declared function pointers plus Cairo/GtkGLArea** (`src/gui/desktop_app.cpp`, ~79 KB single file). AGroX's own audit (`steps.md` finding G7) flagged this and planned Qt6, but `new_steps.md` shows it is still GTK3. -> cad2dagmc uses Qt6 (ADR-3, Phase 11).
2. **Geometry model is dual**: analytic/facet tables plus a type-erased `std::shared_ptr<const void> occt_shape` (`geom/topology.hpp`). Awkward and unnecessary for a CAD->DAGMC tool. -> OCCT-first model (ADR-1, Phase 2).
3. **Watertightness is geometric** (global spatial-hash vertex weld + iterative T-junction splitting). It works, but it relies on tolerances and can fail silently on tight features. OCCT already discretizes every shared edge once; extracting triangles through that shared-edge discretization is watertight **by construction**. -> topological primary path, weld/seal kept as fallback (Phase 6).
4. **The hand-written H5M writer is unverified against real MOAB/DAGMC.** I could not tell from the docs whether it has been loaded by DAGMC. One concrete suspicion: the docs name the tolerance tag `FACETING_TOLERANCE`; from memory DAGMC reads `FACETING_TOL` (and `GEOMETRY_RESABS`). Curves and vertices are not written. **This must be settled by a spike before anything is built on top** (Phase 1).
5. **Units**: CAD is usually mm, OpenMC works in cm. The DAGMC docs do not mention unit scaling in the export path (only `CadImportOptions::unit_scale` exists). -> explicit units model (Phase 2.2).
6. **Name length**: AGroX writes `NAME` tags as fixed 32-byte strings. Long material names could be truncated or rejected. -> validate in Phase 1/5.
7. **Render depends on the command layer**: `viewport_scene.hpp` includes `agrox/cmd/dispatcher.hpp` (for `register_viewport_commands`), and `gl_renderer` loads `libGL` via `dlopen`. Both must be cut when porting (Phase 11.2).
8. **Build system**: `CMakeLists.txt` hard-codes `/usr/include/opencascade` and a long `TK*` link list instead of `find_package(OpenCASCADE CONFIG)`. -> fix in Phase 0.3.
9. **Python**: AGroX's ADR-4 says nanobind, but the repo uses a ctypes bridge plus an 8-function CPython extension. -> cad2dagmc starts with nanobind (Phase 10).
10. **Sheer size**: AGroX has ~40 test phases, meshing, Sculpt, CCL, parity dashboard. cad2dagmc ports roughly 10% of it.

### 2.3 Reuse map
| AGroX module | Action | Reason |
| :--- | :--- | :--- |
| `core/*` (ids, containers, math, result, logger, progress, bvh, predicates) | **Copy** (rename namespace/macros) | Generic and small |
| `geom/occt_bridge`, `imprint_occt`, `occt_booleans`, `healer` | **Port & simplify** | Core of import/imprint |
| `geom/topology`, `eval`, `facet_kernel`, `kernel`, `eval_nurbs`, `imprint_merge`, `imprint_contact`, `virtual_geom`, `webcut_*`, `defeature_*`, primitives, transforms | **Drop** | Replaced by the OCCT-first model |
| `io/cad_step_occt`, `cad_iges_occt`, `xcaf_occt_helper`, `cad_facet` | **Port** | Import tiers 1-2 |
| `io/cad_sat` | **Evaluate** | Custom parser; fidelity unknown (tier 3) |
| `io/dagmc_watertight`, `dagmc_sizing`, `dagmc_h5m_write`, `dagmc_h5m_read`, `dagmc_mesh_extract` | **Port & harden** | Validate against MOAB in Phase 1 |
| `mesh/*`, `sculpt/*`, `cmd/*`, `python/cubit_api*`, `tests/test_phase*`, `tools/parity`, `docs/parity`, solver I/O, session | **Drop** | Not needed |
| `render/{camera,mesh_skin,viewport_scene,viewport_picking,selection_ext}` | **Port** (decouple from `cmd`, `mesh`) | Scene buffers, picking, clipping |
| `render/gl_renderer` | **Rewrite** on Qt GL functions | `dlopen` loader not needed with Qt |
| `gui/*` (GTK) | **Rewrite in Qt6**; use the UX as spec | See ADR-3 |
| `tools/check_repo_hygiene.py`, `release_gate.py`, `ci.yml`, `AGENT.md` | **Adapt** | Culture and gates the user already uses |

---

## 3. Architecture Decisions (ADR-*)

Items marked **confirm** are my recommendations, not settled facts.

| ADR | Decision | Rationale |
| :--- | :--- | :--- |
| ADR-1 | **OpenCASCADE is mandatory and first-class.** Model = `TopoDS_Shape` + persistent-ID tables built from `TopTools_IndexedMapOfShape`. Drop AGroX's analytic/NURBS tables. | CAD->DAGMC needs exactly what OCCT gives (STEP/IGES, general fuse, shared edges, tessellation). Removes a large amount of code. |
| ADR-2 | **Watertight by construction (shared-edge tessellation) is the primary path.** Geometric weld + T-junction seal is the fallback and the faceted-input path. | Removes tolerance sensitivity from the common case. |
| ADR-3 | **GUI = Qt6 Widgets + `QOpenGLWidget`.** **confirm** (alternative: keep GTK3). | Qt gives docking, models/views, HiDPI, QTest. AGroX planned it but never finished. Qt is LGPL; link dynamically. |
| ADR-4 | **Python via nanobind**, built with scikit-build-core; **conda-forge is the primary distribution**. | The nuclear-Monte-Carlo ecosystem (OpenMC, DAGMC, MOAB, cad_to_dagmc) is conda-centric; OCCT is on conda-forge; bundling OCCT in PyPI wheels is heavy. |
| ADR-5 | **H5M writer strategy: native HDF5 writer as default, validated in CI against MOAB; optional MOAB-backed writer behind `CAD2DAGMC_WITH_MOAB`.** Final choice made by the Phase 1 spike. | Keeps zero-dependency installs while having a reference oracle. |
| ADR-6 | **Units**: scale to a single working unit **at import** (default **cm**, OpenMC convention). All tolerances are in working units. Source unit and scale are recorded in the report. **confirm** | One unit system avoids tolerance ambiguity. |
| ADR-7 | **One facade (`cad2dagmc::Project`) is the only API** called by Python, CLI and GUI. OCCT handles never cross it. | Single source of truth; GUI = Python = CLI behavior. |
| ADR-8 | **A declarative `Recipe` (YAML/JSON) replaces any scripting language.** GUI can export a recipe or an equivalent Python script. | Reproducible, diffable, CI-friendly. No custom command language. |
| ADR-9 | **License: BSD-3-Clause** (same as AGroX). **confirm** | Compatible with LGPL OCCT/Qt via dynamic linking; check MOAB/DAGMC licenses before linking them. |
| ADR-10 | **Project, CLI, and Python import name: `cad2dagmc`.** | Clear, self-explanatory name. Verify availability on PyPI and conda-forge before first release, and keep documentation clearly distinguished from the existing `cad_to_dagmc` package. |
| ADR-11 | **Engineering & style rules ("always keep it simple")**: simple, readable coding style (plain structs + free functions, flat control flow, no unnecessary OOP/template indirection); flat file structure, files <= 500 lines, SPDX headers, `Result<T>` instead of exceptions across modules, no mutable globals, one-way library DAG. | Easy to read, debug, and maintain without compromising algorithmic rigor. |

---

## 4. Architecture

### 4.1 Library layering (enforced one-way DAG)
```text
cad2dagmc_core      IDs, math, Result<T>, Logger, Progress/CancelToken, BVH, units
  `- cad2dagmc_geom     OCCT-first Model, import, heal, imprint/merge, queries, overlap/gap
       `- cad2dagmc_facet    tessellation, shared-edge extraction, weld/seal fallback, sizing, orientation
            `- cad2dagmc   DagmcModel, materials/BCs/graveyard, H5M writer/reader, retag
                 `- cad2dagmc_verify  audits, ray-parity, accuracy checks, reports
                      `- cad2dagmc_api   Project facade, Pipeline/Recipe, JSON
                           |- cad2dagmc_py    (nanobind module)
                           |- cad2dagmc_cli
                           `- cad2dagmc_gui   (Qt6)  <-- cad2dagmc_render (camera, scene buffers, picking, GL)
```
`cad2dagmc_render` depends on `cad2dagmc_geom` and `cad2dagmc_facet` only.

### 4.2 Directory layout
```text
cad2dagmc/
  steps.md  AGENT.md  README.md  LICENSE  CONTRIBUTING.md
  CMakeLists.txt  CMakePresets.json  environment.yml  pyproject.toml
  include/cad2dagmc/{core,geom,facet,dagmc,verify,api,render,gui}/
  src/{core,geom,facet,dagmc,verify,api,render,gui,python,cli}/
  python/cad2dagmc/            pure-Python layer, type stubs, helpers
  tests/{unit,golden,python,gui}/
  data/{models,recipes,materials}/
  benchmarks/  tools/  docs/
  packaging/{conda,deb,appimage,docker}/
  .github/workflows/
```

### 4.3 Data flow
```text
 CAD files (STEP/IGES/BREP/...)            STL/OBJ/PLY/OFF
        |                                        |
        v                                        v
  [Import + units scale]                 [Faceted import: weld, orient]
        |                                        |
        v                                        |
  [Heal + validate]                              |
        |                                        |
        v                                        |
  [Imprint & merge (general fuse)]               |
   overlap / gap / near-miss diagnostics         |
        |                                        |
        v                                        |
  [Materials, graveyard, BCs, tags]              |
        |                                        |
        v                                        v
  [Facet: shared-edge extraction]        [Weld + T-junction seal]
        |                                        |
        +-------------------+--------------------+
                            v
                  [Orientation + sense]
                            |
                            v
                  [Verify: watertight, topology, ray-parity, accuracy]
                            |
                            v
                  [Write .h5m (+ report.json, VTK, STL)]
```

### 4.4 Core data model (sketch)
```cpp
struct VolumeInfo  { VolumeId id; std::string name; MaterialId material; Rgb color;
                     double volume; BBox bbox; SourceRef source; };
struct SurfaceInfo { SurfaceId id; VolumeId fwd, rev; double area; SurfaceKind kind;
                     BBox bbox; std::optional<BoundaryKind> bc; };
struct Material    { MaterialId id; std::string name; Rgb color; std::string notes; };
struct FacetingSpec{ double deflection; double angular_deg; double min_edge, max_edge;
                     bool relative; std::map<VolumeId,Override> per_volume;
                     std::map<SurfaceId,Override> per_surface; };
struct Report      { /* counts, watertight, issues[] with ids+locations+severity, timings */ };
```
Persistent IDs survive heal/imprint through OCCT history (`Modified`, `Generated`, `IsDeleted`), so names and materials are never lost.

---

## 5. DAGMC Output Contract (to be confirmed in Phase 1)

Everything marked **verify** is from AGroX's docs or my memory and must be checked against the pinned MOAB/DAGMC/OpenMC versions and against reference files produced by an established tool (e.g. `cad_to_dagmc`).

| Item | AGroX writer today | Expected / to verify |
| :--- | :--- | :--- |
| Container | HDF5 `/tstt` (MOAB H5M layout), 64-bit handles | Must load in MOAB `load_file` and DAGMC `init_OBBTree` (**verify**) |
| Entity sets | Surface (dim 2), Volume (dim 3), Group (dim 4) | Also Curve (dim 1) and Vertex (dim 0) sets in files from Cubit-style tools; needed by some DAGMC tools (**verify**) |
| Hierarchy | Volume -> child Surfaces | Parent/child links for curves/vertices if written (**verify**) |
| Tags | `CATEGORY` (char[32]), `GEOM_DIMENSION` (int), `GLOBAL_ID` (int), `NAME` (char[32]), `GEOM_SENSE_2` (handle[2]) | Names/types/sizes (**verify**) |
| Tolerance tag | `FACETING_TOLERANCE` | Likely `FACETING_TOL`; also `GEOMETRY_RESABS` (**verify, probable bug**) |
| Sense | `[fwd_vol, rev_vol]`, 0 for exterior | Which side is "forward" (**verify by ray-fire**) |
| Materials | Group `mat:<name>` containing volume sets | Naming rules, 32-char limit, `Graveyard` naming, `<name>_comp`/implicit complement (**verify**) |
| Surface BCs | not written | `boundary:<kind>` groups (Reflecting/Vacuum/White/Periodic) (**verify** strings used by OpenMC) |
| Metadata suffixes | not written | UWUW-style `mat:name/rho:...` (**verify**) |
| Units | not recorded | cm for OpenMC; record scale factor (ADR-6) |
| Unknown HDF5 groups | n/a | MOAB reader must ignore a custom `/cad2dagmc` provenance group (**verify**) |

---

## 6. Milestones & Critical Path

| Milestone | Phases | Outcome |
| :--- | :--- | :--- |
| **M0 Proof** | 0, 1 | Cube-in-cube STEP -> `.h5m` loads in DAGMC and runs in OpenMC. Format contract written. Go/no-go on native writer. |
| **M1 Headless pipeline** | 2-9 | `cad2dagmc run recipe.yaml` produces verified, watertight `.h5m` from multi-volume STEP. |
| **M2 Python API** | 10 | `import cad2dagmc` with the full workflow; conda package. |
| **M3 GUI** | 11 | Whole workflow without a terminal. |
| **M4 1.0** | 12, 13 | Validation corpus, benchmarks, docs, packages, release gate. |

### Recommended first steps (Sprint 0)
1. 0.1 repo skeleton + license + `AGENT.md`
2. 0.3 CMake with `find_package(OpenCASCADE)`, HDF5, Catch2
3. 0.8 AGroX audit (verify what builds and passes before porting)
4. 1.1 reference toolchain in conda (MOAB, DAGMC, OpenMC, cad_to_dagmc, CadQuery)
5. 1.2 reference `.h5m` files and the format contract
6. 0.7 port `cad2dagmc_core`
7. 1.3 minimal vertical slice (cube-in-cube -> `.h5m`)
8. 1.4 structural diff against reference files
9. 1.5 OpenMC smoke test
10. 1.7 writer-strategy ADR
11. 0.5 CI skeleton (builds + DAGMC job)

---

# PHASES

---

## Phase 0: Foundations & AGroX Audit
**Goal**: Repo, build, CI and rules in place; AGroX claims verified. **Effort**: M

- [x] **Step 0.1**: Repository skeleton (`git init`, directory tree from 4.2, `README.md`, `LICENSE`, `CONTRIBUTING.md`, `.gitignore`).
- [x] **Step 0.2**: `AGENT.md` for cad2dagmc. Reuse AGroX rules (flat, <= 500 lines, SPDX, `Result<T>`, no globals, one-way DAG) plus cad2dagmc rules:
  - **always keep it simple**: plain structs + free functions, flat control flow, readable code (simple style, rigorous algorithms);
  - watertight by construction first, tolerances second;
  - units are explicit everywhere;
  - every long operation takes `ProgressSink` and `CancelToken`;
  - OCCT handles never cross the facade;
  - never branch on entity names.
- [x] **Step 0.3**: CMake skeleton. C++20; options `CAD2DAGMC_WITH_GUI`, `CAD2DAGMC_WITH_PYTHON`, `CAD2DAGMC_WITH_MOAB`, `CAD2DAGMC_BUILD_TESTS`; `find_package(OpenCASCADE CONFIG REQUIRED)` with imported targets (replace AGroX's hard-coded `/usr/include/opencascade` and `TK*` list); HDF5 required; Catch2; nlohmann_json; presets `dev/release/asan/tsan`.
- [x] **Step 0.4**: `environment.yml` (conda-forge): `occt`, `hdf5`, `nanobind`, `qt6-main`, `catch2`, `moab`, `dagmc`, `openmc`, `cadquery`, `cad_to_dagmc`, `pytest`, `numpy`. Pin versions in `docs/versions.md`.
- [x] **Step 0.5**: CI (`.github/workflows/ci.yml`): hygiene job; build matrix (GCC/Clang, Release, ASan+UBSan, TSan, headless without Qt); conda job running DAGMC/OpenMC checks. Adapt AGroX's `ci.yml`.
- [x] **Step 0.6**: Port `tools/check_repo_hygiene.py` (<= 500 lines, SPDX, layer DAG with cad2dagmc library names) and a `release_gate.py` stub.
- [x] **Step 0.7**: Port `cad2dagmc_core` from `agrox_core`: `entity_id`, `containers`, `math`, `result`, `logger`, `progress`, `bvh`, `predicates`. Rename namespace `agrox` -> `cad2dagmc`, macros `AGROX_` -> `CAD2DAGMC_`. Keep their tests.
- [x] **Step 0.8**: **AGroX audit**. In a scratch build, build the DAGMC-related AGroX code and run whichever tests touch DAGMC/imprint (search `tests/` for `dagmc`). Record pass/fail, line counts of modules to port, and anything that does not build, in `docs/agrox_audit.md`. This replaces my unverified assumptions with facts.
- [x] **Step 0.9**: ADR log in `docs/adr/` for ADR-1 through ADR-11, each marked confirmed/open.
- **Done when**: clean build on Ubuntu 22.04/24.04; CI green; audit report written.

---

## Phase 1: De-risk Spike (Does Our `.h5m` Really Work?)
**Goal**: Prove, before building on it, that a cad2dagmc-written file loads in real DAGMC and runs in OpenMC. **Effort**: M. **This phase gates everything after it.**

- [ ] **Step 1.1**: Reference toolchain in the conda env: MOAB, DAGMC (with `check_watertight`/overlap tools if available), pydagmc, OpenMC, cad_to_dagmc, CadQuery. Record versions.
- [ ] **Step 1.2**: Generate >= 5 **reference `.h5m` files** (cube-in-cube, sphere-in-box, concentric cylinders, torus, two touching blocks) with an established tool. Dump structure with `h5dump` and MOAB `mbsize -ll`. Write **`docs/dagmc_format.md`**: every tag (name, type, size, default), set hierarchy, parent/child links, sense tags, group names, tolerance tag names, handle conventions. This turns section 5 from "verify" into facts.
- [ ] **Step 1.3**: **Vertical slice**: STEP cube-in-cube -> OCCT general fuse -> `BRepMesh_IncrementalMesh` -> ported AGroX writer -> `.h5m`. Load with DAGMC (`load_file`, `init_OBBTree`), check volume/surface counts, `point_in_volume`, ray-fire from the center, and **which side is "forward"**.
- [ ] **Step 1.4**: `tools/h5m_diff.py`: structural diff of cad2dagmc output vs reference files (datasets, dtypes, tags, sets, parent/child). Output a list of incompatibilities (e.g. `FACETING_TOL` name, missing curve/vertex sets, name-length handling).
- [ ] **Step 1.5**: OpenMC smoke test: sphere-in-box through `DAGMCUniverse`; compare stochastic volume (or a geometry-only run) against the analytic volume; confirm zero lost particles over a ray sample.
- [ ] **Step 1.6**: **Prototype shared-edge extraction** on a fused torus + cylinder model (seam edges, degenerate edges, reversed faces): build the triangle set through `Poly_PolygonOnTriangulation` shared edge nodes and check half-edge closure with zero welding tolerance. Record whether it works as expected (ADR-2).
- [ ] **Step 1.7**: **Writer-strategy ADR (ADR-5)**: native only / MOAB only / native default + MOAB oracle. Decide, with evidence, and list required fixes to the native writer.
- **Done when**: `docs/spike_report.md` states go/no-go with data; the format contract exists; the cube-in-cube and sphere-in-box files pass DAGMC and OpenMC checks.

---

## Phase 2: OCCT-First Geometry Model (`cad2dagmc_geom`)
**Goal**: A single model type everything else builds on. **Effort**: M

- [ ] **Step 2.1**: `cad2dagmc::geom::Model`: owns a `TopoDS_Compound`; per-dimension `TopTools_IndexedMapOfShape`; 1-based persistent IDs; info tables (`VolumeInfo`, `SurfaceInfo`, `CurveInfo`, `VertexInfo`). Rebuild after every operation through `BRepTools_History` (`Modified`/`Generated`/`IsDeleted`) so names, colors and materials persist.
- [ ] **Step 2.2**: **Units**: detect source unit (STEP/IGES headers via XCAF), scale to the working unit at import (default cm), record `source_unit` and `scale` in the report (ADR-6). Tests: mm model imports at the expected size in cm.
- [ ] **Step 2.3**: **Tolerance framework**: `ToleranceContext{fuzzy, sewing, merge, deflection, angular_deg, seal}`; `auto_tolerances(model)` derived from the model diagonal with documented defaults; per-operation overrides; tests for 1e-6..1e6 scale models.
- [ ] **Step 2.4**: **Query services**: adjacency (volume<->surface<->curve<->vertex via `TopExp::MapShapesAndAncestors`), mass properties (`BRepGProp`), bounding boxes, point-in-volume (`BRepClass3d_SolidClassifier`), min distance (`BRepExtrema_DistShapeShape`), selection by name glob/regex, bbox, color.
- [ ] **Step 2.5**: **Project persistence** (`.cad2dagmc`): `project.json` (IDs, names, materials, settings, recipe) + `geometry.brep` (OCCT binary). Versioned schema.
- [ ] **Step 2.6**: **Progress/cancel/logging**: `ProgressSink`, `CancelToken`, bridge to OCCT `Message_ProgressRange` for long operations.
- **Done when**: STEP box/cylinder/sphere round-trips with identical topology counts; IDs stable across a no-op fuse; save/load identical.

---

## Phase 3: CAD Import (`cad2dagmc_geom`)
**Goal**: Read as many CAD formats as is realistically possible, with names/colors/units preserved. **Effort**: L

- [ ] **Step 3.1**: Format detection & dispatch: `probe_format(file)` (extension **and** magic bytes, not extension only) and `import_cad(file, opts) -> Result<ImportedModel>` dispatching directly to each format reader (keep it a simple table/switch, no heavy plugin registry).
- [ ] **Step 3.2**: **STEP** via `STEPCAFControl_Reader` (port `cad_step_occt.cpp`, `xcaf_occt_helper.hpp`): flatten assemblies with locations; product names -> volume names; colors; layers; units. Options: heal, sewing, shell->solid, separate bodies.
- [ ] **Step 3.3**: **IGES** via `IGESCAFControl_Reader`; surfaces-only models via `BRepBuilderAPI_Sewing` -> shells -> solids (`ShapeFix_Solid`).
- [ ] **Step 3.4**: **OCCT BREP** (`BRepTools`, `BinTools`).
- [ ] **Step 3.5**: **Faceted formats** (port `cad_facet.cpp`): STL (binary + ASCII), OBJ, PLY, OFF. Weld vertices, orient, detect closed shells, one volume per closed shell; optional feature-angle surface segmentation. Faceted inputs take the weld/seal path (Phase 6.3).
- [ ] **Step 3.6**: **ACIS SAT**: evaluate AGroX `cad_sat.cpp` coverage on real files; keep only if reliable, otherwise route via the converter hook (3.7).
- [ ] **Step 3.7**: **Importer-plugin / external-converter hook**: config maps an extension to a command template that produces STEP/BREP in a temp directory (timeout, sandboxed dir, logs). Shipped examples: FreeCAD headless for `.FCStd`, Gmsh for `.geo/.xao`, and a documented recipe for proprietary formats (user-supplied converter).
- [ ] **Step 3.8**: **Python hand-off**: `from_brep_string/bytes`, CadQuery and build123d adapters (in Phase 10).
- [ ] **Step 3.9**: **Healing & validation**: `ShapeAnalysis`, `ShapeFix_Shape/Wire/Face/Solid`, `BRepCheck_Analyzer`, optional `ShapeUpgrade_UnifySameDomain` (off by default; it changes face counts), negative-volume solid fix, duplicate-solid removal, free-face and open-shell detection. Output `HealReport` with entity IDs. Port `healer.cpp`.
- [ ] **Step 3.10**: CLI `cad2dagmc inspect <file>`: counts, bbox, units, names, colors, issues, per-volume volume/area.
- [ ] **Step 3.11**: Import corpus: >= 30 STEP/IGES files (own generated + public domain + deliberately broken) and fuzz tests on the faceted parsers.
- **Done when**: tier-1 formats import with names/colors/units; volume and area within 1e-6 relative of OCCT's own measure; broken files fail with actionable messages rather than crashing.

---

## Phase 4: Imprint & Merge (`cad2dagmc_geom`)
**Goal**: Touching volumes share identical faces; problems are detected and explained, not hidden. **Effort**: L

- [ ] **Step 4.1**: **General fuse pipeline** with `BOPAlgo_Builder`/`BRepAlgoAPI_BuilderAlgo`: `SetRunParallel`, `SetNonDestructive`, `SetFuzzyValue`, glue modes (`BOPAlgo_GlueFull` / `GlueShift` for touching shapes). Port from `imprint_occt.cpp`. Retry ladder: glue -> fuzzy 1e-7 -> 1e-6 -> ... each logged.
- [ ] **Step 4.2**: **History mapping** so IDs, names and materials survive the fuse, including one input volume splitting into several pieces.
- [ ] **Step 4.3**: **Overlap policy** (real fusion models often contain overlaps): `error` (default, report pairs), `ignore`, `priority` (earlier/higher-priority volume wins; cut the overlap from the others with `BRepAlgoAPI_Cut` before fuse), `split` (keep the common region as its own tagged volume).
- [ ] **Step 4.4**: **Merge verification**: every surface has 1 or 2 owning volumes; > 2 is a non-manifold error with IDs. Detect **near-miss interfaces** (facing faces within tolerance that did not merge) with measured distance; suggest a larger fuzzy value.
- [ ] **Step 4.5**: **Overlap & gap diagnostics** (before and independent of fuse): pair pruning with the BVH from `cad2dagmc_core`, `BRepAlgoAPI_Common` volume for candidate pairs, `BOPAlgo_CheckerSI` for self-intersection, facing-face minimum distance for gaps. Results are a typed list the GUI can highlight.
- [ ] **Step 4.6**: **Scale**: parallel BOP; progress hooks; for large assemblies (hundreds of solids) cluster spatially, fuse clusters, then merge (research item with a benchmark).
- [ ] **Step 4.7**: Tests: concentric spheres, touching cubes, cylinder-in-cube with shared curved face, embedded sphere, 1e-5 gap, 20% overlap, three-volume non-manifold edge, fusion-sector-like multi-layer model.
- **Done when**: golden models give exact shared-face counts; seeded overlaps/gaps are reported with correct volume IDs; IDs/materials stable through fuse.

---

## Phase 5: Materials, Tags & DAGMC Semantics (`cad2dagmc`)
**Goal**: Everything a Monte Carlo user needs besides geometry. **Effort**: M

- [ ] **Step 5.1**: `MaterialRegistry`: name validation per the format contract (prefix `mat:`, allowed characters, length limit, truncation policy decided in Phase 1), color, notes.
- [ ] **Step 5.2**: **Assignment strategies** with precedence and conflict detection: by volume ID list; name glob/regex; XCAF color; source file; layer; mapping file (CSV/JSON/YAML); interactive (GUI). Report unassigned volumes. Support void/vacuum and implicit-complement semantics.
- [ ] **Step 5.3**: **STEP-name rules**: honor names already written as `mat:<name>` in the CAD (models prepared upstream).
- [ ] **Step 5.4**: **Graveyard generator**: bbox expanded by scale or absolute margin; box or sphere; thickness; tagged per convention; detect an existing graveyard; never fused with contact.
- [ ] **Step 5.5**: **Implicit complement**: validate at most one; naming per convention (verified in Phase 1).
- [ ] **Step 5.6**: **Surface boundary conditions**: reflecting/vacuum/white/periodic (strings per Phase 1). Assign by surface ID, selection, or plane (point + normal, e.g. all surfaces on x=0). Validate (e.g. reflecting surface has a single owning volume).
- [ ] **Step 5.7**: **Extra tags & provenance**: user key/value tags on volumes/surfaces (e.g. temperature, density suffixes per UWUW convention if confirmed); provenance (cad2dagmc version, source file hashes, units, tolerances) in a separate `/cad2dagmc` HDF5 group that MOAB ignores (verified in Phase 1).
- [ ] **Step 5.8**: Tests: precedence/conflict matrix, graveyard on off-center models, plane-based BC selection, name-length edge cases.
- **Done when**: a materials file assigns every volume; the report lists exactly the unassigned ones; names pass DAGMC load.

---

## Phase 6: Faceting & Watertight Extraction (`cad2dagmc_facet`)
**Goal**: Triangles that are watertight by construction, correctly oriented, with measured accuracy. **Effort**: XL (the heart of the project)

- [ ] **Step 6.1**: **`FacetingSpec` and sizing** (port `dagmc_sizing.cpp`): chordal deflection, angular deflection, min/max edge, relative vs absolute, presets (coarse/medium/fine), per-volume/surface/curve overrides, "most restrictive wins" on shared surfaces, `auto` from model diagonal.
- [ ] **Step 6.2**: **Shared-edge tessellation (primary path, ADR-2)**. After imprint, run `BRepTools::Clean` then `BRepMesh_IncrementalMesh` (linear deflection, angular deflection, relative flag, parallel, min size). For each face take `Poly_Triangulation`, and map boundary nodes through each edge's `Poly_PolygonOnTriangulation` into a **global per-edge node list** (one list per `TopoDS_Edge`), so both neighboring faces use the same vertices. Vertex nodes are keyed by `TopoDS_Vertex`; interior nodes are per face. Handle:
  - opposite edge orientations between adjacent faces (detect and reverse index order);
  - node-count mismatch between adjacent `Poly_PolygonOnTriangulation`s (flag and fall back to local weld/seal);
  - seam edges (same edge twice in one face);
  - degenerate edges and poles (spheres, cones);
  - reversed face orientation (swap winding);
  - face locations/transformations (`TopLoc_Location`);
  - periodic surfaces.
- [ ] **Step 6.3**: **Geometric fallback** (port `VertexWelder`, `seal_volume_tjunctions`, up to N passes, perpendicular-distance snapping). Used for faceted inputs and as a repair net. Parameterize tolerances from `ToleranceContext`.
- [ ] **Step 6.4**: **Orientation & sense**: per-surface forward/reverse volume from topology (face orientation within each solid), cross-checked against per-volume signed volume (port `orient_model_watertight`); outward normals; shared surfaces get the two-volume sense pair; exterior surfaces get 0.
- [ ] **Step 6.5**: **Degenerate/sliver handling** without opening holes: weld coincident vertices, collapse zero-area triangles by edge collapse (not deletion), report min angle / aspect ratio / area statistics.
- [ ] **Step 6.6**: **Faceting accuracy audit**: sample triangle vertices/centroids, project to the CAD face (`BRepExtrema`/`GeomAPI_ProjectPointOnSurf`), report max and RMS deviation per surface and volume, and faceted-vs-CAD volume difference (a real bias source in neutronics). Warn above thresholds.
- [ ] **Step 6.7**: **Curves and vertices as DAGMC entities**: edge segments per curve and vertex sets, as required by the format contract.
- [ ] **Step 6.8**: **Parallelism and memory**: per-face extraction in parallel; streaming for large models; deterministic mode (stable ordering for reproducible files).
- [ ] **Step 6.9**: **Faceted-input path**: convert STL volumes into the same `DagmcModel`; non-conformal contacts are reported (mesh-based imprint is backlog).
- [ ] **Step 6.10**: Tests: sphere, torus, cone, cylinder seams; periodic surfaces; thin plates; three-volume junction; strong curvature mismatch between neighbors; tiny features vs coarse deflection.
- **Done when**: open-edge count is 0 on all golden models **with welding disabled** for the shared-edge path; accuracy report within the requested deflection; DAGMC loads every output.

---

## Phase 7: DAGMC `.h5m` Writer & Reader (`cad2dagmc`)
**Goal**: Files DAGMC, MOAB and OpenMC accept; inspect and retag existing files. **Effort**: L

- [ ] **Step 7.1**: **`DagmcModel`** (port): nodes, triangles, edges, entity sets, sense pairs, groups, tags. Decouples faceting from the file format.
- [ ] **Step 7.2**: **Native HDF5 writer** (`write_h5m(model, path, opts)` dispatching on `H5mBackend::Native | H5mBackend::Moab`, port and harden `dagmc_h5m_write.cpp`): fixes from the Phase 1 diff, correct dtypes, parent/child links, tag schema, `max_id`, 64-bit handles, deterministic ordering, streaming writes for large models.
- [ ] **Step 7.3**: **Optional MOAB writer** (`CAD2DAGMC_WITH_MOAB`): build a MOAB `Core` from `DagmcModel` using DAGMC/MOAB conventions and `write_file`. Used as the CI oracle and selectable by the user.
- [ ] **Step 7.4**: **Reader** (port `dagmc_h5m_read.cpp`): load existing DAGMC files for viewing/retagging; fall back to the MOAB reader when available for files from other tools.
- [ ] **Step 7.5**: **Retag tool**: change materials, BCs and names in an existing `.h5m` without refaceting (`cad2dagmc retag in.h5m --map mats.yaml -o out.h5m`).
- [ ] **Step 7.6**: **Companion outputs**: `report.json`, per-volume STL, VTK/VTU for ParaView (material and volume ID as cell data), optional `.cad2dagmc` project.
- [ ] **Step 7.7**: Round-trip tests: write -> our read (equality); write -> MOAB read; MOAB write -> our read; reference-file structural comparison in CI.
- **Done when**: `h5m_diff` against reference files is clean (or every difference is documented as benign); DAGMC and OpenMC load cad2dagmc files in CI.

---

## Phase 8: Verification & Reporting (`cad2dagmc_verify`)
**Goal**: Catch problems before the user wastes a transport run on a leaky model. **Effort**: M-L

- [ ] **Step 8.1**: **Watertight audit** (port `count_volume_open_edges`): per-volume and per-surface half-edge parity; non-manifold edges (> 2 incident triangles); coordinates of open edges for GUI highlighting.
- [ ] **Step 8.2**: **Orientation audit**: signed volume > 0 for every volume; consistent sense; outward normals.
- [ ] **Step 8.3**: **Topology audit**: surface <= 2 volumes; duplicate triangles; coincident-but-distinct vertices; unreferenced nodes; empty groups; volumes lacking material (except graveyard/void/implicit complement).
- [ ] **Step 8.4**: **Internal ray-parity test** (independent of DAGMC): BVH over triangles, N seeded random rays from interior points per volume, check crossing parity and volume transitions; flag leaks as a lost-particle proxy. Parallel and deterministic.
- [ ] **Step 8.5**: **Faceted overlap check**: sample points claimed by two volumes (cross-check of the CAD-level overlap result).
- [ ] **Step 8.6**: **External validators** (optional, when installed): DAGMC watertight/overlap tools, `pydagmc` load, OpenMC geometry check. `cad2dagmc verify --external`.
- [ ] **Step 8.7**: **`VerifyReport`**: summary, per-volume/surface rows, issue list (severity, IDs, location, suggested fix); versioned JSON schema; console table; HTML export; exit codes for CI.
- [ ] **Step 8.8**: **Opt-in auto-fix loop**: open edges -> re-facet affected surfaces with tighter tolerance / seal; near-miss gaps -> fuzzy re-imprint; capped iterations, fully logged.
- **Done when**: the corpus of deliberately broken models (12.1) is detected 100%, each with the correct entity IDs.

---

## Phase 9: Facade, Pipeline & CLI (`cad2dagmc_api`, `cad2dagmc_cli`)
**Goal**: One API behind Python, CLI and GUI. **Effort**: M

- [ ] **Step 9.1**: **`cad2dagmc::Project` facade**: Model + MaterialRegistry + settings + last results. Only this type is used by Python, CLI and GUI.
- [ ] **Step 9.2**: **`Pipeline`/`Recipe`**: ordered steps (import, heal, imprint, materials, graveyard, boundaries, facet, verify, export); YAML/JSON (de)serialization with schema validation; run with progress/cancel; resume from a step; hash-keyed caching of intermediates. Example in Appendix C.
- [ ] **Step 9.3**: **CLI**: `cad2dagmc run recipe.yaml`, `cad2dagmc convert in.step out.h5m [--material ...] [--deflection ...]`, `cad2dagmc inspect`, `cad2dagmc verify`, `cad2dagmc retag`, `cad2dagmc gui`. `--json`, log levels, exit codes, shell completion.
- [ ] **Step 9.4**: **Threading model**: worker pool; GUI-safe callbacks; deterministic mode.
- [ ] **Step 9.5**: **Error taxonomy**: stable error codes with entity IDs and a suggested next action.
- [ ] **Step 9.6**: **Config**: `~/.config/cad2dagmc/config.toml` (units, tolerance presets, external-validator paths, converter hooks).
- **Done when**: a recipe runs identically from CLI, Python and GUI; resume and cache are correct.

---

## Phase 10: Python API (`cad2dagmc_py`, `python/cad2dagmc`)
**Goal**: A clean user-facing API for scripting. **Effort**: M-L

- [ ] **Step 10.1**: **nanobind module** with classes `Project`/`Model`, `Volume`, `Surface`, `Material`, `FacetingSpec`, `Report`, `Pipeline`; exceptions mapped from error codes; GIL released in long operations; progress callbacks; Ctrl-C cancellation.
- [ ] **Step 10.2**: **NumPy interop**: `triangles()` returns `(nodes[N,3] float64, tris[M,3] uint32)`, zero-copy where possible, per volume or surface.
- [ ] **Step 10.3**: **Ergonomics**: selection helpers (`model.volumes.where(name="breeder*")`), rich `repr` and Jupyter display, type stubs (`.pyi`), docstrings.
- [ ] **Step 10.4**: **Interop**: `from_cadquery`, `from_build123d`, `from_brep_string`; hand-off to `pydagmc`; `cad2dagmc.retag(...)`.
- [ ] **Step 10.5**: **Packaging**: scikit-build-core; conda-forge recipe (primary); evaluate manylinux wheels with bundled OCCT (size vs convenience); final distribution/import names (ADR-10).
- [ ] **Step 10.6**: **Docs & examples**: >= 8 scripts and 3 notebooks (cube-in-cube, fusion blanket, materials from CSV, retag, verify, faceting overrides, CadQuery).
- [ ] **Step 10.7**: **pytest** suite mirroring the C++ tests; runs in CI.
- **Done when**: the Appendix A script runs end to end and `pip`/`conda` install works on a clean machine.

---

## Phase 11: GUI (`cad2dagmc_render`, `cad2dagmc_gui`, Qt6)
**Goal**: The whole workflow without a terminal, with clear visual feedback. **Effort**: XL

- [ ] **Step 11.1**: **Shell**: `QMainWindow` with docks (Model Tree, Pipeline, Properties/Materials/Diagnostics, Log/Python/Report); layout persistence; light/dark themes; HiDPI; drag-and-drop of files; recent files; autosave/crash recovery. Layout sketch in Appendix D.
- [ ] **Step 11.2**: **Viewport widget** (`QOpenGLWidget`, GL 3.3 core minimum). Port `ViewportController`, camera, scene buffers, picking and clipping from `agrox::render`, **removing the `cmd`/`mesh` includes** and replacing `gl_renderer.cpp` (`dlopen`) with Qt GL functions. Display modes: shaded, shaded + edges, wireframe, x-ray, section/clip. View cube, orbit/pan/zoom, perspective/ortho, standard views, MSAA, entity labels.
- [ ] **Step 11.3**: **Scene content & color-by**: B-Rep tessellation before faceting and DAGMC facets after; color by volume / material / watertight status / faceting deviation / overlap; toggles for curves and vertices; **open edges in red**, overlap regions translucent, near-miss gap markers.
- [ ] **Step 11.4**: **Picking & selection**: hover pre-highlight, click / ctrl / box select, filters (volume/surface/curve), selection <-> tree sync, right-click menu (assign material, isolate, hide, zoom to, select neighbors, select similar, set faceting override, set boundary condition, properties). UX per AGroX Phase 35.
- [ ] **Step 11.5**: **Model Tree**: assembly -> volumes (material swatch, status icons) -> surfaces (shared surfaces appear under both volumes with a link icon) -> groups (materials, BCs); search/filter, multi-select, inline rename, visibility checkboxes.
- [ ] **Step 11.6**: **Pipeline wizard** (ITEM-style, from AGroX Phase 37.4): cards **Import | Heal | Imprint & Merge | Materials & BCs | Faceting | Verify | Export**, each with parameters, Run step, Run all, status, log excerpt, Back. Shows the live recipe; **Save recipe** and **Export as Python script**.
- [ ] **Step 11.7**: **Materials Manager**: table (name, color, volume count, notes); assign to selection or drag volumes onto a material; auto-assign rules dialog (name/color/regex); CSV/YAML import-export; graveyard dialog; BC assignment (selection or plane); unassigned-volume validation list.
- [ ] **Step 11.8**: **Diagnostics panels** (AGroX Power-Tools style): Geometry issues, Interface issues (overlaps, gaps, near-miss), Facet issues (open edges, non-manifold, slivers). Click to zoom/highlight; right-click for Fix / Re-run with tolerance.
- [ ] **Step 11.9**: **Faceting preview**: coarse -> fine slider with triangle count and estimated file size; deviation heat map; per-volume/surface override editor.
- [ ] **Step 11.10**: **Console**: filterable log; embedded Python console sharing the open `Project`; progress bar + cancel; all heavy work on worker threads (UI never blocks > 100 ms).
- [ ] **Step 11.11**: **Settings dialog**: tolerances, units, external tool paths, theme, presets.
- [ ] **Step 11.12**: **Branding**: original SVG icon set, app icon, `.desktop` file, MIME type for `.cad2dagmc`.
- [ ] **Step 11.13**: **GUI tests**: QTest + offscreen screenshots; scripted scenario (import STEP -> assign materials -> facet -> verify -> export).
- **Done when**: a new user can take a multi-volume STEP file to a verified `.h5m` entirely in the GUI; UI stays responsive on a 500-volume model.

---

## Phase 12: Validation, Performance & Robustness
**Goal**: Replace trust with evidence. **Effort**: L

- [ ] **Step 12.1**: **Golden corpus**: CadQuery scripts committed in the repo generate STEP at test time: cube-in-cube, sphere-in-box, concentric cylinders, torus, touching blocks, curved shared interface, tiny gaps, overlaps, non-manifold edge, thin plates, seam/pole stressors, a fusion-blanket-like sector, a fission-pin-like lattice cell. Plus a set of **deliberately broken** models for Phase 8.
- [ ] **Step 12.2**: **Analytic validation**: faceted vs analytic volume for sphere/torus with deflection convergence; OpenMC stochastic volume checks; zero leaks over >= 1e6 rays.
- [ ] **Step 12.3**: **Cross-tool comparison** against `cad_to_dagmc` on shared models: triangle counts, watertightness, OpenMC results equal within statistics.
- [ ] **Step 12.4**: **Benchmarks**: time and memory vs number of volumes/faces/triangles; baselines recorded in Phase 0 and tracked in CI (regression gate). Initial targets to be set after the first measurements (e.g. a 500-volume STEP end to end in minutes on 8 cores).
- [ ] **Step 12.5**: **Robustness**: libFuzzer on faceted parsers; OCCT readers run with timeouts; geometry perturbation tests; extreme scales (1e-6..1e6); malformed files.
- [ ] **Step 12.6**: **Sanitizers**: ASan/UBSan/TSan sweeps; OCCT handle lifetime/leak checks.
- [ ] **Step 12.7**: **Pilot models**: fusion blanket sector, fission pin/assembly, shielding cask, accelerator target, each with a recipe and expected results.
- [ ] **Step 12.8**: **`tools/release_gate.py`**: golden corpus pass, DAGMC/OpenMC checks, benchmarks within thresholds, zero P0/P1 bugs.
- **Done when**: the gate passes in CI.

---

## Phase 13: Documentation, Packaging & Release
**Goal**: Installable and understandable. **Effort**: M-L

- [ ] **Step 13.1**: **Docs** (Sphinx or MkDocs): user guide, GUI guide, Python API (from stubs), CLI reference, recipe schema, **DAGMC format contract**, troubleshooting (lost particles, tolerance choice, units), "coming from `cad_to_dagmc`" guide.
- [ ] **Step 13.2**: **Tutorials** (>= 8) with downloadable models and recipes.
- [ ] **Step 13.3**: **Packaging**: conda-forge recipe; `.deb`; AppImage; headless Docker image; PyPI wheels (decision from 10.5); Windows/macOS feasibility via conda (OCCT/Qt).
- [ ] **Step 13.4**: **Release automation**: tag -> CI build matrix -> tests -> artifacts -> changelog; checksums; SBOM.
- [ ] **Step 13.5**: **Community**: `CONTRIBUTING.md`, issue templates, `CITATION.cff`, code of conduct; announce in DAGMC/OpenMC communities.
- [ ] **Step 13.6**: **1.0 criteria**: release gate passed; docs complete; packages for >= 2 platforms; two external beta users sign off.

---

## Backlog (after 1.0)
- Mesh-based imprint for faceted (STL) assemblies.
- Existing-mesh inputs (Exodus/Gmsh/VTK -> DAGMC) via the ported mesh-skin path.
- Curvature-adaptive faceting (finer where curvature is high).
- Optional tet volume mesh embedded in `.h5m` (AGroX had `include_volume_mesh`).
- OpenMC `geometry.xml`/`materials.xml` stub generator.
- Parasolid/CATIA/NX through a commercial exchange library plugin.
- Web viewer; HPC batch helpers; third-party importer plugin API.

---

# APPENDICES

## Appendix A: Python API sketch
```python
import cad2dagmc

p = cad2dagmc.Project(units="cm")
p.import_cad(["blanket.step", "shield.iges"])
p.heal(tolerance=1e-6)
p.imprint(fuzzy="auto", overlaps="error")          # error | ignore | priority | split

p.materials.assign_by_name({"breeder*": "Li4SiO4", "steel*": "EUROFER97"})
p.materials.assign(volumes=[7, 8], material="water")
p.add_graveyard(shape="box", margin="20%", thickness=5.0)
p.boundaries.assign(plane=((0, 0, 0), (1, 0, 0)), kind="reflecting")

p.facet(deflection=1e-3, angular_deg=15, overrides={"volume": {3: {"deflection": 5e-4}}})
report = p.verify(ray_samples=100_000)
assert report.watertight, report.issues

p.export_dagmc("blanket.h5m", extras=["report_json", "vtk"])
```

## Appendix B: CLI
```bash
cad2dagmc inspect blanket.step
cad2dagmc convert blanket.step blanket.h5m --materials mats.yaml --deflection 1e-3
cad2dagmc run recipe.yaml --json
cad2dagmc verify blanket.h5m --external
cad2dagmc retag blanket.h5m --map mats.yaml -o blanket_v2.h5m
cad2dagmc gui recipe.yaml
```

## Appendix C: Recipe (YAML)
```yaml
version: 1
units: { target: cm }
import:
  files: [blanket.step, shield.iges]
  heal: { tolerance: 1.0e-6, unify_faces: false }
imprint:
  fuzzy: auto
  overlaps: error            # error | ignore | priority | split
materials:
  rules:
    - { match: "breeder*", material: Li4SiO4 }
    - { color: [0.8, 0.2, 0.2], material: EUROFER97 }
  unassigned: error          # error | void
  graveyard: { shape: box, margin: 20%, thickness: 5 }
boundaries:
  - { plane: { point: [0, 0, 0], normal: [1, 0, 0] }, kind: reflecting }
faceting:
  deflection: 1.0e-3
  angular_deg: 15
  overrides: { volume: { 3: { deflection: 5.0e-4 } } }
verify: { ray_samples: 100000, fail_on: [open_edges, overlaps] }
export: { file: blanket.h5m, extras: [report_json, vtk] }
```

## Appendix D: Target GUI layout
```text
+----------------------------------------------------------------------------------+
| File  Edit  View  Pipeline  Tools  Help      [Import][Run All][Verify][Export]   |
+--------------+-----------------------------------------------+-------------------+
| Model Tree   |                                               | Pipeline          |
|  Volumes     |                 3D Viewport                   |  1 Import      ok |
|   1 steel  # |   shaded / x-ray / section                    |  2 Heal        ok |
|   2 breeder# |   color by: volume | material | status |      |  3 Imprint     .. |
|  Groups      |             deviation | overlap               |  4 Materials      |
|   mat:...    |   open edges in red                           |  5 Faceting       |
|  BCs         |                                               |  6 Verify         |
| [search...]  |                                               |  7 Export         |
+--------------+-----------------------------------------------+-------------------+
| Properties | Materials | Diagnostics            |  Log | Python | Report          |
+----------------------------------------------------------------------------------+
```

## Appendix E: Test model corpus
| Model | What it stresses |
| :--- | :--- |
| Cube in cube | Basic imprint, sense, graveyard |
| Sphere in box | Curved faces, poles |
| Concentric cylinders | Seam edges, shared curved interface |
| Torus | Periodic surfaces in both parameters |
| Two touching blocks | Shared planar face, merge |
| 1e-5 gap pair | Near-miss detection |
| 20% overlap pair | Overlap policies |
| Three-volume junction | Non-manifold edge detection |
| Thin plates | Deflection vs thickness |
| Fusion-blanket-like sector | Many volumes, mixed curved/planar interfaces |
| Fission-pin lattice cell | Many repeated cylinders, reflecting BCs |
| Broken-model set | Phase 8 detection |

## Appendix F: Risk register
| # | Risk | Mitigation | Step |
| :-- | :--- | :--- | :--- |
| R1 | Native H5M writer rejected by real MOAB/DAGMC (tag names, missing curve/vertex sets, sense convention) | Spike first; structural diff vs reference files; MOAB-backed writer as fallback | 1.2-1.7, 7.2-7.3 |
| R2 | OCCT boolean failures on large or dirty assemblies | Healing first; retry ladder; spatial clustering; clear per-pair diagnostics | 3.9, 4.1, 4.6 |
| R3 | Shared-edge extraction edge cases (seams, poles, reversed faces) | Early prototype on torus/cylinder; weld/seal fallback; targeted golden tests | 1.6, 6.2, 6.3 |
| R4 | Overlapping volumes silently corrupt transport results | Overlap detection in CAD and facet space; explicit policy; error by default | 4.3, 4.5, 8.5 |
| R5 | Units mismatch (mm vs cm) | Explicit working unit; scale at import; recorded in report and provenance | 2.2 |
| R6 | "Any CAD format" scope creep | Tiered support; converter hook; honest docs | 3.6-3.7 |
| R7 | Distribution of OCCT inside Python wheels | conda-forge first; evaluate wheels later | 10.5 |
| R8 | GUI scope and OpenGL portability | Reuse AGroX scene/picking logic; keep GL minimal (3.3 core); offscreen tests | 11.2, 11.13 |
| R9 | Faceted volume bias from coarse deflection | Accuracy audit with volume difference warnings | 6.6 |
| R10 | DAGMC/MOAB tag conventions change between versions | Pin versions; contract doc; version-matrix CI | 1.1, 1.2, 0.5 |
| R11 | Python name collision on PyPI | Decide names early | ADR-10 |

## Appendix G: Open questions for you
1. **Versions**: which DAGMC / MOAB / OpenMC versions must be supported first?
2. **GUI toolkit**: OK to use Qt6 (recommended) rather than extending AGroX's GTK3 approach?
3. **Platforms**: Linux only for 1.0, or also Windows/macOS?
4. **Units**: is cm as the default working unit right for your workflows?
5. **Formats**: which CAD formats do you actually receive in practice? That decides what tier 3 must cover first.
6. **Volume mesh**: do you need tet/hex elements embedded in the `.h5m`, or surfaces only?
