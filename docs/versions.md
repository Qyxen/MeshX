# Pinned Dependency Versions

This file records the exact toolchain versions verified in CI and local development.
Update it during Phase 1 (Step 1.1) once the conda reference environment is created.

| Component | Target / Pinned Version | Notes |
| :--- | :--- | :--- |
| Compiler | GCC 13+ / Clang 17+ (C++20) | Local dev: GCC 13.3.0 (Ubuntu 24.04) |
| CMake | >= 3.22 | Local dev: 3.28.3 |
| OpenCASCADE (OCCT) | TBD (conda-forge / Ubuntu 7.6+) | Record exact version in Step 1.1 |
| HDF5 | TBD (1.10+ / 1.14+) | Native `/tstt` writer/reader |
| Catch2 | 3.x | Unit/integration test runner |
| nlohmann_json | 3.11+ | Project & report JSON |
| nanobind | 2.x | Python bindings (Phase 10) |
| Qt6 | 6.x | Desktop GUI (Phase 11) |
| MOAB | TBD (Step 1.1) | Reference H5M oracle |
| DAGMC | TBD (Step 1.1) | Reference ray-fire & watertight validation |
| OpenMC | TBD (Step 1.1) | Transport smoke & stochastic volume tests |
| cad_to_dagmc | TBD (Step 1.1) | Reference `.h5m` generator for Phase 1 |
| CadQuery | TBD (Step 1.1) | Golden STEP model generation |
