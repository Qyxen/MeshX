# cad2dagmc

`cad2dagmc` converts CAD assemblies into **watertight DAGMC `.h5m` models** for Monte Carlo particle transport (OpenMC, MCNP via DAG-MCNP, FLUKA, Geant4, etc.).

- **Core**: C++20 (OpenCASCADE + HDF5)
- **Interfaces**: Python API (nanobind), CLI, and Qt6 desktop GUI
- **Pipeline**: import CAD -> heal -> imprint & merge -> assign materials & BCs -> facet (watertight by construction) -> verify -> write `.h5m`
- **Coding philosophy**: *Always keep it simple* — rigorous geometry/topology algorithms written in plain, direct, easy-to-read code.

## Building

```bash
cmake --preset dev
cmake --build --preset dev
ctest --preset dev --output-on-failure
```

See [steps.md](steps.md) for the full implementation roadmap and [AGENT.md](AGENT.md) for engineering conventions.
