// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Opaque handle to cad2dagmc::api::Project.
typedef struct c2d_project c2d_project;

c2d_project* c2d_project_new(const char* working_unit);
void c2d_project_free(c2d_project* p);
const char* c2d_last_error(const c2d_project* p);

int c2d_import_cad(c2d_project* p, const char* filepath);
int c2d_import_brep(c2d_project* p, const char* data, size_t len);
int c2d_import_brep_ex(c2d_project* p, const char* data, size_t len, const char* source_unit);
int c2d_rename_volume(c2d_project* p, uint32_t volume_id, const char* new_name);
int c2d_set_volume_color(c2d_project* p, uint32_t volume_id, float r, float g, float b);
int c2d_heal(c2d_project* p, double tolerance, int unify_faces);
int c2d_imprint(c2d_project* p, double fuzzy, const char* overlaps_policy);

size_t c2d_assign_from_cad_names(c2d_project* p);
size_t c2d_assign_material_glob(c2d_project* p,
                                const char* pattern,
                                const char* material,
                                int overwrite);
size_t c2d_assign_material_ids(c2d_project* p,
                               const uint32_t* ids,
                               size_t count,
                               const char* material,
                               int overwrite);
size_t c2d_assign_bc_plane(c2d_project* p,
                           double px, double py, double pz,
                           double nx, double ny, double nz,
                           const char* kind,
                           double tol);
void c2d_enable_graveyard(c2d_project* p,
                          double margin_fraction,
                          double margin_abs,
                          double thickness);

int c2d_facet(c2d_project* p, double deflection, double angular_deg);
int c2d_facet_with_mesher(c2d_project* p,
                          double deflection,
                          double angular_deg,
                          double min_size,
                          double max_size,
                          const char* mesher);
int c2d_facet_mesh(c2d_project* p,
                   double deflection,
                   double angular_deg,
                   double min_size,
                   double max_size,
                   const char* mesher,
                   int volume_tets);
int c2d_facet_mesh_algo(c2d_project* p,
                        double deflection,
                        double angular_deg,
                        double min_size,
                        double max_size,
                        const char* mesher,
                        int volume_tets,
                        int gmsh_algorithm_2d,
                        int gmsh_algorithm_3d);
int c2d_is_gmsh_available(void);
size_t c2d_tet_count(const c2d_project* p);

typedef struct c2d_verify_result {
  int passed;
  int watertight;
  size_t total_volumes;
  size_t total_surfaces;
  size_t total_triangles;
  size_t total_open_edges;
  size_t total_ray_leaks;
  size_t total_faceted_overlaps;
} c2d_verify_result;

int c2d_verify(c2d_project* p,
               size_t ray_samples,
               size_t overlap_samples,
               int require_materials,
               c2d_verify_result* out);

int c2d_export_dagmc(c2d_project* p,
                     const char* h5m_path,
                     const char* vtk_path,
                     const char* report_json_path);
int c2d_export_dagmc_ex(c2d_project* p,
                        const char* h5m_path,
                        const char* vtk_path,
                        const char* report_json_path,
                        const char* msh_path);
int c2d_export_tet_h5m(c2d_project* p, const char* tet_h5m_path);

// Queries
size_t c2d_volume_count(const c2d_project* p);
int c2d_volume_info(const c2d_project* p,
                    size_t index,
                    uint32_t* out_id,
                    char* name_buf, size_t name_cap,
                    char* mat_buf, size_t mat_cap,
                    double* out_volume);

void c2d_mesh_counts(const c2d_project* p,
                     size_t* out_nodes,
                     size_t* out_tris);
int c2d_mesh_copy(const c2d_project* p,
                  double* nodes_xyz,
                  uint32_t* tri_indices);

// Standalone H5M helpers
int c2d_verify_h5m(const char* h5m_path,
                   size_t ray_samples,
                   const char* report_json_path,
                   c2d_verify_result* out);
int c2d_retag_h5m(const char* in_path,
                  const char* out_path,
                  const char* old_mat,
                  const char* new_mat);
int c2d_run_recipe_file(const char* recipe_path, c2d_verify_result* out);

#ifdef __cplusplus
}
#endif
