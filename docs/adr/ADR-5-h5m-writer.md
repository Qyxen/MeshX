# ADR-5: Native HDF5 `.h5m` Writer Strategy

- **Status**: Accepted (confirmed by Phase 1 spike)
- **Context**: `cad2dagmc` is distributed primarily as a native Ubuntu `.deb` package (ADR-4). Linking MOAB at runtime would force end users to install MOAB outside standard Ubuntu packages or use conda.
- **Decision**:
  1. Use our **native C++20 HDF5 `/tstt` writer** (`cad2dagmc::write_h5m`) as the **default** backend — zero MOAB dependency at build or runtime.
  2. Keep `CAD2DAGMC_WITH_MOAB` as an optional compile-time backend (Phase 7.3) for users who want MOAB directly and as a CI oracle.
  3. Continuously validate native `.h5m` output in CI against real MOAB (`mbsize`), DAGMC (`check_watertight`, `overlap_check`), and OpenMC (`DAGMCUniverse`, volume & transport checks).
- **Evidence**: See [docs/spike_report.md](../spike_report.md) and [docs/dagmc_format.md](../dagmc_format.md).
