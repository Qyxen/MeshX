// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/api/c_api.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "cad2dagmc/api/project.hpp"

struct c2d_project {
  cad2dagmc::api::Project proj;
  std::string last_error;

  explicit c2d_project(cad2dagmc::LengthUnit u) : proj(u) {}
};

namespace {

int record_status(c2d_project* p, const cad2dagmc::Status& st) {
  if (st.is_ok()) {
    p->last_error.clear();
    return 0;
  }
  p->last_error = st.error().message;
  return 1;
}

void copy_str(const std::string& src, char* dst, size_t cap) {
  if (!dst || cap == 0) return;
  const size_t n = std::min(cap - 1, src.size());
  std::memcpy(dst, src.data(), n);
  dst[n] = '\0';
}

void fill_verify(const cad2dagmc::api::VerifySummary& s, c2d_verify_result* out) {
  if (!out) return;
  out->passed = s.passed ? 1 : 0;
  out->watertight = s.watertight ? 1 : 0;
  out->total_volumes = s.total_volumes;
  out->total_surfaces = s.total_surfaces;
  out->total_triangles = s.total_triangles;
  out->total_open_edges = s.total_open_edges;
  out->total_ray_leaks = s.total_ray_leaks;
  out->total_faceted_overlaps = s.total_faceted_overlaps;
}

}  // namespace

extern "C" {

c2d_project* c2d_project_new(const char* working_unit) {
  const auto u = working_unit
                     ? cad2dagmc::parse_unit(working_unit).value_or(
                           cad2dagmc::LengthUnit::Centimeter)
                     : cad2dagmc::LengthUnit::Centimeter;
  return new c2d_project(u);
}

void c2d_project_free(c2d_project* p) { delete p; }

const char* c2d_last_error(const c2d_project* p) {
  return p ? p->last_error.c_str() : "";
}

int c2d_import_cad(c2d_project* p, const char* filepath) {
  if (!p || !filepath) return 1;
  return record_status(p, p->proj.import_cad(filepath));
}

int c2d_import_brep(c2d_project* p, const char* data, size_t len) {
  if (!p || !data) return 1;
  return record_status(p, p->proj.import_brep_bytes(std::string_view(data, len)));
}

int c2d_import_brep_ex(c2d_project* p, const char* data, size_t len, const char* source_unit) {
  if (!p || !data) return 1;
  return record_status(
      p, p->proj.import_brep_bytes(std::string_view(data, len),
                                   source_unit ? source_unit : ""));
}

int c2d_rename_volume(c2d_project* p, uint32_t volume_id, const char* new_name) {
  if (!p || !new_name) return 1;
  return p->proj.rename_volume(volume_id, new_name) ? 0 : 1;
}

int c2d_set_volume_color(c2d_project* p, uint32_t volume_id, float r, float g, float b) {
  if (!p) return 1;
  return p->proj.set_volume_color(volume_id, cad2dagmc::Rgb{r, g, b}) ? 0 : 1;
}

int c2d_heal(c2d_project* p, double tolerance, int unify_faces) {
  if (!p) return 1;
  return record_status(p, p->proj.heal(tolerance, unify_faces != 0));
}

int c2d_imprint(c2d_project* p, double fuzzy, const char* overlaps_policy) {
  if (!p) return 1;
  return record_status(
      p, p->proj.imprint(fuzzy, overlaps_policy ? overlaps_policy : "error"));
}

size_t c2d_assign_from_cad_names(c2d_project* p) {
  return p ? p->proj.assign_from_cad_names() : 0;
}

size_t c2d_assign_material_glob(c2d_project* p,
                                const char* pattern,
                                const char* material,
                                int overwrite) {
  if (!p || !pattern || !material) return 0;
  return p->proj.assign_material_by_glob(pattern, material, overwrite != 0);
}

size_t c2d_assign_material_ids(c2d_project* p,
                               const uint32_t* ids,
                               size_t count,
                               const char* material,
                               int overwrite) {
  if (!p || !ids || !material) return 0;
  std::vector<uint32_t> vec(ids, ids + count);
  return p->proj.assign_material(vec, material, overwrite != 0);
}

size_t c2d_assign_bc_plane(c2d_project* p,
                           double px, double py, double pz,
                           double nx, double ny, double nz,
                           const char* kind,
                           double tol) {
  if (!p || !kind) return 0;
  return p->proj.assign_bc_by_plane({px, py, pz}, {nx, ny, nz}, kind, tol);
}

void c2d_enable_graveyard(c2d_project* p,
                          double margin_fraction,
                          double margin_abs,
                          double thickness) {
  if (p) p->proj.enable_graveyard(margin_fraction, margin_abs, thickness);
}

int c2d_facet(c2d_project* p, double deflection, double angular_deg) {
  if (!p) return 1;
  return record_status(p, p->proj.facet(deflection, angular_deg));
}

int c2d_facet_with_mesher(c2d_project* p,
                          double deflection,
                          double angular_deg,
                          double min_size,
                          double max_size,
                          const char* mesher) {
  return c2d_facet_mesh(p, deflection, angular_deg, min_size, max_size, mesher, 0);
}

int c2d_facet_mesh(c2d_project* p,
                   double deflection,
                   double angular_deg,
                   double min_size,
                   double max_size,
                   const char* mesher,
                   int volume_tets) {
  return c2d_facet_mesh_algo(p, deflection, angular_deg, min_size, max_size,
                             mesher, volume_tets, 5, 10);
}

int c2d_facet_mesh_algo(c2d_project* p,
                        double deflection,
                        double angular_deg,
                        double min_size,
                        double max_size,
                        const char* mesher,
                        int volume_tets,
                        int gmsh_algorithm_2d,
                        int gmsh_algorithm_3d) {
  if (!p) return 1;
  return record_status(
      p, p->proj.facet(deflection, angular_deg, {}, {}, min_size, max_size,
                       mesher ? mesher : "occt", volume_tets != 0,
                       gmsh_algorithm_2d, gmsh_algorithm_3d));
}

int c2d_is_gmsh_available(void) {
  return cad2dagmc::api::is_gmsh_backend_available() ? 1 : 0;
}

size_t c2d_tet_count(const c2d_project* p) {
  return p ? p->proj.tetrahedra_count() : 0;
}

int c2d_verify(c2d_project* p,
               size_t ray_samples,
               size_t overlap_samples,
               int require_materials,
               c2d_verify_result* out) {
  if (!p) return 1;
  auto res = p->proj.verify(ray_samples, overlap_samples, require_materials != 0);
  if (res.is_err()) {
    p->last_error = res.error().message;
    return 1;
  }
  p->last_error.clear();
  fill_verify(res.value(), out);
  return 0;
}

int c2d_export_dagmc(c2d_project* p,
                     const char* h5m_path,
                     const char* vtk_path,
                     const char* report_json_path) {
  return c2d_export_dagmc_ex(p, h5m_path, vtk_path, report_json_path, nullptr);
}

int c2d_export_dagmc_ex(c2d_project* p,
                        const char* h5m_path,
                        const char* vtk_path,
                        const char* report_json_path,
                        const char* msh_path) {
  if (!p) return 1;
  return record_status(
      p, p->proj.export_dagmc(h5m_path ? h5m_path : "",
                              vtk_path ? vtk_path : "",
                              report_json_path ? report_json_path : "",
                              msh_path ? msh_path : ""));
}

int c2d_export_tet_h5m(c2d_project* p, const char* tet_h5m_path) {
  if (!p) return 1;
  return record_status(p, p->proj.export_dagmc("", "", "", "", tet_h5m_path ? tet_h5m_path : ""));
}

size_t c2d_volume_count(const c2d_project* p) {
  return p ? p->proj.volumes().size() : 0;
}

int c2d_volume_info(const c2d_project* p,
                    size_t index,
                    uint32_t* out_id,
                    char* name_buf, size_t name_cap,
                    char* mat_buf, size_t mat_cap,
                    double* out_volume) {
  if (!p) return 1;
  const auto vols = p->proj.volumes();
  if (index >= vols.size()) return 1;
  const auto& v = vols[index];
  if (out_id) *out_id = v.id;
  copy_str(v.name, name_buf, name_cap);
  copy_str(v.material, mat_buf, mat_cap);
  if (out_volume) *out_volume = v.volume;
  return 0;
}

void c2d_mesh_counts(const c2d_project* p,
                     size_t* out_nodes,
                     size_t* out_tris) {
  if (!p) return;
  const auto buf = p->proj.mesh_buffer();
  if (out_nodes) *out_nodes = buf.nodes.size();
  if (out_tris) *out_tris = buf.triangles.size();
}

int c2d_mesh_copy(const c2d_project* p,
                  double* nodes_xyz,
                  uint32_t* tri_indices) {
  if (!p || !nodes_xyz || !tri_indices) return 1;
  const auto buf = p->proj.mesh_buffer();
  for (size_t i = 0; i < buf.nodes.size(); ++i) {
    nodes_xyz[i * 3 + 0] = buf.nodes[i].x;
    nodes_xyz[i * 3 + 1] = buf.nodes[i].y;
    nodes_xyz[i * 3 + 2] = buf.nodes[i].z;
  }
  for (size_t i = 0; i < buf.triangles.size(); ++i) {
    tri_indices[i * 3 + 0] = buf.triangles[i][0];
    tri_indices[i * 3 + 1] = buf.triangles[i][1];
    tri_indices[i * 3 + 2] = buf.triangles[i][2];
  }
  return 0;
}

int c2d_verify_h5m(const char* h5m_path,
                   size_t ray_samples,
                   const char* report_json_path,
                   c2d_verify_result* out) {
  if (!h5m_path) return 1;
  auto res = cad2dagmc::api::verify_h5m_file(
      h5m_path, ray_samples, report_json_path ? report_json_path : "");
  if (res.is_err()) return 1;
  fill_verify(res.value(), out);
  return 0;
}

int c2d_retag_h5m(const char* in_path,
                  const char* out_path,
                  const char* old_mat,
                  const char* new_mat) {
  if (!in_path || !out_path || !old_mat || !new_mat) return 1;
  std::map<std::string, std::string> renames = {{old_mat, new_mat}};
  return cad2dagmc::api::retag_h5m_file(in_path, out_path, renames, {}).is_ok()
             ? 0
             : 1;
}

int c2d_run_recipe_file(const char* recipe_path, c2d_verify_result* out) {
  if (!recipe_path) return 1;
  auto r = cad2dagmc::api::load_recipe_file(recipe_path);
  if (r.is_err()) return 1;
  auto v = cad2dagmc::api::run_recipe(r.value());
  if (v.is_err()) return 1;
  fill_verify(v.value(), out);
  return 0;
}

}  // extern "C"
