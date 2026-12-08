# MeshX

**MeshX** converts CAD assemblies and parametric Python models into **watertight DAGMC `.h5m` models** for Monte Carlo particle transport (OpenMC, DAG-MCNP, FLUKA, Geant4) and **conformal 3D finite-element meshes** (Exodus II `.exo`, ParaView `.vtu`, Gmsh `.msh`).

- **Core**: C++20 (OpenCASCADE + native HDF5 `/tstt` + optional Gmsh) with zero MOAB runtime dependencies
- **Interfaces**: Python API (`import meshx` with CadQuery, Paramak, and build123d support), CLI (`meshx`), YAML/JSON recipes, and Qt6 OpenGL 3.3 desktop GUI (`meshx-gui`)
- **Pipeline**: import CAD / `.py` model -> heal -> imprint & merge -> assign materials & BCs -> facet / tetrahedral mesh (`TET4` / `TET10`) -> verify (half-edge, BVH ray-parity, Jacobian quality, OpenMC) -> export `.h5m` / `.exo` / `.vtu` / `.msh`
- **Coding philosophy**: *Always keep it simple* — rigorous geometry/topology algorithms written in plain, direct, easy-to-read code.

## Quick Start

### Python (`pip install`)

Install `meshx` (builds and bundles `libmeshx_c.so` and the `meshx` CLI via `scikit-build-core` against your system or Conda OpenCASCADE and HDF5 libraries):

```bash
# Install from a local checkout
pip install .

# Or install directly from GitHub
pip install "git+https://github.com/approx-infinity/MeshX.git"

# Editable install with CadQuery, Paramak, and NumPy extras
pip install -e ".[all]"
```

Available optional extras in [pyproject.toml](pyproject.toml): `cadquery`, `paramak`, `build123d`, `numpy`, and `all`.

### Source Build & Ubuntu `.deb` Package

```bash
# Headless build + tests
cmake --preset dev && cmake --build --preset dev -j"$(nproc)"
ctest --preset dev --output-on-failure

# Qt6 desktop GUI + .deb package
cmake --preset gui && cmake --build --preset gui -j"$(nproc)"
cpack --config build/gui/CPackConfig.cmake -B build/pkg
```

Prebuilt Ubuntu 24.04 & 26.04 `.deb` packages are also published on [GitHub Releases](https://github.com/approx-infinity/MeshX/releases). See [Installation](docs/installation.rst) for all setup options.

## Benchmarks

On the 5-layer fusion tokamak model (`examples/simple_tokamak/model.py`, `810 cm` outer radius, `max_mesh_size=25.0 cm`, `min_mesh_size=5.0 cm`, single-threaded Gmsh 2D `Delaunay`):

- **Fast & lowest peak memory:** `5.32 s` surface DAGMC `.h5m` at `465.4 MB` peak RSS (vs. `5.18 s` / `643.0 MB` for `cad_to_dagmc`, and `6.62 s` / `777.4 MB` for Stellarmesh).
- **Conformal 3D volume meshing:** MeshX was the only tool to complete the coupled surface + 3D tetrahedral track (`488,644` tets in `12.31 s` median at `476.1 MB` peak RSS), while `cad_to_dagmc` and Stellarmesh failed on the periodic cylinder seam (`surface 4`).
- **Mesh fidelity:** `0` flipped winding edges (`104` flipped edges on `r=10 cm` in `cad_to_dagmc` and Stellarmesh).

See [Benchmarks](docs/benchmarks.rst) for the full methodology, phase breakdown, and per-volume metrics, and [benchmarks/tokamak_comparison/README.md](benchmarks/tokamak_comparison/README.md) to run it locally.

## Documentation & GitHub Pages

Sphinx documentation (`.rst` sources, notebook examples, and API reference) lives in [`docs/`](docs/index.rst) and deploys automatically via [`.github/workflows/docs.yml`](.github/workflows/docs.yml):

- **Website**: `https://approx-infinity.github.io/MeshX/` *(deployed automatically from `main`)*
- **Local doc build**:

```bash
pip install -r docs/requirements.txt
PYTHONPATH=python sphinx-build -b html docs docs/_build/html
```

See [steps.md](steps.md) for the implementation roadmap and [AGENT.md](AGENT.md) for engineering conventions.
