// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/dagmc/h5m_reader.hpp"

#include <hdf5.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "cad2dagmc/dagmc/h5m_writer.hpp"
#include "cad2dagmc/dagmc/materials.hpp"

namespace cad2dagmc {
namespace {

bool h5_exists(hid_t loc, const char* path) {
  H5E_auto2_t old_fn = nullptr;
  void* old_data = nullptr;
  H5Eget_auto2(H5E_DEFAULT, &old_fn, &old_data);
  H5Eset_auto2(H5E_DEFAULT, nullptr, nullptr);
  const htri_t ok = H5Lexists(loc, path, H5P_DEFAULT);
  H5Eset_auto2(H5E_DEFAULT, old_fn, old_data);
  return ok > 0;
}

std::int64_t read_start_id(hid_t obj, std::int64_t fallback = 1) {
  std::int64_t val = fallback;
  if (H5Aexists(obj, "start_id") > 0) {
    hid_t at = H5Aopen(obj, "start_id", H5P_DEFAULT);
    if (at >= 0) {
      H5Aread(at, H5T_NATIVE_INT64, &val);
      H5Aclose(at);
    }
  }
  return val;
}

double read_f64_attr(hid_t loc, const char* path, const char* attr, double def) {
  if (!h5_exists(loc, path)) return def;
  hid_t obj = H5Oopen(loc, path, H5P_DEFAULT);
  if (obj < 0) return def;
  double val = def;
  if (H5Aexists(obj, attr) > 0) {
    hid_t at = H5Aopen(obj, attr, H5P_DEFAULT);
    if (at >= 0) {
      H5Aread(at, H5T_NATIVE_DOUBLE, &val);
      H5Aclose(at);
    }
  }
  H5Oclose(obj);
  return val;
}

std::string read_str_attr(hid_t loc, const char* path, const char* attr,
                          const std::string& def) {
  if (!h5_exists(loc, path)) return def;
  hid_t obj = H5Oopen(loc, path, H5P_DEFAULT);
  if (obj < 0) return def;
  std::string out = def;
  if (H5Aexists(obj, attr) > 0) {
    hid_t at = H5Aopen(obj, attr, H5P_DEFAULT);
    if (at >= 0) {
      hid_t dt = H5Aget_type(at);
      const std::size_t sz = H5Tget_size(dt);
      std::vector<char> buf(sz + 1, '\0');
      if (H5Aread(at, dt, buf.data()) >= 0) {
        out.assign(buf.data());
      }
      H5Tclose(dt);
      H5Aclose(at);
    }
  }
  H5Oclose(obj);
  return out;
}

std::vector<std::uint64_t> read_u64_1d(hid_t f, const char* path) {
  if (!h5_exists(f, path)) return {};
  hid_t ds = H5Dopen2(f, path, H5P_DEFAULT);
  if (ds < 0) return {};
  hid_t sp = H5Dget_space(ds);
  const hsize_t n = static_cast<hsize_t>(H5Sget_simple_extent_npoints(sp));
  H5Sclose(sp);
  std::vector<std::uint64_t> out(n);
  if (n > 0) H5Dread(ds, H5T_NATIVE_UINT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, out.data());
  H5Dclose(ds);
  return out;
}

std::vector<std::int32_t> read_i32_1d(hid_t f, const char* path) {
  if (!h5_exists(f, path)) return {};
  hid_t ds = H5Dopen2(f, path, H5P_DEFAULT);
  if (ds < 0) return {};
  hid_t sp = H5Dget_space(ds);
  const hsize_t n = static_cast<hsize_t>(H5Sget_simple_extent_npoints(sp));
  H5Sclose(sp);
  std::vector<std::int32_t> out(n);
  if (n > 0) H5Dread(ds, H5T_NATIVE_INT32, H5S_ALL, H5S_ALL, H5P_DEFAULT, out.data());
  H5Dclose(ds);
  return out;
}

std::vector<std::string> read_fixed_strings(hid_t f, const char* path) {
  if (!h5_exists(f, path)) return {};
  hid_t ds = H5Dopen2(f, path, H5P_DEFAULT);
  if (ds < 0) return {};
  hid_t sp = H5Dget_space(ds);
  const std::size_t n = static_cast<std::size_t>(H5Sget_simple_extent_npoints(sp));
  H5Sclose(sp);
  hid_t dt = H5Dget_type(ds);
  const std::size_t esz = std::max<std::size_t>(1, H5Tget_size(dt));
  std::vector<char> raw(n * esz, '\0');
  if (n > 0) H5Dread(ds, dt, H5S_ALL, H5S_ALL, H5P_DEFAULT, raw.data());
  H5Tclose(dt);
  H5Dclose(ds);

  std::vector<std::string> out(n);
  for (std::size_t i = 0; i < n; ++i) {
    const char* p = raw.data() + i * esz;
    std::size_t len = 0;
    while (len < esz && p[len] != '\0') ++len;
    out[i].assign(p, len);
  }
  return out;
}

}  // namespace

Result<DagmcModel> read_h5m(std::string_view filepath) {
  const std::string path_str(filepath);
  if (H5Fis_hdf5(path_str.c_str()) <= 0) {
    return Result<DagmcModel>::err(ErrorCode::IoError,
                                   "Not a valid HDF5/.h5m file: " + path_str);
  }
  hid_t f = H5Fopen(path_str.c_str(), H5F_ACC_RDONLY, H5P_DEFAULT);
  if (f < 0) {
    return Result<DagmcModel>::err(ErrorCode::IoError,
                                   "Cannot open .h5m file: " + path_str);
  }
  if (!h5_exists(f, "/tstt/nodes/coordinates") ||
      !h5_exists(f, "/tstt/elements/Tri3/connectivity") ||
      !h5_exists(f, "/tstt/sets/list")) {
    H5Fclose(f);
    return Result<DagmcModel>::err(
        ErrorCode::UnsupportedFormat,
        "Missing required /tstt datasets in .h5m file: " + path_str);
  }

  DagmcModel model;

  // 1. Read nodes
  hid_t nds = H5Dopen2(f, "/tstt/nodes/coordinates", H5P_DEFAULT);
  const std::int64_t node_start = read_start_id(nds, 1);
  hid_t nsp = H5Dget_space(nds);
  hsize_t ndims[2] = {0, 0};
  H5Sget_simple_extent_dims(nsp, ndims, nullptr);
  H5Sclose(nsp);
  std::vector<double> coords(ndims[0] * 3);
  H5Dread(nds, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL, H5P_DEFAULT, coords.data());
  H5Dclose(nds);
  model.mesh.nodes.resize(ndims[0]);
  for (std::size_t i = 0; i < ndims[0]; ++i) {
    model.mesh.nodes[i] = {coords[i * 3], coords[i * 3 + 1], coords[i * 3 + 2]};
  }

  // 2. Read Tri3 connectivity
  auto read_conn = [&](const char* path, std::int64_t& start_out, hsize_t dims_out[2],
                       std::vector<std::uint64_t>& buf_out) {
    hid_t ds = H5Dopen2(f, path, H5P_DEFAULT);
    if (ds < 0) return;
    start_out = read_start_id(ds, 1);
    hid_t sp = H5Dget_space(ds);
    H5Sget_simple_extent_dims(sp, dims_out, nullptr);
    H5Sclose(sp);
    buf_out.resize(dims_out[0] * dims_out[1]);
    if (dims_out[0] > 0) H5Dread(ds, H5T_NATIVE_UINT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, buf_out.data());
    H5Dclose(ds);
  };
  std::int64_t tri_start = 1, tet_start = 1;
  hsize_t tdims[2] = {0, 0}, tet_dims[2] = {0, 0};
  std::vector<std::uint64_t> conn, tet_conn;
  read_conn("/tstt/elements/Tri3/connectivity", tri_start, tdims, conn);
  if (h5_exists(f, "/tstt/elements/Tet4/connectivity")) {
    read_conn("/tstt/elements/Tet4/connectivity", tet_start, tet_dims, tet_conn);
  }

  // 3. Read sets/list, contents, children
  hid_t lds = H5Dopen2(f, "/tstt/sets/list", H5P_DEFAULT);
  const std::int64_t set_start = read_start_id(lds, 1);
  hid_t lsp = H5Dget_space(lds);
  hsize_t ldims[2] = {0, 0};
  H5Sget_simple_extent_dims(lsp, ldims, nullptr);
  H5Sclose(lsp);
  std::vector<std::int64_t> set_list(ldims[0] * 4);
  H5Dread(lds, H5T_NATIVE_INT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, set_list.data());
  H5Dclose(lds);

  const auto set_contents = read_u64_1d(f, "/tstt/sets/contents");
  const auto set_children = read_u64_1d(f, "/tstt/sets/children");

  // 4. Read sparse or dense set tags
  std::unordered_map<std::uint64_t, std::int32_t> geom_dim;
  std::unordered_map<std::uint64_t, std::int32_t> global_id;
  std::unordered_map<std::uint64_t, std::string> name_tag;
  std::unordered_map<std::uint64_t, std::string> category_tag;

  const auto dim_ids = read_u64_1d(f, "/tstt/tags/GEOM_DIMENSION/id_list");
  const auto dim_vals = read_i32_1d(f, "/tstt/tags/GEOM_DIMENSION/values");
  if (!dim_ids.empty()) {
    for (std::size_t i = 0; i < std::min(dim_ids.size(), dim_vals.size()); ++i) {
      geom_dim[dim_ids[i]] = dim_vals[i];
    }
  } else {
    const auto dense_dim = read_i32_1d(f, "/tstt/sets/tags/GEOM_DIMENSION");
    for (std::size_t i = 0; i < dense_dim.size(); ++i) {
      geom_dim[static_cast<std::uint64_t>(set_start + static_cast<std::int64_t>(i))] =
          dense_dim[i];
    }
  }

  const auto gid_ids = read_u64_1d(f, "/tstt/tags/GLOBAL_ID/id_list");
  const auto gid_vals = read_i32_1d(f, "/tstt/tags/GLOBAL_ID/values");
  if (!gid_ids.empty()) {
    for (std::size_t i = 0; i < std::min(gid_ids.size(), gid_vals.size()); ++i) {
      global_id[gid_ids[i]] = gid_vals[i];
    }
  } else {
    const auto dense_gid = read_i32_1d(f, "/tstt/sets/tags/GLOBAL_ID");
    for (std::size_t i = 0; i < dense_gid.size(); ++i) {
      global_id[static_cast<std::uint64_t>(set_start + static_cast<std::int64_t>(i))] =
          dense_gid[i];
    }
  }

  auto load_str_tag = [&](const char* sparse_base, const char* dense_path,
                          std::unordered_map<std::uint64_t, std::string>& dst) {
    const std::string sp_ids_p = std::string(sparse_base) + "/id_list";
    const std::string sp_vals_p = std::string(sparse_base) + "/values";
    const auto ids = read_u64_1d(f, sp_ids_p.c_str());
    const auto vals = read_fixed_strings(f, sp_vals_p.c_str());
    if (!ids.empty()) {
      for (std::size_t i = 0; i < std::min(ids.size(), vals.size()); ++i) {
        dst[ids[i]] = vals[i];
      }
    } else {
      const auto dense_vals = read_fixed_strings(f, dense_path);
      for (std::size_t i = 0; i < dense_vals.size(); ++i) {
        if (!dense_vals[i].empty()) {
          dst[static_cast<std::uint64_t>(set_start + static_cast<std::int64_t>(i))] =
              dense_vals[i];
        }
      }
    }
  };
  load_str_tag("/tstt/tags/NAME", "/tstt/sets/tags/NAME", name_tag);
  load_str_tag("/tstt/tags/CATEGORY", "/tstt/sets/tags/CATEGORY", category_tag);

  // Read GEOM_SENSE_2 (sparse or dense)
  std::unordered_map<std::uint64_t, std::pair<std::uint64_t, std::uint64_t>> sense2;
  if ((h5_exists(f, "/tstt/tags/GEOM_SENSE_2/id_list") &&
       h5_exists(f, "/tstt/tags/GEOM_SENSE_2/values")) ||
      h5_exists(f, "/tstt/sets/tags/GEOM_SENSE_2")) {
    const bool is_sparse = h5_exists(f, "/tstt/tags/GEOM_SENSE_2/id_list");
    const auto sids = is_sparse ? read_u64_1d(f, "/tstt/tags/GEOM_SENSE_2/id_list")
                                : std::vector<std::uint64_t>{};
    hid_t sds = H5Dopen2(
        f, is_sparse ? "/tstt/tags/GEOM_SENSE_2/values" : "/tstt/sets/tags/GEOM_SENSE_2",
        H5P_DEFAULT);
    hid_t ssp = H5Dget_space(sds);
    hsize_t sdim0 = static_cast<hsize_t>(H5Sget_simple_extent_npoints(ssp));
    H5Sclose(ssp);
    const hsize_t adim[1] = {2};
    hid_t mtype = H5Tarray_create2(H5T_NATIVE_UINT64, 1, adim);
    std::vector<std::uint64_t> pairs(sdim0 * 2, 0);
    if (sdim0 > 0) {
      H5Dread(sds, mtype, H5S_ALL, H5S_ALL, H5P_DEFAULT, pairs.data());
    }
    H5Tclose(mtype);
    H5Dclose(sds);
    for (std::size_t i = 0; i < sdim0; ++i) {
      const std::uint64_t h = is_sparse
                                  ? sids[i]
                                  : static_cast<std::uint64_t>(set_start + static_cast<std::int64_t>(i));
      sense2[h] = {pairs[i * 2], pairs[i * 2 + 1]};
    }
  }

  // Global tolerances & optional /cad2dagmc provenance
  model.mesh.faceting_tol = read_f64_attr(f, "/tstt/tags/FACETING_TOL", "global", 1e-3);
  model.mesh.geometry_resabs =
      read_f64_attr(f, "/tstt/tags/GEOMETRY_RESABS", "global", 1e-6);
  model.provenance.tool_version = read_str_attr(f, "/cad2dagmc", "version", "0.1.0");
  model.provenance.working_unit = read_str_attr(f, "/cad2dagmc", "working_unit", "cm");
  model.provenance.source_unit = read_str_attr(f, "/cad2dagmc", "source_unit", "cm");
  model.provenance.unit_scale = read_f64_attr(f, "/cad2dagmc", "unit_scale", 1.0);
  H5Fclose(f);

  // 5. Reconstruct Surfaces, Volumes, and Groups
  std::unordered_map<std::uint64_t, std::uint32_t> handle_to_sidx;
  std::unordered_map<std::uint64_t, std::uint32_t> handle_to_vidx;

  std::int64_t prev_c = -1;
  std::int64_t prev_ch = -1;
  struct RawSet {
    std::uint64_t handle;
    std::int32_t dim;
    bool range_compressed;
    std::int64_t c0, c1, ch0, ch1;
  };
  auto resolve_dim = [&](std::uint64_t h) -> std::int32_t {
    if (auto it = geom_dim.find(h); it != geom_dim.end() && it->second >= 0) {
      return it->second;
    }
    if (auto cit = category_tag.find(h); cit != category_tag.end()) {
      if (cit->second == "Surface") return 2;
      if (cit->second == "Volume") return 3;
      if (cit->second == "Group") return 4;
    }
    return -1;
  };
  auto expand_contents = [&](const RawSet& rs, auto&& fn) {
    if (rs.range_compressed) {
      // MOAB MESHSET_RANGE (0x08): contents stores [start_handle, count] pairs.
      for (std::int64_t ci = rs.c0;
           ci + 1 <= rs.c1 && static_cast<std::size_t>(ci + 1) < set_contents.size();
           ci += 2) {
        const std::uint64_t start = set_contents[static_cast<std::size_t>(ci)];
        const std::uint64_t count = set_contents[static_cast<std::size_t>(ci + 1)];
        for (std::uint64_t k = 0; k < count; ++k) fn(start + k);
      }
    } else {
      for (std::int64_t ci = rs.c0;
           ci <= rs.c1 && static_cast<std::size_t>(ci) < set_contents.size();
           ++ci) {
        fn(set_contents[static_cast<std::size_t>(ci)]);
      }
    }
  };

  std::vector<RawSet> raw_sets;
  raw_sets.reserve(ldims[0]);
  for (std::size_t i = 0; i < ldims[0]; ++i) {
    const std::uint64_t h = static_cast<std::uint64_t>(set_start + static_cast<std::int64_t>(i));
    const std::int64_t c_end = set_list[i * 4 + 0];
    const std::int64_t ch_end = set_list[i * 4 + 1];
    const bool is_range = (set_list[i * 4 + 3] & 0x08) != 0;
    raw_sets.push_back(RawSet{h, resolve_dim(h), is_range,
                              prev_c + 1, c_end, prev_ch + 1, ch_end});
    if (c_end > prev_c) prev_c = c_end;
    if (ch_end > prev_ch) prev_ch = ch_end;
  }

  for (const auto& rs : raw_sets) {
    if (rs.dim == 2) {
      const std::uint32_t si = static_cast<std::uint32_t>(model.mesh.surfaces.size());
      handle_to_sidx[rs.handle] = si;
      FacetSurface surf;
      surf.global_id = global_id.count(rs.handle)
                           ? static_cast<std::uint32_t>(global_id[rs.handle])
                           : (si + 1);
      const auto n0 = static_cast<std::uint64_t>(node_start);
      expand_contents(rs, [&](std::uint64_t elem_h) {
        const std::int64_t tidx = static_cast<std::int64_t>(elem_h) - tri_start;
        if (tidx >= 0 && static_cast<std::size_t>(tidx) < tdims[0]) {
          surf.tris.push_back({static_cast<std::uint32_t>(conn[tidx * 3 + 0] - n0),
                               static_cast<std::uint32_t>(conn[tidx * 3 + 1] - n0),
                               static_cast<std::uint32_t>(conn[tidx * 3 + 2] - n0)});
        }
      });
      model.mesh.surfaces.push_back(std::move(surf));
    } else if (rs.dim == 3) {
      const std::uint32_t vi = static_cast<std::uint32_t>(model.mesh.volumes.size());
      handle_to_vidx[rs.handle] = vi;
      FacetVolume vol;
      vol.global_id = global_id.count(rs.handle)
                          ? static_cast<std::uint32_t>(global_id[rs.handle])
                          : (vi + 1);
      vol.name = (name_tag.count(rs.handle) && !name_tag[rs.handle].empty())
                     ? name_tag[rs.handle]
                     : ("Volume_" + std::to_string(vol.global_id));
      const auto n0 = static_cast<std::uint64_t>(node_start);
      if (tet_dims[0] > 0) {
        expand_contents(rs, [&](std::uint64_t elem_h) {
          const std::int64_t tidx = static_cast<std::int64_t>(elem_h) - tet_start;
          if (tidx >= 0 && static_cast<std::size_t>(tidx) < tet_dims[0]) {
            vol.tets.push_back({static_cast<std::uint32_t>(tet_conn[tidx * 4 + 0] - n0),
                                static_cast<std::uint32_t>(tet_conn[tidx * 4 + 1] - n0),
                                static_cast<std::uint32_t>(tet_conn[tidx * 4 + 2] - n0),
                                static_cast<std::uint32_t>(tet_conn[tidx * 4 + 3] - n0)});
          }
        });
      }
      model.mesh.volumes.push_back(std::move(vol));
    }
  }

  // Resolve volume child surfaces, GEOM_SENSE_2, and Groups (supporting MESHSET_RANGE)
  for (const auto& rs : raw_sets) {
    if (rs.dim == 3) {
      const std::uint32_t vi = handle_to_vidx[rs.handle];
      for (std::int64_t ci = rs.ch0; ci <= rs.ch1 && static_cast<std::size_t>(ci) < set_children.size(); ++ci) {
        auto it = handle_to_sidx.find(set_children[ci]);
        if (it != handle_to_sidx.end()) {
          model.mesh.volumes[vi].surf_indices.push_back(it->second);
        }
      }
    } else if (rs.dim == 2) {
      const std::uint32_t si = handle_to_sidx[rs.handle];
      if (auto sit = sense2.find(rs.handle); sit != sense2.end()) {
        auto f = handle_to_vidx.find(sit->second.first);
        auto r = handle_to_vidx.find(sit->second.second);
        model.mesh.surfaces[si].fwd_vol =
            (f != handle_to_vidx.end()) ? static_cast<std::int32_t>(f->second) : -1;
        model.mesh.surfaces[si].rev_vol =
            (r != handle_to_vidx.end()) ? static_cast<std::int32_t>(r->second) : -1;
      }
    } else if (rs.dim == 4) {
      const std::string gname = name_tag.count(rs.handle) ? name_tag[rs.handle] : "";
      DagmcGroup grp;
      grp.global_id = global_id.count(rs.handle)
                          ? static_cast<std::uint32_t>(global_id[rs.handle])
                          : static_cast<std::uint32_t>(model.groups.size() + 1);
      grp.name = gname;
      expand_contents(rs, [&](std::uint64_t member) {
        if (auto vit = handle_to_vidx.find(member); vit != handle_to_vidx.end()) {
          grp.vol_indices.push_back(vit->second);
          if (gname.rfind("mat:", 0) == 0 && gname.size() > 4) {
            const bool is_comp_tag =
                (gname.size() > 9 && gname.compare(gname.size() - 5, 5, "_comp") == 0);
            if (!is_comp_tag || model.mesh.volumes[vit->second].material.empty()) {
              model.mesh.volumes[vit->second].material = gname.substr(4);
            }
          }
        } else if (auto sit = handle_to_sidx.find(member); sit != handle_to_sidx.end()) {
          grp.surf_indices.push_back(sit->second);
          if (gname.rfind("boundary:", 0) == 0 && gname.size() > 9) {
            model.mesh.surfaces[sit->second].bc = gname.substr(9);
          }
        }
      });
      model.groups.push_back(std::move(grp));
    }
  }

  // Backfill any volume surf_indices implied by GEOM_SENSE_2 if children omitted them.
  for (std::size_t si = 0; si < model.mesh.surfaces.size(); ++si) {
    const auto& s = model.mesh.surfaces[si];
    for (std::int32_t vi : {s.fwd_vol, s.rev_vol}) {
      if (vi >= 0 && static_cast<std::size_t>(vi) < model.mesh.volumes.size()) {
        auto& sv = model.mesh.volumes[static_cast<std::size_t>(vi)].surf_indices;
        if (std::find(sv.begin(), sv.end(), static_cast<std::uint32_t>(si)) == sv.end()) {
          sv.push_back(static_cast<std::uint32_t>(si));
        }
      }
    }
  }

  return Result<DagmcModel>::ok(std::move(model));
}

Status retag_h5m(std::string_view in_path,
                 std::string_view out_path,
                 const RetagOptions& opts) {
  auto loaded = read_h5m(in_path);
  if (loaded.is_err()) {
    return Status::err(loaded.error().code, loaded.error().message);
  }
  DagmcModel model = std::move(loaded.value());

  for (FacetVolume& v : model.mesh.volumes) {
    if (auto it = opts.rename_materials.find(v.material);
        it != opts.rename_materials.end()) {
      Status vst = validate_material_name(it->second);
      if (vst.is_err()) return vst;
      v.material = it->second;
    }
    if (auto it = opts.volume_materials.find(v.global_id);
        it != opts.volume_materials.end()) {
      Status vst = validate_material_name(it->second);
      if (vst.is_err()) return vst;
      v.material = it->second;
    }
  }

  for (FacetSurface& s : model.mesh.surfaces) {
    if (auto it = opts.surface_bcs.find(s.global_id);
        it != opts.surface_bcs.end()) {
      s.bc = it->second;
    }
  }

  DagmcModel rebuilt = make_dagmc_model(std::move(model.mesh), model.provenance);
  return write_h5m(rebuilt, out_path);
}

}  // namespace cad2dagmc
