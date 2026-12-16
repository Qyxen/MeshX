Desktop GUI
===========

``meshx-gui`` provides an interactive Qt6 + OpenGL 3.3 workspace backed by the exact same ``meshx::api::Project`` facade as the CLI and Python API.

.. code-block:: bash

   meshx-gui [optional_model.step|.py|.h5m|.vtk|.stl]

Workspace Overview
------------------

1. **Top Engineering Toolbar**: ``Import CAD / Mesh (Ctrl+I)``, ``Open Project (Ctrl+O)``, ``Save Project (Ctrl+S)``, ``Undo / Redo``, **Workbench Switcher (``DAGMC`` | ``FEM``)**, ``Run All (F5)``, ``Verify (F7)``, ``Export .h5m (Ctrl+E)``, FEM actions (``Mesh 3D``, ``Auto-Refine``, ``Check Quality``, ``Export .exo``), ``Fit View (F)``, ``Pick: Volume (V) | Surface (S) | Edge (C) | Measure (M)``, ``Grid (G)``, ``Ortho (5)``, and ``Light / Dark Theme``.
2. **File & Export Menus**: ``File → Open / Run Recipe (.yaml)...`` plus a unified ``File → Export`` submenu for DAGMC ``.h5m``, Volume Mesh (``.msh`` / ``.h5m`` / ``.vtk``), Exodus II (``.exo``), ParaView VTU (``.vtu``), Gmsh (``.msh``), Recipe (``.yaml``), and Python Script (``.py``).
3. **Left Explorer Dock (``Ctrl+B``, Search ``Ctrl+F``)**:

   - **Volumes Tab**: 2-level ``Volume -> Surfaces`` (``Surface_1``, ``Surface_2``, ...) tree with bi-directional 3D viewport selection sync (selecting a volume in 3D highlights and scrolls to it even while unfocused), visibility checkboxes, color swatches, inline material/BC combo editing, and filter pills (``All | Unassigned | Issues | Hidden``).
   - **Materials & BCs Tab**: Material registry with custom color picker, live 27-character DAGMC tag limit check, ``Auto-Assign Rules...``, and plane boundary condition tools.
   - **FEM Explorer Tab**: Exodus element blocks, sidesets, and nodesets when the **FEM** workbench is active.

4. **Central 3D OpenGL 3.3 Viewport**:

   - **Display Modes**: ``Edges`` (shaded geometry + triangle facet edge overlay + crisp CAD boundary edges), ``Shaded``, ``Wire``, and ``X-Ray``.
   - **Color Modes**: ``Volume``, ``Material``, ``Status``, ``BC``, ``CAD``, ``Element Block``, and ``FEM Quality (SJ)``.
   - **Tools**: Interactive X/Y/Z/View section clipping plane, ``Grid (G)``, ``Ortho (5)``, 2D XY/YZ/XZ & 3D measurement with snapping, box selection (``Shift+Drag``), 60 Hz BVH hover tooltips, clickable 3D View Cube, and PNG screenshot export.

5. **Right Pipeline & Inspector Dock**:

   - **DAGMC Workbench**: 7-step stepper (``Import`` → ``Heal`` → ``Imprint & Merge`` → ``Materials, BCs & Graveyard`` → ``Faceting & Mesh Size`` → ``Verify`` → ``Export``) with ``Run From Here``, per-volume/surface/curve mesh size overrides, ``Volume Tets`` volumetric option (reporting both triangle and tetrahedral counts in the step summary, Console log, and status bar), OCCT/Gmsh backend selector, ``Gmsh threads``, and an opt-in **Timeout (s)** stall guard (``Off`` / ``0`` by default; terminates Gmsh only after *N* seconds without new output, so large fine meshes keep running while progressing).
   - **FEM Workbench**: Blocks/BCs setup, ``TET4``/``TET10`` meshing, ``Global Quality & Auto-Refine`` (with ``Zoom to Worst Tet``), ``Local Auto-Refine`` (entity overrides or interactive partial 3D ``Paint``, ``Lasso``, ``3D Zone``, and ``Eraser`` tools), Gmsh threads / opt-in stall **Timeout (s)**, and Exodus II / VTU / Gmsh export.
   - **Context Inspector**: Displays dedicated ``Triangles`` and ``Tetrahedra`` counts in both **DAGMC** and **FEM** workbenches (across Project/FEM Summary, Single Volume, and Multi-Volume views), alongside volume/surface/curve attributes and local mesh overrides.

6. **Bottom Console, Script, Diagnostics & Terminal Dock (``F12``)**:

   - **Console**: Interactive ``meshx>`` REPL with ``Tab`` completion and command history.
   - **Problems & Report**: Open-edge / ray-leak / overlap issue list with click-to-zoom, plus HTML/JSON/TXT verification reports.
   - **Script**: Write or open **Python CAD scripts** (CadQuery, Paramak, ParaStell, build123d) or ``.mx`` CLI workflows and run them directly into the 3D viewport with automatic Conda/venv discovery.
   - **Terminal**: Built-in VT100/xterm-256color PTY terminal with one-click launchers for ``Shell``, ``Codex``, ``Gemini CLI``, and ``Claude Code``, plus live ``AgentBridge`` / MCP integration (``MCP Setup``, ``meshx-gui-ctl``, and ``MESHX_GUI_SOCKET``). External VS Code workspace integration (``.vscode/mcp.json``) is available under **Tools → Open Workspace in VS Code**. See :doc:`mcp_and_agents`.

Preferences & Python/Conda Environment Setup
--------------------------------------------

Open **Edit → Preferences** to set:

- Default theme, viewport grid/projection defaults, and faceting/ray-sample defaults.
- **Python CAD** tab: auto-discovers Conda/venv Python installations containing ``cadquery``, ``paramak``, ``parastell``, and ``build123d``, or lets you specify a custom interpreter and default source CAD unit (e.g., ``mm`` vs ``cm``). The configured Python interpreter automatically propagates into Python CAD script execution, Gmsh binary discovery, and OpenMC verification checks — even when launching ``meshx-gui`` directly from a desktop icon without activating Conda in a shell.

Open **Tools → Python & Conda Environment Setup...** to create or update the ``meshx`` Conda/Mamba environment directly inside the GUI (installing required ``Python 3.11 + NumPy``, ``Gmsh``, and ``CadQuery`` packages automatically alongside selectable optional packages such as ``Paramak``, ``OpenMC + DAGMC + MOAB``, ``ParaStell + Stellarmesh + PyMOAB``, ``build123d``, and ``PyVista + Meshio + SciPy + Matplotlib``) and link its interpreter straight into **Preferences**. If a required runtime dependency (such as Gmsh, OpenMC, or a Python CAD package) is missing when running a pipeline step, ``meshx-gui`` prompts you to open setup or choose an existing interpreter.

Keyboard Shortcuts
------------------

.. list-table::
   :header-rows: 1
   :widths: 28 72

   * - Shortcut
     - Action
   * - ``Ctrl+1`` / ``Ctrl+2``
     - Switch between ``DAGMC`` and ``FEM`` workbenches
   * - ``Ctrl+I`` / ``Ctrl+O`` / ``Ctrl+S``
     - Import CAD/Mesh/Script / Open ``.meshx`` Project / Save ``.meshx`` Project
   * - ``Ctrl+E``
     - Export DAGMC ``.h5m`` (Preflight Checklist & Mesh Settings)
   * - ``Ctrl+Z`` / ``Ctrl+Shift+Z``
     - Undo / Redo metadata changes
   * - ``Ctrl+A`` / ``Esc``
     - Select All Volumes / Clear Selection
   * - ``Ctrl+B`` / ``Ctrl+F`` / ``F12``
     - Toggle Explorer / Focus Search / Toggle Console & Script Dock
   * - ``F5`` / ``F7``
     - Run All Pipeline / Verify Watertightness
   * - ``V`` / ``S`` / ``C`` / ``M``
     - Pick Volume / Pick Surface / Pick Edge (Curve) / 3D Measure Tool
   * - ``F`` / ``1`` / ``3`` / ``7`` / ``5``
     - Fit View / Front (``-Y``) / Right (``+X``) / Top (``+Z``) / Ortho
   * - ``W`` / ``X`` / ``T`` / ``G``
     - Wireframe / X-Ray / Volume Edges / Ground Grid
   * - ``H`` / ``Shift+H`` / ``I`` / ``Del``
     - Hide Selected / Show All / Isolate Selected / Delete Selected
