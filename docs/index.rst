MeshX
=====

**MeshX** turns CAD assemblies and parametric Python models into **watertight DAGMC ``.h5m`` models** for Monte Carlo particle transport (`OpenMC <https://openmc.org/>`_, DAG-MCNP, FLUKA, and Geant4) — with a C++20 core, Python API, CLI, and Qt6 OpenGL desktop workspace.

.. grid:: 3
   :gutter: 3

   .. grid-item-card:: Watertight by Construction
      :link: architecture
      :link-type: doc

      OCCT shared-edge extraction guarantees conformal neighboring faces with zero welding ambiguity, backed by half-edge, BVH ray-parity, and OpenMC verification.

   .. grid-item-card:: Native Zero-MOAB Runtime
      :link: installation
      :link-type: doc

      Direct C++20 HDF5 ``/tstt`` writer and reader shipped as a standalone ``.deb``, CLI, and desktop GUI without requiring MOAB or Conda at runtime.

   .. grid-item-card:: CadQuery, Paramak & build123d
      :link: examples
      :link-type: doc

      In-memory extraction preserves volume names, colors, and ``material_tag`` metadata from parametric tokamaks and CAD assemblies.

Live Interactive 3D Demo
------------------------

Every model below was processed live by **MeshX**, verified for watertightness, exported to ``.h5m`` + ``.vtk``, and streamed directly into your browser via WebGL. Switch models, toggle **Edges / Shaded / Wire / X-Ray**, color by **Material** or **Volume**, or drag the **Z-Clip** slider to inspect internal layers:

.. raw:: html

   <div data-meshx-viewer
        data-models="tokamak_sector,blanket_cylinders,pin_lattice"
        data-default-mode="edges"
        data-base-url="_static/models">
   </div>

.. figure:: _static/images/pipeline_architecture.svg
   :alt: MeshX layered C++20 architecture and pipeline flow
   :align: center
   :width: 100%

   MeshX pipeline and enforced one-way C++20 library layering.

.. toctree::
   :maxdepth: 2
   :caption: Getting Started

   installation
   quickstart
   examples

.. toctree::
   :maxdepth: 2
   :caption: User & Tool Guides

   gui
   cli_and_recipes
   architecture

.. toctree::
   :maxdepth: 2
   :caption: API Reference

   api_python
   api_cpp
