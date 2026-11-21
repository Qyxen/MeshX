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

# Workaround for Debian/Ubuntu OCCT packages that list libtbb.so in OCCT target
# INTERFACE_LINK_LIBRARIES even when only libtbb.so.12 (runtime) is installed.
foreach(_occt_tgt IN LISTS OpenCASCADE_LIBRARIES)
  if(TARGET ${_occt_tgt})
    get_target_property(_libs ${_occt_tgt} INTERFACE_LINK_LIBRARIES)
    if(_libs)
      set(_cleaned_libs "")
      foreach(_lib IN LISTS _libs)
        if(NOT (_lib MATCHES "libtbb.*\\.so$" AND NOT EXISTS "${_lib}"))
          list(APPEND _cleaned_libs "${_lib}")
        endif()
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

# OCCT-first geometry model, queries, and persistence (depends on core + OCCT)
add_library(cad2dagmc_geom STATIC
  src/geom/model.cpp
  src/geom/queries.cpp
  src/geom/persistence.cpp
)
add_library(cad2dagmc::geom ALIAS cad2dagmc_geom)
target_include_directories(cad2dagmc_geom SYSTEM PUBLIC ${OpenCASCADE_INCLUDE_DIR})
target_link_libraries(cad2dagmc_geom
  PUBLIC cad2dagmc::core
  PRIVATE TKernel TKMath TKBRep TKG2d TKG3d TKGeomBase TKGeomAlgo TKTopAlgo cad2dagmc_warnings
)

# Shared-edge watertight OCCT faceting (depends on geom + OCCT)
add_library(cad2dagmc_facet STATIC
  src/facet/faceted_model.cpp
  src/facet/shared_edge_facet.cpp
)
add_library(cad2dagmc::facet ALIAS cad2dagmc_facet)
target_include_directories(cad2dagmc_facet SYSTEM PUBLIC ${OpenCASCADE_INCLUDE_DIR})
target_link_libraries(cad2dagmc_facet
  PUBLIC cad2dagmc::geom
  PRIVATE TKernel TKMath TKBRep TKG2d TKG3d TKGeomBase TKTopAlgo TKMesh cad2dagmc_warnings
)

# DAGMC data model + native HDF5 writer (depends on facet + HDF5)
add_library(cad2dagmc_dagmc STATIC
  src/dagmc/dagmc_model.cpp
  src/dagmc/h5m_writer.cpp
)
add_library(cad2dagmc::dagmc ALIAS cad2dagmc_dagmc)
target_link_libraries(cad2dagmc_dagmc
  PUBLIC cad2dagmc::facet
  PRIVATE HDF5::HDF5 cad2dagmc_warnings
)

if(CAD2DAGMC_WITH_MOAB)
  find_package(MOAB REQUIRED)
endif()

if(CAD2DAGMC_WITH_GUI)
  find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGLWidgets)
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
