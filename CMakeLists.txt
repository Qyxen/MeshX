# SPDX-License-Identifier: BSD-3-Clause
cmake_minimum_required(VERSION 3.22)
project(cad2dagmc VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(CAD2DAGMC_WITH_GUI    "Build Qt6 desktop GUI"            OFF)
option(CAD2DAGMC_WITH_PYTHON "Build Python bindings (nanobind)" OFF)
option(CAD2DAGMC_WITH_MOAB   "Enable optional MOAB H5M backend" OFF)
option(CAD2DAGMC_BUILD_TESTS "Build unit and integration tests" ON)

# Required core external dependencies (verified via CONFIG/Find modules)
find_package(OpenCASCADE CONFIG REQUIRED)
find_package(HDF5 REQUIRED COMPONENTS C)
find_package(nlohmann_json QUIET)

# Workaround for Debian/Ubuntu OCCT packages that list optional dev libs
# (libtbb.so, fontconfig) in INTERFACE_LINK_LIBRARIES when only runtime libs exist.
foreach(_occt_tgt IN LISTS OpenCASCADE_LIBRARIES)
  if(TARGET ${_occt_tgt})
    get_target_property(_libs ${_occt_tgt} INTERFACE_LINK_LIBRARIES)
    if(_libs)
      set(_cleaned_libs "")
      foreach(_lib IN LISTS _libs)
        if(_lib MATCHES "libtbb.*\\.so$" AND NOT EXISTS "${_lib}")
          continue()
        endif()
        if(_lib STREQUAL "fontconfig" OR _lib STREQUAL "freetype" OR _lib STREQUAL "X11")
          continue()
        endif()
        list(APPEND _cleaned_libs "${_lib}")
      endforeach()
      set_target_properties(${_occt_tgt} PROPERTIES INTERFACE_LINK_LIBRARIES "${_cleaned_libs}")
    endif()
  endif()
endforeach()

# Compiler warning flags (kept simple and portable)
add_library(cad2dagmc_warnings INTERFACE)
if(MSVC)
  target_compile_options(cad2dagmc_warnings INTERFACE /W4)
else()
  target_compile_options(cad2dagmc_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Core library (no OCCT / HDF5 dependency)
add_library(cad2dagmc_core STATIC
  src/core/logger.cpp
  src/core/bvh.cpp
)
add_library(cad2dagmc::core ALIAS cad2dagmc_core)
target_include_directories(cad2dagmc_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)
target_link_libraries(cad2dagmc_core PRIVATE cad2dagmc_warnings)

# OCCT-first geometry model, import, healing, imprint, queries, and persistence
add_library(cad2dagmc_geom STATIC
  src/geom/model.cpp
  src/geom/queries.cpp
  src/geom/persistence.cpp
  src/geom/cad_import.cpp
  src/geom/healer.cpp
  src/geom/imprint.cpp
)
add_library(cad2dagmc::geom ALIAS cad2dagmc_geom)
target_include_directories(cad2dagmc_geom SYSTEM PUBLIC ${OpenCASCADE_INCLUDE_DIR})
target_link_libraries(cad2dagmc_geom
  PUBLIC cad2dagmc::core
  PRIVATE
    TKernel TKMath TKBRep TKG2d TKG3d TKGeomBase TKGeomAlgo TKTopAlgo TKBO TKBool TKShHealing
    TKCDF TKLCAF TKCAF TKXCAF TKXSBase TKSTEPBase TKSTEPAttr TKSTEP209 TKSTEP
    TKXDESTEP TKIGES TKXDEIGES
    cad2dagmc_warnings
)

# Shared-edge watertight OCCT faceting + Gmsh backend + faceted file import
add_library(cad2dagmc_facet STATIC
  src/facet/faceted_model.cpp
  src/facet/shared_edge_facet.cpp
  src/facet/gmsh_facet.cpp
  src/facet/gmsh_msh_io.cpp
  src/facet/facet_import.cpp
  src/facet/faceting.cpp
)
add_library(cad2dagmc::facet ALIAS cad2dagmc_facet)
target_include_directories(cad2dagmc_facet SYSTEM PUBLIC ${OpenCASCADE_INCLUDE_DIR})
target_link_libraries(cad2dagmc_facet
  PUBLIC cad2dagmc::geom
  PRIVATE TKernel TKMath TKBRep TKG2d TKG3d TKGeomBase TKTopAlgo TKMesh cad2dagmc_warnings
)

# DAGMC data model, materials/BCs/graveyard, H5M reader/writer, companion I/O
add_library(cad2dagmc_dagmc STATIC
  src/dagmc/dagmc_model.cpp
  src/dagmc/materials.cpp
  src/dagmc/h5m_writer.cpp
  src/dagmc/h5m_reader.cpp
  src/dagmc/companion_io.cpp
)
add_library(cad2dagmc::dagmc ALIAS cad2dagmc_dagmc)
target_link_libraries(cad2dagmc_dagmc
  PUBLIC cad2dagmc::facet
  PRIVATE TKernel TKMath TKBRep TKG3d TKGeomBase HDF5::HDF5 cad2dagmc_warnings
)

# Verification & reporting (watertight, orientation, ray-parity, overlaps, OpenMC)
add_library(cad2dagmc_verify STATIC
  src/verify/verify.cpp
  src/verify/openmc_verify.cpp
)
add_library(cad2dagmc::verify ALIAS cad2dagmc_verify)
target_link_libraries(cad2dagmc_verify
  PUBLIC cad2dagmc::dagmc
  PRIVATE cad2dagmc_warnings
)

# Facade API (OCCT handles never cross this boundary)
add_library(cad2dagmc_api STATIC
  src/api/inspect.cpp
  src/api/project.cpp
  src/api/python_cad.cpp
  src/api/python_cad_script.cpp
  src/api/recipe.cpp
)
add_library(cad2dagmc::api ALIAS cad2dagmc_api)
set_target_properties(cad2dagmc_api PROPERTIES POSITION_INDEPENDENT_CODE ON)
set_target_properties(cad2dagmc_core cad2dagmc_geom cad2dagmc_facet cad2dagmc_dagmc cad2dagmc_verify
  PROPERTIES POSITION_INDEPENDENT_CODE ON
)
target_link_libraries(cad2dagmc_api
  PUBLIC cad2dagmc::core
  PRIVATE cad2dagmc::verify cad2dagmc_warnings
)

# ABI-stable C shared library for Python (and any FFI)
add_library(cad2dagmc_c SHARED
  src/api/c_api.cpp
)
target_link_libraries(cad2dagmc_c PRIVATE cad2dagmc::api cad2dagmc_warnings)

# CLI executable (calls only cad2dagmc::api)
add_executable(cad2dagmc src/cli/main.cpp)
target_link_libraries(cad2dagmc PRIVATE cad2dagmc::api cad2dagmc_warnings)

# Toolkit-independent 3D camera / render helpers (depends only on core)
add_library(cad2dagmc_render STATIC
  src/render/camera.cpp
)
add_library(cad2dagmc::render ALIAS cad2dagmc_render)
target_link_libraries(cad2dagmc_render
  PUBLIC cad2dagmc::core
  PRIVATE cad2dagmc_warnings
)

if(CAD2DAGMC_WITH_MOAB)
  find_package(MOAB REQUIRED)
endif()

if(CAD2DAGMC_WITH_GUI)
  find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGLWidgets)
  set(CMAKE_AUTOMOC ON)
  set(CMAKE_AUTORCC ON)
  add_library(cad2dagmc_gui_lib STATIC
    resources/gui.qrc
    include/cad2dagmc/gui/app_state.hpp
    include/cad2dagmc/gui/design_tokens.hpp
    include/cad2dagmc/gui/icons.hpp
    include/cad2dagmc/gui/theme.hpp
    include/cad2dagmc/gui/ui_components.hpp
    include/cad2dagmc/gui/pipeline_state.hpp
    include/cad2dagmc/gui/pipeline_worker.hpp
    include/cad2dagmc/gui/project_snapshot.hpp
    include/cad2dagmc/gui/project_tree_model.hpp
    include/cad2dagmc/gui/collapsible_card.hpp
    include/cad2dagmc/gui/diagnostics_panel.hpp
    include/cad2dagmc/gui/materials_panel.hpp
    include/cad2dagmc/gui/properties_panel.hpp
    include/cad2dagmc/gui/command_dock.hpp
    include/cad2dagmc/gui/command_exec.hpp
    include/cad2dagmc/gui/viewport_hud.hpp
    include/cad2dagmc/gui/viewport_overlay.hpp
    include/cad2dagmc/gui/viewport_scene.hpp
    include/cad2dagmc/gui/viewport_widget.hpp
    include/cad2dagmc/gui/main_window.hpp
    src/gui/design_tokens.cpp
    src/gui/icons.cpp
    src/gui/theme.cpp
    src/gui/ui_components.cpp
    src/gui/project_tree_model.cpp
    src/gui/diagnostics_panel.cpp
    src/gui/materials_panel.cpp
    src/gui/properties_panel.cpp
    src/gui/command_dock.cpp
    src/gui/command_exec.cpp
    src/gui/viewport_hud.cpp
    src/gui/viewport_overlay.cpp
    src/gui/viewport_scene.cpp
    src/gui/viewport_input.cpp
    src/gui/viewport_widget.cpp
    src/gui/main_window_menus.cpp
    src/gui/main_window_docks.cpp
    src/gui/main_window_export.cpp
    src/gui/python_cad_ui.cpp
    src/gui/main_window.cpp
  )
  target_link_libraries(cad2dagmc_gui_lib
    PUBLIC cad2dagmc::api cad2dagmc::render Qt6::Widgets Qt6::OpenGLWidgets
    PRIVATE cad2dagmc_warnings
  )
  add_executable(cad2dagmc-gui src/gui/main.cpp)
  target_link_libraries(cad2dagmc-gui PRIVATE cad2dagmc_gui_lib cad2dagmc_warnings)
endif()

if(CAD2DAGMC_WITH_PYTHON)
  find_package(Python REQUIRED COMPONENTS Interpreter Development.Module)
  find_package(nanobind CONFIG REQUIRED)
endif()

if(CAD2DAGMC_BUILD_TESTS)
  enable_testing()
  find_package(Catch2 3 QUIET)
  add_subdirectory(tests)
endif()

# Benchmark binary (Phase 12.4)
add_executable(bench_pipeline benchmarks/bench_pipeline.cpp)
target_link_libraries(bench_pipeline
  PRIVATE cad2dagmc::verify TKPrim TKBRep TKMath TKernel cad2dagmc_warnings
)

# Install rules & native Ubuntu .deb packaging via CPack (ADR-4)
include(GNUInstallDirs)
install(TARGETS cad2dagmc cad2dagmc_c
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
if(CAD2DAGMC_WITH_GUI)
  install(TARGETS cad2dagmc-gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES packaging/deb/cad2dagmc.desktop
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications
  )
  install(FILES resources/icons/cad2dagmc.svg
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps
  )
endif()
install(DIRECTORY python/cad2dagmc
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/python3/dist-packages
)

set(CPACK_PACKAGE_NAME "cad2dagmc")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_CONTACT "approx-infinity")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Convert CAD geometry into watertight DAGMC .h5m models")
set(CPACK_GENERATOR "DEB")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "gmsh")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
include(CPack)
