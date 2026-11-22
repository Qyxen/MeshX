// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Opaque handle to meshx::api::Project.
typedef struct meshx_project meshx_project;

meshx_project* meshx_project_new(const char* working_unit);
void meshx_project_free(meshx_project* p);
const char* meshx_last_error(const meshx_project* p);

int meshx_import_cad(meshx_project* p, const char* filepath);
int meshx_import_brep(meshx_project* p, const char* data, size_t len);
int meshx_import_brep_ex(meshx_project* p, const char* data, size_t len, const char* source_unit);
int meshx_rename_volume(meshx_project* p, uint32_t volume_id, const char* new_name);
int meshx_set_volume_color(meshx_project* p, uint32_t volume_id, float r, float g, float b);
int meshx_heal(meshx_project* p, double tolerance, int unify_faces);
int meshx_imprint(meshx_project* p, double fuzzy, const char* overlaps_policy);

size_t meshx_assign_from_cad_names(meshx_project* p);
size_t meshx_assign_material_glob(meshx_project* p,
                                const char* pattern,
                                const char* material,
                                int overwrite);
size_t meshx_assign_material_ids(meshx_project* p,
                               const uint32_t* ids,
                               size_t count,
                               const char* material,
                               int overwrite);
size_t meshx_assign_bc_plane(meshx_project* p,
                           double px, double py, double pz,
                           double nx, double ny, double nz,
                           const char* kind,
                           double tol);
void meshx_enable_graveyard(meshx_project* p,
                          double margin_fraction,
                          double margin_abs,
                          double thickness);

int meshx_facet(meshx_project* p, double deflection, double angular_deg);
int meshx_facet_with_mesher(meshx_project* p,
                          double deflection,
                          double angular_deg,
                          double min_size,
                          double max_size,
                          const char* mesher);
int meshx_facet_mesh(meshx_project* p,
                   double deflection,
                   double angular_deg,
                   double min_size,
                   double max_size,
                   const char* mesher,
                   int volume_tets);
int meshx_facet_mesh_algo(meshx_project* p,
                        double deflection,
                        double angular_deg,
                        double min_size,
                        double max_size,
                        const char* mesher,
                        int volume_tets,
                        int gmsh_algorithm_2d,
                        int gmsh_algorithm_3d);
int meshx_is_gmsh_available(void);
size_t meshx_tet_count(const meshx_project* p);

typedef struct meshx_verify_result {
  int passed;
  int watertight;
  size_t total_volumes;
  size_t total_surfaces;
  size_t total_triangles;
  size_t total_open_edges;
  size_t total_ray_leaks;
  size_t total_faceted_overlaps;
} meshx_verify_result;

int meshx_verify(meshx_project* p,
               size_t ray_samples,
               size_t overlap_samples,
               int require_materials,
               meshx_verify_result* out);

int meshx_export_dagmc(meshx_project* p,
                     const char* h5m_path,
                     const char* vtk_path,
                     const char* report_json_path);
int meshx_export_dagmc_ex(meshx_project* p,
                        const char* h5m_path,
                        const char* vtk_path,
                        const char* report_json_path,
                        const char* msh_path);
int meshx_export_tet_h5m(meshx_project* p, const char* tet_h5m_path);

// Queries
size_t meshx_volume_count(const meshx_project* p);
int meshx_volume_info(const meshx_project* p,
                    size_t index,
                    uint32_t* out_id,
                    char* name_buf, size_t name_cap,
                    char* mat_buf, size_t mat_cap,
                    double* out_volume);

void meshx_mesh_counts(const meshx_project* p,
                     size_t* out_nodes,
                     size_t* out_tris);
int meshx_mesh_copy(const meshx_project* p,
                  double* nodes_xyz,
                  uint32_t* tri_indices);

// Standalone H5M helpers
int meshx_verify_h5m(const char* h5m_path,
                   size_t ray_samples,
                   const char* report_json_path,
                   meshx_verify_result* out);
int meshx_retag_h5m(const char* in_path,
                  const char* out_path,
                  const char* old_mat,
                  const char* new_mat);
int meshx_run_recipe_file(const char* recipe_path, meshx_verify_result* out);

#ifdef __cplusplus
}
#endif
