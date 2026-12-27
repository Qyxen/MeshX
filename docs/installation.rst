Installation
============

MeshX targets zero-hassle native desktop/CLI usage on Linux as well as full scripted workflows in Python and Conda.

1. Native Ubuntu ``.deb`` Package (Recommended for End Users)
-------------------------------------------------------------

Download the prebuilt Ubuntu 24.04 or 26.04 (``amd64``) Debian package from `GitHub Releases <https://github.com/Qyxen/MeshX/releases>`_:

.. list-table::
   :header-rows: 1
   :widths: 16 24 60

   * - Version
     - Platform
     - Package Download
   * - ``0.1.0``
     - Ubuntu 24.04 (``amd64``)
     - `meshx_0.1.0-ubuntu24.04_amd64.deb <https://github.com/Qyxen/MeshX/releases/latest/download/meshx_0.1.0-ubuntu24.04_amd64.deb>`_
   * - ``0.1.0``
     - Ubuntu 26.04 (``amd64``)
     - `meshx_0.1.0-ubuntu26.04_amd64.deb <https://github.com/Qyxen/MeshX/releases/latest/download/meshx_0.1.0-ubuntu26.04_amd64.deb>`_

Install from the terminal (automatically resolves runtime OpenCASCADE, HDF5, Gmsh, and Qt6 dependencies — no Conda needed):

.. code-block:: bash

   # Ubuntu 24.04
   wget https://github.com/Qyxen/MeshX/releases/latest/download/meshx_0.1.0-ubuntu24.04_amd64.deb
   sudo apt install ./meshx_0.1.0-ubuntu24.04_amd64.deb

   # Ubuntu 26.04
   wget https://github.com/Qyxen/MeshX/releases/latest/download/meshx_0.1.0-ubuntu26.04_amd64.deb
   sudo apt install ./meshx_0.1.0-ubuntu26.04_amd64.deb

Or build the ``.deb`` package from source:

.. code-block:: bash

   cmake --preset gui
   cmake --build --preset gui -j"$(nproc)"
   cpack --config build/gui/CPackConfig.cmake -B build/pkg
   sudo apt install ./build/pkg/meshx_0.1.0_amd64.deb

This installs:

- ``meshx`` — headless CLI (``inspect``, ``convert``, ``run``, ``verify``, ``retag``)
- ``meshx-gui`` — Qt6 + OpenGL 3.3 desktop application + desktop launcher
- ``libmeshx_c.so`` — ABI-stable C library for Python (``import meshx``)
- ``meshx`` Python package under ``/usr/lib/python3/dist-packages/meshx``

2. Building from Source (CMake Presets)
---------------------------------------

System prerequisites on Ubuntu 24.04:

.. code-block:: bash

   sudo apt-get update
   sudo apt-get install -y \
     cmake ninja-build g++ \
     libocct-foundation-dev libocct-modeling-data-dev \
     libocct-modeling-algorithms-dev libocct-data-exchange-dev \
     libocct-ocaf-dev libhdf5-dev libnetcdf-dev catch2 nlohmann-json3-dev \
     qt6-base-dev libgl1-mesa-dev libglu1-mesa-dev gmsh

.. note::

   If you have an active Conda environment that ships its own compiler
   (``g++``) without ``occt`` (for example ``openmc-env``), deactivate it
   before running ``cmake --preset`` so CMake uses ``/usr/bin/g++`` and
   finds system ``/usr/lib/x86_64-linux-gnu/cmake/opencascade/``:

   .. code-block:: bash

      conda deactivate
      rm -rf build/gui   # only needed if a previous configure cached Conda's compiler
      cmake --preset gui && cmake --build --preset gui -j"$(nproc)"

Configure, build, and test using presets in ``CMakePresets.json``:

.. code-block:: bash

   # Headless Debug build + 14 test suites
   cmake --preset dev
   cmake --build --preset dev -j"$(nproc)"
   ctest --preset dev --output-on-failure

   # Release build with Qt6 Desktop GUI + 16 test suites
   cmake --preset gui
   cmake --build --preset gui -j"$(nproc)"
   ctest --test-dir build/gui --output-on-failure

Available CMake options:

.. list-table::
   :header-rows: 1
   :widths: 28 14 58

   * - Option
     - Default
     - Purpose
   * - ``MESHX_WITH_GUI``
     - ``OFF``
     - Build Qt6 OpenGL desktop GUI (``meshx-gui``) and widget tests
   * - ``MESHX_WITH_PYTHON``
     - ``OFF``
     - Enable nanobind extension detection (``ctypes`` wrapper builds automatically)
   * - ``MESHX_WITH_MOAB``
     - ``OFF``
     - Optional MOAB/DAGMC oracle integration
   * - ``MESHX_BUILD_TESTS``
     - ``ON``
     - Build C++, Python API, and GUI test suites

3. Python Package (``pip install``) & Optional Integrations
------------------------------------------------------------

Install ``meshx`` from a local checkout or GitHub. The PEP 517 backend
(``tools/pep517_backend.py``) supports both full C++ source builds via
``scikit-build-core`` and lightweight Python-only installs against an existing
``libmeshx_c.so`` (from the ``.deb`` package or a ``build/<preset>`` directory):

.. code-block:: bash

   # Build and bundle libmeshx_c.so + meshx CLI from source
   pip install .

   # Or directly from GitHub
   pip install "git+https://github.com/Qyxen/MeshX.git"

   # Editable developer install with optional CAD/NumPy extras
   pip install -e ".[all]"

   # Install only the Python package into an existing Conda/venv (e.g. openmc-dev)
   # reusing /usr/lib/libmeshx_c.so or build/<preset>/libmeshx_c.so
   pip install --no-deps --no-build-isolation -e .

   # Or force pure-Python mode even when OCCT -dev headers are installed
   MESHX_PURE_PYTHON=1 pip install --no-build-isolation -e .

.. note::

   When ``pip install`` compiles from source while a Conda environment without
   ``occt`` is active (such as ``openmc-env``), the build backend automatically
   uses ``/usr/bin/gcc`` and ``/usr/bin/g++`` with
   ``-DCMAKE_IGNORE_PREFIX_PATH=$CONDA_PREFIX`` so system OpenCASCADE, HDF5,
   and NetCDF libraries are linked cleanly without Conda toolchain conflicts.
   If ``occt`` *is* installed inside the active Conda environment, Conda's
   own toolchain and libraries are used instead.

Optional extras in ``pyproject.toml``:

- ``pip install ".[cadquery]"`` — CadQuery ``Workplane``, ``Shape``, and ``Assembly`` import
- ``pip install ".[paramak]"`` — Paramak ``Reactor``, ``tokamak_from_plasma``, and radial-build components
- ``pip install ".[build123d]"`` — build123d ``Shape``, ``Part``, and ``Compound`` import
- ``pip install ".[numpy]"`` — zero-copy ``Project.triangles()`` NumPy arrays
- External **ParaStell** (`svalinn/parastell <https://github.com/svalinn/parastell>`_) — in-memory ``from_parastell`` / ``from_parastell_yaml`` stellarator extraction (also installable via **Tools → Python & Conda Environment Setup...** in ``meshx-gui``)

4. Conda Developer / OpenMC Verification Environment
----------------------------------------------------

To run external DAGMC, ParaStell, and OpenMC transport verification locally, you can either use **Tools → Python & Conda Environment Setup...** inside ``meshx-gui`` (which installs required packages automatically and lets you toggle optional scientific packages, then links the target Python in **Edit → Preferences** so desktop launches need no manual ``conda activate``) or create the environment from the command line:

.. code-block:: bash

   conda env create -f environment.yml
   conda activate meshx
   cmake --preset dev && cmake --build --preset dev -j
   ctest --preset dev --output-on-failure

Environment variable overrides recognized at runtime:

- ``MESHX_LIB`` — explicit path to ``libmeshx_c.so``
- ``MESHX_PURE_PYTHON`` — set to ``1`` to force a pure-Python wheel/editable install reusing an existing ``libmeshx_c.so`` (``0`` forces CMake compilation)
- ``MESHX_CAD_PYTHON`` / ``MESHX_PYTHON`` — Python executable used by the GUI/CLI to execute ``.py`` CAD scripts
- ``MESHX_OPENMC_PYTHON`` — Python executable with ``openmc`` installed for ``verify_openmc``
- ``MESHX_GMSH_BIN`` — explicit path to the ``gmsh`` binary
- ``MESHX_GMSH_TIMEOUT_SEC`` — override opt-in Gmsh stall timeout in seconds (``0`` = disabled)
