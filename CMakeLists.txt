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
