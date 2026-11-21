// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <string_view>

#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/dagmc/dagmc_model.hpp"

namespace cad2dagmc {

// Write a ParaView-compatible ASCII VTK file (PolyData for surface-only,
// UnstructuredGrid with triangles + volume tetrahedra when tets are present).
Status write_vtk(const DagmcModel& model, std::string_view filepath);

// Write a conformal Gmsh .msh v4.1 ASCII mesh (2D boundary triangles + 3D volume tets)
// sharing boundary node coordinates 1-to-1 with the DAGMC .h5m surface mesh.
Status write_gmsh_msh(const DagmcModel& model, std::string_view filepath);

// Write a single volume's outward-oriented triangle shell as a binary STL file.
Status write_volume_stl(const FacetModel& mesh,
                        std::uint32_t vol_idx,
                        std::string_view filepath);

}  // namespace cad2dagmc
