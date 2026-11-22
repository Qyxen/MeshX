// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "cad2dagmc/core/math.hpp"
#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/facet/faceted_model.hpp"
#include "cad2dagmc/facet/faceting.hpp"
#include "cad2dagmc/geom/model.hpp"

namespace cad2dagmc {

struct GmshSurfaceEntity {
  int tag = 0;
  int phys_tag = 0;
  BBox bbox;
  std::vector<std::array<std::uint32_t, 3>> tris;
};

struct GmshVolumeEntity {
  int tag = 0;
  int phys_tag = 0;
  BBox bbox;
  std::vector<int> surface_tags;  // Unsigned Gmsh surface entity tags
  std::vector<std::array<std::uint32_t, 4>> tets;
};

struct GmshMshData {
  std::vector<Vec3> nodes;
  std::vector<GmshSurfaceEntity> surfaces;
  std::vector<GmshVolumeEntity> volumes;
  std::unordered_map<int, std::string> phys_names_2d;
  std::unordered_map<int, std::string> phys_names_3d;
};

// Locate external Gmsh executable (CAD2DAGMC_GMSH_BIN, standard paths, PATH).
std::string find_gmsh_executable();
bool is_gmsh_available();

// Build a deterministic .geo driver for an exported OpenCASCADE .brep file.
std::string build_gmsh_geo_script(const std::string& brep_filename,
                                  const std::string& msh_filename,
                                  const geom::Model& model,
                                  const FacetingSpec& spec,
                                  bool safe_fallback = false);

// Parse ASCII Gmsh .msh v4.1 ($Entities, $Nodes, $Elements triangles).
Result<GmshMshData> parse_gmsh_msh4(std::string_view msh_path);

// Map parsed Gmsh entities back onto geom::Model persistent volumes/surfaces.
Result<FacetModel> build_facet_model_from_gmsh_msh(const geom::Model& model,
                                                   const GmshMshData& msh);

// Run Gmsh CLI subprocess on an OpenCASCADE B-Rep compound.
Result<FacetModel> facet_gmsh_subprocess(const geom::Model& model,
                                         const FacetingSpec& spec);

// Export a FacetModel to Gmsh .msh v4.1 (ASCII or binary; optionally omitting existing tets).
Status write_facet_model_msh(
    const FacetModel& mesh,
    std::string_view filepath,
    bool include_tets = true,
    const std::vector<std::pair<int, std::string>>& extra_phys_surfs = {},
    const std::unordered_map<std::size_t, int>& surf_phys_tag = {},
    bool binary = false);

// Remesh a discrete FacetModel (e.g. imported .h5m/.stl/.msh) using Gmsh.
Result<FacetModel> remesh_facet_model_gmsh(const FacetModel& in_mesh,
                                           const FacetingSpec& spec);

// Shared internal Gmsh subprocess & sizing helpers for CAD and discrete pipelines.
namespace detail {
int resolve_gmsh_threads(const FacetingSpec& spec);
double bbox_max_corner_diff(const BBox& a, const BBox& b);
std::vector<Vec3> compact_referenced_nodes(const std::vector<Vec3>& raw_nodes,
                                           std::vector<FacetSurface>& surfaces,
                                           std::vector<FacetVolume>& volumes);
Status run_gmsh_process(const std::string& gmsh_bin,
                        const std::filesystem::path& work_dir,
                        const std::filesystem::path& geo_path,
                        int num_threads,
                        const CancelToken& cancel,
                        std::string& out_log);
void append_gmsh_sizing_and_solve(
    std::ostringstream& out,
    const BBox& model_bbox,
    const FacetingSpec& spec,
    const std::vector<std::pair<BBox, FacetingOverride>>& box_overrides,
    bool safe_fallback,
    bool with_curvature,
    const std::string& msh_filename);
}  // namespace detail

}  // namespace cad2dagmc
