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
