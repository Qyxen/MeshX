# Architecture Decision Records (ADRs)

| ID | Title | Status | Summary |
| :--- | :--- | :--- | :--- |
| ADR-1 | OCCT-first geometry model | Accepted | OpenCASCADE is mandatory; model is `TopoDS_Shape` + persistent-ID tables. |
| ADR-2 | Watertight by construction | Accepted | Shared-edge tessellation is primary; geometric weld/seal is fallback and faceted path. |
| ADR-3 | Desktop GUI toolkit (Qt6) | Proposed | Qt6 Widgets + `QOpenGLWidget` (dynamic linking under LGPL). |
| ADR-4 | Packaging & Python bindings | Accepted | Primary end-user distribution is native `.deb` (zero conda needed for CLI/GUI); Python bindings via nanobind; conda-forge env used for dev/CI MOAB+DAGMC+OpenMC verification and optional conda installs. |
| ADR-5 | H5M writer strategy | Proposed | Native HDF5 writer default, validated against MOAB; optional `CAD2DAGMC_WITH_MOAB` oracle. Finalized in Phase 1.7. |
| ADR-6 | Explicit working units | Proposed | Scale to a single working unit at import (default `cm`, OpenMC convention). |
| ADR-7 | Single facade (`cad2dagmc::Project`) | Accepted | Python, CLI, and GUI call only `Project`; OCCT handles never cross the facade. |
| ADR-8 | Declarative Recipe | Accepted | YAML/JSON recipe replaces any custom scripting language. |
| ADR-9 | License (BSD-3-Clause) | Proposed | Compatible with LGPL OCCT/Qt via dynamic linking; verify MOAB/DAGMC compatibility before linking. |
| ADR-10 | Project & import naming | Accepted | Project, CLI, and Python import name is `cad2dagmc`. Verify PyPI/conda-forge availability before release. |
| ADR-11 | Engineering & coding style | Accepted | "Always keep it simple" coding style (plain structs + free functions, flat control flow), <= 500 lines/file, SPDX, `Result<T>`, no mutable globals, one-way DAG. |
