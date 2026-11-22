// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/dagmc/h5m_writer.hpp"

#include <hdf5.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace cad2dagmc {
namespace {

template <typename T>
void write_1d_dataset(hid_t loc,
                      const char* name,
                      hid_t file_type,
                      hid_t mem_type,
                      const std::vector<T>& vals) {
  if (vals.empty()) {
    return;
  }
  const hsize_t dims[1] = {vals.size()};
  hid_t sp = H5Screate_simple(1, dims, nullptr);
  hid_t ds = H5Dcreate2(loc, name, file_type, sp, H5P_DEFAULT, H5P_DEFAULT,
                        H5P_DEFAULT);
  if (ds >= 0) {
    H5Dwrite(ds, mem_type, H5S_ALL, H5S_ALL, H5P_DEFAULT, vals.data());
    H5Dclose(ds);
  }
  H5Sclose(sp);
}

void write_scalar_attr(hid_t obj,
                       const char* name,
                       hid_t file_type,
                       hid_t mem_type,
                       const void* val) {
  hid_t sp = H5Screate(H5S_SCALAR);
  hid_t at = H5Acreate2(obj, name, file_type, sp, H5P_DEFAULT, H5P_DEFAULT);
  if (at >= 0) {
    H5Awrite(at, mem_type, val);
    H5Aclose(at);
  }
  H5Sclose(sp);
}

hid_t create_elemtypes_enum(hid_t g_tstt) {
  hid_t dt = H5Tenum_create(H5T_STD_U8LE);
  struct Item {
    const char* name;
    std::uint8_t val;
  };
  static constexpr std::array<Item, 10> kItems = {{
      {"Edge", 1}, {"Tri", 2}, {"Quad", 3}, {"Polygon", 4}, {"Tet", 5},
      {"Pyramid", 6}, {"Prism", 7}, {"Knife", 8}, {"Hex", 9}, {"Polyhedron", 10},
  }};
  for (const auto& item : kItems) {
    H5Tenum_insert(dt, item.name, &item.val);
  }
  H5Tcommit2(g_tstt, "elemtypes", dt, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  return dt;
}

// MOAB tag class values: 0 = dense, 1 = sparse, 2 = bit, 3 = mesh.
hid_t create_tag_group(hid_t g_tags,
                       const char* name,
                       std::int32_t tag_class,
                       hid_t type_id) {
  hid_t grp = H5Gcreate2(g_tags, name, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  write_scalar_attr(grp, "class", H5T_STD_I32LE, H5T_NATIVE_INT32, &tag_class);
  hid_t copy = H5Tcopy(type_id);
  if (copy >= 0) {
    H5Tcommit2(grp, "type", copy, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    H5Tclose(copy);
  }
  return grp;
}

void write_fixed32_tag(hid_t g_tags,
                       const char* tag_name,
                       const std::vector<std::uint64_t>& ids,
                       const std::vector<std::string>& strs) {
  if (ids.empty()) {
    return;
  }
  hid_t ftype = H5Tcreate(H5T_OPAQUE, 32);
  // Leave the opaque tag empty ("") to match MOAB and allow h5py/OpenMC reads.
  hid_t grp = create_tag_group(g_tags, tag_name, 1, ftype);

  std::array<char, 32> empty_default{};
  write_scalar_attr(grp, "default", ftype, ftype, empty_default.data());
  write_1d_dataset(grp, "id_list", H5T_STD_U64LE, H5T_NATIVE_UINT64, ids);

  std::vector<char> buf(ids.size() * 32, '\0');
  for (std::size_t i = 0; i < ids.size(); ++i) {
    const std::size_t n = std::min<std::size_t>(31, strs[i].size());
    std::memcpy(buf.data() + i * 32, strs[i].data(), n);
  }
  const hsize_t dims[1] = {ids.size()};
  hid_t sp = H5Screate_simple(1, dims, nullptr);
  hid_t ds = H5Dcreate2(grp, "values", ftype, sp, H5P_DEFAULT, H5P_DEFAULT,
                        H5P_DEFAULT);
  if (ds >= 0) {
    H5Dwrite(ds, ftype, H5S_ALL, H5S_ALL, H5P_DEFAULT, buf.data());
    H5Dclose(ds);
  }
  H5Sclose(sp);
  H5Gclose(grp);
  H5Tclose(ftype);
}

void write_i32_tag(hid_t g_tags,
                   const char* tag_name,
                   const std::vector<std::uint64_t>& ids,
                   const std::vector<std::int32_t>& vals,
                   std::int32_t default_val) {
  if (ids.empty()) {
    return;
  }
  hid_t grp = create_tag_group(g_tags, tag_name, 1, H5T_STD_I32LE);
  write_scalar_attr(grp, "default", H5T_STD_I32LE, H5T_NATIVE_INT32, &default_val);
  write_1d_dataset(grp, "id_list", H5T_STD_U64LE, H5T_NATIVE_UINT64, ids);
  write_1d_dataset(grp, "values", H5T_STD_I32LE, H5T_NATIVE_INT32, vals);
  H5Gclose(grp);
}

void write_sense2_tag(hid_t g_tags,
                      const std::vector<std::uint64_t>& ids,
                      const std::vector<std::uint64_t>& sense_pairs) {
  if (ids.empty()) {
    return;
  }
  const hsize_t adim[1] = {2};
  hid_t ftype = H5Tarray_create2(H5T_STD_U64LE, 1, adim);
  hid_t mtype = H5Tarray_create2(H5T_NATIVE_UINT64, 1, adim);
  hid_t grp = create_tag_group(g_tags, "GEOM_SENSE_2", 1, ftype);
  const std::int32_t is_handle = 1;
  write_scalar_attr(grp, "is_handle", H5T_STD_I32LE, H5T_NATIVE_INT32, &is_handle);

  const std::array<std::uint64_t, 2> def_sense = {0, 0};
  write_scalar_attr(grp, "default", ftype, mtype, def_sense.data());
  write_1d_dataset(grp, "id_list", H5T_STD_U64LE, H5T_NATIVE_UINT64, ids);

  const hsize_t dims[1] = {ids.size()};
  hid_t sp = H5Screate_simple(1, dims, nullptr);
  hid_t ds = H5Dcreate2(grp, "values", ftype, sp, H5P_DEFAULT, H5P_DEFAULT,
                        H5P_DEFAULT);
  if (ds >= 0) {
    H5Dwrite(ds, mtype, H5S_ALL, H5S_ALL, H5P_DEFAULT, sense_pairs.data());
    H5Dclose(ds);
  }
  H5Sclose(sp);
  H5Gclose(grp);
  H5Tclose(mtype);
  H5Tclose(ftype);
}

void write_global_f64_tag(hid_t g_tags, const char* tag_name, double value) {
  // MOAB global/mesh tag: class=1 (sparse) with scalar global + default attrs.
  hid_t grp = create_tag_group(g_tags, tag_name, 1, H5T_IEEE_F64LE);
  write_scalar_attr(grp, "default", H5T_IEEE_F64LE, H5T_NATIVE_DOUBLE, &value);
  write_scalar_attr(grp, "global", H5T_IEEE_F64LE, H5T_NATIVE_DOUBLE, &value);
  H5Gclose(grp);
}

Status write_h5m_impl(const DagmcModel& model, std::string_view filepath, bool include_volume_tets) {
  const FacetModel& mesh = model.mesh;
  if (mesh.nodes.empty() || mesh.surfaces.empty()) {
    return Status::err(ErrorCode::InvalidArgument,
                       "DagmcModel has no nodes or surfaces to write");
  }

  hid_t file = H5Fcreate(std::string(filepath).c_str(), H5F_ACC_TRUNC,
                         H5P_DEFAULT, H5P_DEFAULT);
  if (file < 0) {
    return Status::err(ErrorCode::IoError, "Cannot create .h5m file");
  }

  hid_t g_tstt = H5Gcreate2(file, "/tstt", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  hid_t elemtypes_dt = create_elemtypes_enum(g_tstt);

  // 1. Nodes (handles 1 .. N; strip interior-only tet nodes for surface-only DAGMC H5M)
  std::vector<Vec3> surf_nodes;
  std::vector<std::uint32_t> node_remap;
  const bool filter_tets = !include_volume_tets && (total_tetrahedra(mesh) > 0);
  if (filter_tets) {
    node_remap.assign(mesh.nodes.size(), UINT32_MAX);
    for (const auto& s : mesh.surfaces) {
      for (const auto& t : s.tris) {
        for (int k = 0; k < 3; ++k) {
          const std::uint32_t old = t[static_cast<std::size_t>(k)];
          if (node_remap[old] == UINT32_MAX) {
            node_remap[old] = static_cast<std::uint32_t>(surf_nodes.size());
            surf_nodes.push_back(mesh.nodes[old]);
          }
        }
      }
    }
  }
  const std::vector<Vec3>& out_nodes = filter_tets ? surf_nodes : mesh.nodes;
  const std::uint64_t n_nodes = out_nodes.size();
  std::vector<double> coords(n_nodes * 3);
  for (std::size_t i = 0; i < n_nodes; ++i) {
    coords[i * 3 + 0] = out_nodes[i].x;
    coords[i * 3 + 1] = out_nodes[i].y;
    coords[i * 3 + 2] = out_nodes[i].z;
  }
  hid_t g_nodes = H5Gcreate2(g_tstt, "nodes", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  const hsize_t ndims[2] = {n_nodes, 3};
  hid_t nsp = H5Screate_simple(2, ndims, nullptr);
  hid_t nds = H5Dcreate2(g_nodes, "coordinates", H5T_IEEE_F64LE, nsp,
                         H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  const std::int64_t node_start = 1;
  H5Dwrite(nds, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT, coords.data());
  write_scalar_attr(nds, "start_id", H5T_STD_I64LE, H5T_NATIVE_INT64, &node_start);
  H5Dclose(nds);
  H5Sclose(nsp);
  H5Gclose(g_nodes);

  // 2. Triangles (handles N+1 .. N+T) and optional Tet4 volume elements
  std::uint64_t total_tris = 0;
  for (const auto& s : mesh.surfaces) total_tris += s.tris.size();
  const std::uint64_t tri_start = n_nodes + 1;
  std::vector<std::uint64_t> tri_conn;
  tri_conn.reserve(total_tris * 3);
  std::vector<std::uint64_t> surf_tri_start(mesh.surfaces.size());
  std::vector<std::uint64_t> surf_tri_count(mesh.surfaces.size());

  std::uint64_t cur_elem = tri_start;
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    surf_tri_start[si] = cur_elem;
    surf_tri_count[si] = mesh.surfaces[si].tris.size();
    for (const auto& t : mesh.surfaces[si].tris) {
      tri_conn.push_back((filter_tets ? node_remap[t[0]] : t[0]) + 1ULL);
      tri_conn.push_back((filter_tets ? node_remap[t[1]] : t[1]) + 1ULL);
      tri_conn.push_back((filter_tets ? node_remap[t[2]] : t[2]) + 1ULL);
    }
    cur_elem += surf_tri_count[si];
  }

  auto write_elem_block = [&](hid_t g_elems, const char* name, std::uint8_t enum_val,
                              std::uint64_t start_id, hsize_t count, int width,
                              const std::vector<std::uint64_t>& conn) {
    hid_t grp = H5Gcreate2(g_elems, name, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    write_scalar_attr(grp, "element_type", elemtypes_dt, elemtypes_dt, &enum_val);
    const hsize_t dims[2] = {count, static_cast<hsize_t>(width)};
    hid_t sp = H5Screate_simple(2, dims, nullptr);
    hid_t ds = H5Dcreate2(grp, "connectivity", H5T_STD_U64LE, sp, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    const std::int64_t sid = static_cast<std::int64_t>(start_id);
    if (count > 0) H5Dwrite(ds, H5T_NATIVE_UINT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, conn.data());
    write_scalar_attr(ds, "start_id", H5T_STD_I64LE, H5T_NATIVE_INT64, &sid);
    H5Dclose(ds); H5Sclose(sp); H5Gclose(grp);
  };

  hid_t g_elems = H5Gcreate2(g_tstt, "elements", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  write_elem_block(g_elems, "Tri3", 2, tri_start, total_tris, 3, tri_conn);

  std::vector<std::uint64_t> vol_tet_start(mesh.volumes.size(), 0);
  std::vector<std::uint64_t> vol_tet_count(mesh.volumes.size(), 0);
  if (include_volume_tets) {
    const std::uint64_t tet_start = cur_elem;
    const std::uint64_t total_tets = total_tetrahedra(mesh);
    std::vector<std::uint64_t> tet_conn;
    tet_conn.reserve(total_tets * 4);
    for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
      vol_tet_start[vi] = cur_elem;
      vol_tet_count[vi] = mesh.volumes[vi].tets.size();
      for (const auto& tet : mesh.volumes[vi].tets) {
        for (int k = 0; k < 4; ++k) tet_conn.push_back(tet[static_cast<std::size_t>(k)] + 1ULL);
      }
      cur_elem += vol_tet_count[vi];
    }
    write_elem_block(g_elems, "Tet4", 5, tet_start, total_tets, 4, tet_conn);
  }
  H5Gclose(g_elems);

  // 3. Entity sets: Surfaces [0..S), Volumes [S..S+V), Groups [S+V..S+V+G)
  const std::size_t S = mesh.surfaces.size();
  const std::size_t V = mesh.volumes.size();
  const std::size_t G = model.groups.size();
  const std::size_t n_sets = S + V + G;
  const std::uint64_t set_start = cur_elem;

  std::vector<std::uint64_t> set_contents;
  std::vector<std::uint64_t> set_children;
  std::vector<std::uint64_t> set_parents;
  std::vector<std::int64_t> set_list(n_sets * 4, -1);

  std::int64_t c_end = -1;
  std::int64_t ch_end = -1;
  std::int64_t p_end = -1;
  auto write_row = [&](std::size_t idx) {
    set_list[idx * 4 + 0] = c_end;
    set_list[idx * 4 + 1] = ch_end;
    set_list[idx * 4 + 2] = p_end;
    set_list[idx * 4 + 3] = 2;  // MESHSET_SET
  };

  for (std::size_t si = 0; si < S; ++si) {
    for (std::uint64_t k = 0; k < surf_tri_count[si]; ++k) {
      set_contents.push_back(surf_tri_start[si] + k);
    }
    c_end = static_cast<std::int64_t>(set_contents.size()) - 1;
    if (mesh.surfaces[si].fwd_vol >= 0) {
      set_parents.push_back(set_start + S +
                            static_cast<std::uint64_t>(mesh.surfaces[si].fwd_vol));
    }
    if (mesh.surfaces[si].rev_vol >= 0) {
      set_parents.push_back(set_start + S +
                            static_cast<std::uint64_t>(mesh.surfaces[si].rev_vol));
    }
    p_end = static_cast<std::int64_t>(set_parents.size()) - 1;
    write_row(si);
  }
  for (std::size_t vi = 0; vi < V; ++vi) {
    if (include_volume_tets) {
      for (std::uint64_t k = 0; k < vol_tet_count[vi]; ++k) {
        set_contents.push_back(vol_tet_start[vi] + k);
      }
      c_end = static_cast<std::int64_t>(set_contents.size()) - 1;
    }
    for (std::uint32_t si : mesh.volumes[vi].surf_indices) {
      set_children.push_back(set_start + si);
    }
    ch_end = static_cast<std::int64_t>(set_children.size()) - 1;
    // Volumes do NOT list material groups as topology parents.
    write_row(S + vi);
  }
  for (std::size_t gi = 0; gi < G; ++gi) {
    for (std::uint32_t vi : model.groups[gi].vol_indices) {
      set_contents.push_back(set_start + S + vi);
    }
    for (std::uint32_t si : model.groups[gi].surf_indices) {
      set_contents.push_back(set_start + si);
    }
    c_end = static_cast<std::int64_t>(set_contents.size()) - 1;
    write_row(S + V + gi);
  }

  hid_t g_sets = H5Gcreate2(g_tstt, "sets", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  write_1d_dataset(g_sets, "contents", H5T_STD_U64LE, H5T_NATIVE_UINT64, set_contents);
  write_1d_dataset(g_sets, "children", H5T_STD_U64LE, H5T_NATIVE_UINT64, set_children);
  write_1d_dataset(g_sets, "parents", H5T_STD_U64LE, H5T_NATIVE_UINT64, set_parents);
  const hsize_t ldims[2] = {n_sets, 4};
  hid_t lsp = H5Screate_simple(2, ldims, nullptr);
  hid_t lds = H5Dcreate2(g_sets, "list", H5T_STD_I64LE, lsp,
                         H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  const std::int64_t set_start_i64 = static_cast<std::int64_t>(set_start);
  H5Dwrite(lds, H5T_NATIVE_INT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, set_list.data());
  write_scalar_attr(lds, "start_id", H5T_STD_I64LE, H5T_NATIVE_INT64, &set_start_i64);
  H5Dclose(lds);
  H5Sclose(lsp);
  H5Gclose(g_sets);

  // 4. Tags
  hid_t g_tags = H5Gcreate2(g_tstt, "tags", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  std::vector<std::uint64_t> all_set_ids(n_sets);
  std::vector<std::string> categories(n_sets);
  std::vector<std::int32_t> geom_dims(n_sets);
  std::vector<std::int32_t> global_ids(n_sets);
  std::vector<std::uint64_t> surf_ids(S);
  std::vector<std::uint64_t> sense_pairs(S * 2, 0);
  std::vector<std::uint64_t> name_ids;
  std::vector<std::string> names;

  for (std::size_t si = 0; si < S; ++si) {
    all_set_ids[si] = set_start + si;
    surf_ids[si] = set_start + si;
    categories[si] = "Surface";
    geom_dims[si] = 2;
    global_ids[si] = static_cast<std::int32_t>(mesh.surfaces[si].global_id);
    sense_pairs[si * 2 + 0] =
        mesh.surfaces[si].fwd_vol >= 0
            ? (set_start + S + static_cast<std::uint64_t>(mesh.surfaces[si].fwd_vol))
            : 0ULL;
    sense_pairs[si * 2 + 1] =
        mesh.surfaces[si].rev_vol >= 0
            ? (set_start + S + static_cast<std::uint64_t>(mesh.surfaces[si].rev_vol))
            : 0ULL;
  }
  for (std::size_t vi = 0; vi < V; ++vi) {
    all_set_ids[S + vi] = set_start + S + vi;
    categories[S + vi] = "Volume";
    geom_dims[S + vi] = 3;
    global_ids[S + vi] = static_cast<std::int32_t>(mesh.volumes[vi].global_id);
  }
  std::vector<std::uint64_t> mat_ids;
  std::vector<std::int32_t> mat_vals;
  for (std::size_t gi = 0; gi < G; ++gi) {
    all_set_ids[S + V + gi] = set_start + S + V + gi;
    categories[S + V + gi] = "Group";
    geom_dims[S + V + gi] = 4;
    global_ids[S + V + gi] = static_cast<std::int32_t>(model.groups[gi].global_id);
    name_ids.push_back(set_start + S + V + gi);
    names.push_back(model.groups[gi].name);
    if (include_volume_tets && model.groups[gi].name.rfind("mat:", 0) == 0) {
      mat_ids.push_back(all_set_ids[S + V + gi]);
      mat_vals.push_back(global_ids[S + V + gi]);
    }
  }

  write_fixed32_tag(g_tags, "CATEGORY", all_set_ids, categories);
  write_i32_tag(g_tags, "GEOM_DIMENSION", all_set_ids, geom_dims, -1);
  write_i32_tag(g_tags, "GLOBAL_ID", all_set_ids, global_ids, 0);
  if (!mat_ids.empty()) write_i32_tag(g_tags, "MATERIAL_SET", mat_ids, mat_vals, -1);
  write_sense2_tag(g_tags, surf_ids, sense_pairs);
  write_fixed32_tag(g_tags, "NAME", name_ids, names);
  write_global_f64_tag(g_tags, "FACETING_TOL", mesh.faceting_tol);
  write_global_f64_tag(g_tags, "GEOMETRY_RESABS", mesh.geometry_resabs);
  H5Gclose(g_tags);

  const std::uint64_t max_id = n_sets > 0 ? (set_start + n_sets - 1) : (cur_elem - 1);
  write_scalar_attr(g_tstt, "max_id", H5T_STD_U64LE, H5T_NATIVE_UINT64, &max_id);
  H5Tclose(elemtypes_dt);
  H5Gclose(g_tstt);

  // 5. Provenance metadata under /cad2dagmc (ignored by MOAB/DAGMC).
  hid_t g_prov = H5Gcreate2(file, "/cad2dagmc", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  if (g_prov >= 0) {
    auto write_str_attr = [&](const char* attr_name, const std::string& val) {
      hid_t stype = H5Tcopy(H5T_C_S1);
      H5Tset_size(stype, val.size() + 1);
      write_scalar_attr(g_prov, attr_name, stype, stype, val.c_str());
      H5Tclose(stype);
    };
    write_str_attr("version", model.provenance.tool_version);
    write_str_attr("working_unit", model.provenance.working_unit);
    write_str_attr("source_unit", model.provenance.source_unit);
    write_scalar_attr(g_prov, "unit_scale", H5T_IEEE_F64LE, H5T_NATIVE_DOUBLE,
                      &model.provenance.unit_scale);
    H5Gclose(g_prov);
  }

  H5Fclose(file);
  return Status::ok();
}

}  // namespace

Status write_h5m(const DagmcModel& model, std::string_view filepath) {
  return write_h5m_impl(model, filepath, false);
}

Status write_tet_h5m(const DagmcModel& model, std::string_view filepath) {
  if (total_tetrahedra(model.mesh) == 0) {
    return Status::err(
        ErrorCode::InvalidArgument,
        "DagmcModel has no 3D tetrahedra to write volumetric .h5m (run Gmsh with 3D Volume Mesh enabled)");
  }
  return write_h5m_impl(model, filepath, true);
}

}  // namespace cad2dagmc
