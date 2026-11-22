Quick Start
===========

Convert CAD or parametric geometry into a verified DAGMC ``.h5m`` file in minutes via CLI, Python, YAML recipe, or the Qt6 GUI.

Command Line (``meshx``)
------------------------

.. code-block:: bash

   # 1. Inspect geometry bounds, units, volume names, and colors
   meshx inspect blanket.step

   # 2. Convert STEP -> watertight DAGMC .h5m with materials, graveyard, and VTK
   meshx convert blanket.step blanket.h5m \
     --material "plasma=vacuum" \
     --material "armor*=tungsten" \
     --material "breeder*=Li4SiO4" \
     --material "shield*=EUROFER97" \
     --overlaps priority \
     --graveyard \
     --vtk blanket.vtk \
     --report report.json

   # 3. Verify watertightness, BVH ray-parity leaks, and overlaps
   meshx verify blanket.h5m --rays 10000 --json verify.json

   # 4. Run optional OpenMC stochastic volume + lost-particle transport check
   meshx verify blanket.h5m --openmc --particles 20000

   # 5. Retag materials in an existing .h5m without re-faceting
   meshx retag blanket.h5m -o blanket_mox.h5m --rename fuel=MOX --vol 2=water

Python API (``import meshx``)
-----------------------------

.. code-block:: python

   import meshx

   p = meshx.Project(units="cm")
   p.import_cad("blanket.step")
   p.heal(tolerance=1e-6)
   p.imprint(fuzzy=0.0, overlaps="priority")  # error | ignore | priority | split

   p.assign_from_cad_names()
   p.assign_material_by_glob("breeder*", "Li4SiO4")
   p.assign_material([2], "EUROFER97")
   p.assign_bc_by_plane((0, 0, 0), (1, 0, 0), kind="Reflecting")
   p.add_graveyard(margin_fraction=0.20, thickness=5.0)

   # Auto thin-wall-aware deflection (deflection=0.0)
   p.facet(deflection=0.0, angular_deg=15.0)

   report = p.verify(ray_samples=10_000)
   assert report.watertight and report.passed

   nodes, tris = p.triangles()  # (N, 3) float64, (M, 3) uint32
   p.export_dagmc(
       "blanket.h5m",
       vtk_path="blanket.vtk",
       report_json_path="report.json",
   )

Declarative YAML Recipe
-----------------------

For reproducible CI pipelines:

.. code-block:: yaml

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
   deflection: 0.0
   angular_deg: 15.0
   ray_samples: 10000
   output: blanket.h5m
   output_vtk: blanket.vtk
   output_report: report.json

Run the recipe:

.. code-block:: bash

   meshx run recipe.yaml

Live Output Snapshot
--------------------

Actual CLI output captured from ``tools/generate_doc_assets.py`` on the Pin Lattice example:

.. literalinclude:: _generated/pin_lattice_cli.txt
   :language: text
