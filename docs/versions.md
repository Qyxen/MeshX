# Pinned Dependency Versions

Verified during Phase 0 and Phase 1 on Ubuntu 24.04 (`linux-64`).

| Component | Verified Version | Source | Notes |
| :--- | :--- | :--- | :--- |
| Compiler | GCC 13.3.0 (C++20) | Ubuntu 24.04 apt | `-Wall -Wextra -Wpedantic` |
| CMake | 3.28.3 | Ubuntu 24.04 apt | Minimum 3.22 |
| OpenCASCADE (OCCT) | 7.6.3 | Ubuntu 24.04 apt | `find_package(OpenCASCADE CONFIG REQUIRED)` |
| HDF5 (build/runtime) | 1.10.10 | Ubuntu 24.04 apt | Native `/tstt` writer/reader (`.deb` runtime) |
| MOAB (dev/CI oracle) | 5.6.0 | conda-forge (`cad2dagmc-test`) | `mbsize`, `mbconvert` |
| DAGMC (dev/CI oracle) | 3.2.4 | conda-forge (`cad2dagmc-test`) | `check_watertight`, `overlap_check`, `GeomQueryTool` |
| OpenMC (dev/CI oracle) | 0.15.3 | conda-forge (`cad2dagmc-test`) | `DAGMCUniverse`, volume & transport verification |
| h5py / HDF5 (Python oracle) | 3.16.0 / 1.14.6 | conda-forge (`cad2dagmc-test`) | `tools/h5m_diff.py`, `openmc.DAGMCUniverse` |
| Python / NumPy / pytest | 3.11.18 / 2.4.6 / 9.2.0 | conda-forge (`cad2dagmc-test`) | Phase 1–10 test harness |
