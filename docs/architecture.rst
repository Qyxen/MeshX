Architecture & Watertightness
=============================

Layered C++20 Design
--------------------

MeshX enforces a strict one-way dependency DAG verified in CI by ``tools/check_repo_hygiene.py``:

.. figure:: _static/images/pipeline_architecture.svg
   :alt: MeshX library dependency DAG
   :align: center
   :width: 100%

   Enforced library layering: OCCT and HDF5 internals never cross ``meshx_api``.

- ``meshx_core``: IDs, ``Result<T>``, math, BVH, units, progress/cancellation.
- ``meshx_geom``: OCCT-first ``Model``, STEP/IGES/BREP XCAF import (preserving names, colors, units), healing, General Fuse imprint/merge, overlap/gap diagnostics, ``.meshx`` persistence.
- ``meshx_facet``: Primary shared-edge watertight extraction, thin-wall-aware deflection sizing, Gmsh 2D/3D conformal backend, geometric weld/T-junction fallback for STL/OFF/OBJ/PLY/MSH.
- ``meshx_dagmc``: ``DagmcModel``, material/BC/graveyard groups, zero-MOAB native HDF5 ``/tstt`` + ``/meshx`` reader/writer, VTK/STL/MSH companion I/O.
- ``meshx_verify``: Half-edge watertightness, signed-volume orientation, BVH ray-parity leak detection, faceted overlaps, CAD-vs-mesh volume deviation, OpenMC subprocess validation.
- ``meshx_api``: Single ``meshx::api::Project`` facade, YAML/JSON ``Recipe`` runner, Python CAD subprocess bridge, and ``libmeshx_c.so`` C ABI.

Watertight by Construction
--------------------------

.. figure:: _static/images/watertight_shared_edge.svg
   :alt: Shared-edge extraction vs unmerged T-junctions
   :align: center
   :width: 95%

   Every topological edge shared by imprinted faces emits one shared ``Poly_PolygonOnTriangulation`` vertex list, preventing boundary cracks and T-junctions by construction.

Auto Thin-Wall Deflection
-------------------------

When ``deflection=0.0`` (Auto), MeshX estimates each solid's minimum wall thickness from its volume-to-surface-area ratio (:math:`t \approx 2 V / A`) and tightens local linear deflection relative to both model diagonal and minimum wall thickness so thin plasma-facing armor layers remain crisp without over-tessellating bulky shields.

DAGMC ``.h5m`` Contract
-----------------------

MeshX writes compliant HDF5 ``/tstt`` entities validated against MOAB 5.6.0, DAGMC 3.2.4, and OpenMC 0.15.3:

- ``/tstt/nodes/coordinates`` and ``/tstt/elements/Tri3/connectivity``
- Surface, Volume, and Material/BC Group entity sets with ``CATEGORY``, ``GEOM_DIMENSION``, ``GLOBAL_ID``, ``GEOM_SENSE_2`` (with ``is_handle=1``), ``NAME`` (``mat:<material>`` / ``bc:<kind>``), ``FACETING_TOL``, and ``GEOMETRY_RESABS``
- Provenance metadata stored cleanly under ``/meshx`` (version, working unit, source unit, unit scale)
