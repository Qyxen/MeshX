// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "cad2dagmc/core/math.hpp"
#include "cad2dagmc/core/progress.hpp"
#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/core/units.hpp"

namespace cad2dagmc::api {

struct VolumeSummary {
  std::uint32_t id = 0;
  std::string name;
  std::string material;
  Rgb color;
  double volume = 0.0;
  BBox bbox;
};

struct SurfaceSummary {
  std::uint32_t id = 0;
  std::uint32_t fwd_vol = 0;
  std::uint32_t rev_vol = 0;
  double area = 0.0;
  std::string bc;
};

struct IssueSummary {
  std::string severity;
  std::string code;
  std::uint32_t entity_id = 0;
  Vec3 location;
  std::string message;
};

struct VerifySummary {
  bool passed = false;
  bool watertight = false;
  std::size_t total_volumes = 0;
  std::size_t total_surfaces = 0;
  std::size_t total_triangles = 0;
  std::size_t total_open_edges = 0;
  std::size_t total_ray_leaks = 0;
  std::size_t total_faceted_overlaps = 0;
  std::string text_report;
  std::vector<IssueSummary> issues;
};

struct OpenmcVolumeSummary {
  std::string material;
  double volume_cm3 = 0.0;
  double uncertainty_cm3 = 0.0;
};

struct OpenmcVerifySummary {
  bool openmc_available = false;
  bool passed = false;
  std::string openmc_version;
  std::string python_used;
  std::size_t particles_simulated = 0;
  std::size_t lost_particles = 0;
  std::vector<OpenmcVolumeSummary> volumes;
  std::vector<IssueSummary> issues;
  std::string text_report;
};

struct MeshSizeOverride {
  double min_size = 0.0;
  double max_size = 0.0;
};

struct DiagnosticMarker {
  Vec3 position;
  std::uint8_t kind = 0;  // 0=open_edge, 1=ray_leak, 2=overlap
  std::uint32_t entity_id = 0;
};

// Plain triangle mesh buffer for Python NumPy interop and the Qt6 3D viewport.
struct MeshBuffer {
  std::vector<Vec3> nodes;
  std::vector<std::array<std::uint32_t, 3>> triangles;
  std::vector<std::uint32_t> tri_volume_ids;
  std::vector<std::uint32_t> tri_surface_ids;
  std::vector<std::pair<Vec3, Vec3>> open_edges;
  std::set<std::uint32_t> issue_volume_ids;
  std::set<std::uint32_t> overlap_volume_ids;
  std::vector<DiagnosticMarker> issue_markers;
};

// Single facade used by CLI, Python, and GUI (ADR-7).
// No OCCT or HDF5 types ever cross this header.
class Project {
 public:
  explicit Project(LengthUnit working_unit = LengthUnit::Centimeter);
  ~Project();
  Project(Project&&) noexcept;
  Project& operator=(Project&&) noexcept;

  // Pipeline steps
  Status import_cad(std::string_view filepath);
  Status import_brep_bytes(std::string_view brep_data, std::string_view source_unit = "");
  Status import_python_script(std::string_view script_path,
                              std::string_view python_executable = "",
                              std::string_view target_name = "",
                              std::string_view source_unit = "",
                              ProgressSink progress = {},
                              CancelToken cancel = {},
                              std::string* out_log = nullptr);
  Status heal(double tolerance = 1e-6, bool unify_faces = false);
  Status imprint(double fuzzy = 0.0,
                 std::string_view overlaps_policy = "error",
                 ProgressSink progress = {},
                 CancelToken cancel = {});

  // Materials, BCs, and Graveyard
  std::size_t assign_from_cad_names();
  std::size_t assign_material_by_glob(std::string_view pattern,
                                      std::string_view material,
                                      bool overwrite = true);
  std::size_t assign_material_by_color(Rgb color,
                                       std::string_view material,
                                       float tol = 0.05f,
                                       bool overwrite = true);
  std::size_t assign_material(const std::vector<std::uint32_t>& volume_ids,
                              std::string_view material,
                              bool overwrite = true);
  bool rename_volume(std::uint32_t volume_id, std::string_view new_name);
  bool set_volume_color(std::uint32_t volume_id, Rgb color);
  std::size_t set_surface_bc(const std::vector<std::uint32_t>& surface_ids,
                             std::string_view kind);
  std::vector<std::uint32_t> unassigned_volumes() const;
  std::size_t assign_bc_by_plane(Vec3 point,
                                 Vec3 normal,
                                 std::string_view kind,
                                 double tol = 1e-4);
  void enable_graveyard(double margin_fraction = 0.20,
                        double margin_abs = 0.0,
                        double thickness = 5.0);
  void disable_graveyard();

  // Local per-volume / per-surface mesh size overrides (0 = inherit global)
  void set_volume_mesh_size(std::uint32_t volume_id, double min_size, double max_size);
  void set_surface_mesh_size(std::uint32_t surface_id, double min_size, double max_size);
  void clear_mesh_size_overrides();
  std::map<std::uint32_t, MeshSizeOverride> volume_mesh_sizes() const;
  std::map<std::uint32_t, MeshSizeOverride> surface_mesh_sizes() const;

  // Faceting, verification, export, and persistence
  Status facet(double deflection = 0.0,
               double angular_deg = 15.0,
               ProgressSink progress = {},
               CancelToken cancel = {},
               double min_mesh_size = 0.0,
               double max_mesh_size = 0.0,
               std::string_view mesher = "occt",
               bool volume_tets = false,
               int gmsh_algorithm_2d = 5,
               int gmsh_algorithm_3d = 10);
  Result<VerifySummary> verify(std::size_t ray_samples = 1000,
                               std::size_t overlap_samples = 500,
                               bool require_materials = true);
  Result<OpenmcVerifySummary> verify_openmc(std::size_t particles = 10000,
                                            std::size_t volume_samples = 50000,
                                            std::string_view python_hint = "",
                                            ProgressSink progress = {},
                                            CancelToken cancel = {});
  Status export_dagmc(std::string_view h5m_path,
                      std::string_view vtk_path = "",
                      std::string_view report_json_path = "",
                      std::string_view msh_path = "",
                      std::string_view tet_h5m_path = "");

  Status save(std::string_view project_dir) const;
  Status load(std::string_view project_dir);

  // Queries (plain data only)
  std::vector<VolumeSummary> volumes() const;
  std::vector<SurfaceSummary> surfaces() const;
  BBox bbox() const;
  MeshBuffer mesh_buffer() const;
  bool has_geometry() const;
  bool has_facets() const;
  std::size_t tetrahedra_count() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Declarative pipeline recipe (Step 9.2, ADR-8)
struct Recipe {
  std::string units = "cm";
  std::string input_file;
  bool do_heal = true;
  double heal_tol = 1e-6;
  bool do_imprint = true;
  double imprint_fuzzy = 0.0;
  std::string overlaps = "error";
  std::vector<std::pair<std::string, std::string>> material_globs;
  bool add_graveyard = false;
  double graveyard_margin = 0.20;
  double graveyard_thickness = 5.0;
  double deflection = 0.0;
  double angular_deg = 15.0;
  std::string mesher = "occt";
  int gmsh_algorithm_2d = 5;
  int gmsh_algorithm_3d = 10;
  bool volume_tets = false;
  std::size_t ray_samples = 1000;
  std::string output_h5m;
  std::string output_vtk;
  std::string output_msh;
  std::string output_tet_h5m;
  std::string output_report_json;
};

bool is_gmsh_backend_available();
bool is_openmc_validator_available(std::string_view python_hint = "");

Result<Recipe> load_recipe_file(std::string_view filepath);
Status save_recipe_file(const Recipe& recipe, std::string_view filepath);
Result<VerifySummary> run_recipe(const Recipe& recipe,
                                 ProgressSink progress = {},
                                 CancelToken cancel = {});

// Standalone H5M verify and retag helpers for CLI/Python
Result<VerifySummary> verify_h5m_file(std::string_view h5m_path,
                                      std::size_t ray_samples = 1000,
                                      std::string_view report_json_path = "");
Result<OpenmcVerifySummary> verify_h5m_openmc(std::string_view h5m_path,
                                              std::size_t particles = 10000,
                                              std::size_t volume_samples = 50000,
                                              std::string_view python_hint = "");
Status retag_h5m_file(std::string_view in_path,
                      std::string_view out_path,
                      const std::map<std::string, std::string>& rename_materials,
                      const std::map<std::uint32_t, std::string>& volume_materials);

}  // namespace cad2dagmc::api
