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
  hid_t tds = H5Dopen2(f, "/tstt/elements/Tri3/connectivity", H5P_DEFAULT);
  const std::int64_t tri_start = read_start_id(tds, 1);
  hid_t tsp = H5Dget_space(tds);
  hsize_t tdims[2] = {0, 0};
  H5Sget_simple_extent_dims(tsp, tdims, nullptr);
  H5Sclose(tsp);
  std::vector<std::uint64_t> conn(tdims[0] * 3);
  H5Dread(tds, H5T_NATIVE_UINT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, conn.data());
  H5Dclose(tds);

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

  const auto name_ids = read_u64_1d(f, "/tstt/tags/NAME/id_list");
  const auto name_vals = read_fixed_strings(f, "/tstt/tags/NAME/values");
  for (std::size_t i = 0; i < std::min(name_ids.size(), name_vals.size()); ++i) {
    name_tag[name_ids[i]] = name_vals[i];
  }

  // Read GEOM_SENSE_2
  std::unordered_map<std::uint64_t, std::pair<std::uint64_t, std::uint64_t>> sense2;
  if (h5_exists(f, "/tstt/tags/GEOM_SENSE_2/id_list") &&
      h5_exists(f, "/tstt/tags/GEOM_SENSE_2/values")) {
    const auto sids = read_u64_1d(f, "/tstt/tags/GEOM_SENSE_2/id_list");
    hid_t sds = H5Dopen2(f, "/tstt/tags/GEOM_SENSE_2/values", H5P_DEFAULT);
    const hsize_t adim[1] = {2};
    hid_t mtype = H5Tarray_create2(H5T_NATIVE_UINT64, 1, adim);
    std::vector<std::uint64_t> pairs(sids.size() * 2, 0);
    if (!sids.empty()) {
      H5Dread(sds, mtype, H5S_ALL, H5S_ALL, H5P_DEFAULT, pairs.data());
    }
    H5Tclose(mtype);
    H5Dclose(sds);
    for (std::size_t i = 0; i < sids.size(); ++i) {
      sense2[sids[i]] = {pairs[i * 2], pairs[i * 2 + 1]};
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
    std::int64_t c0, c1, ch0, ch1;
  };
  std::vector<RawSet> raw_sets;
  raw_sets.reserve(ldims[0]);
  for (std::size_t i = 0; i < ldims[0]; ++i) {
    const std::uint64_t h = static_cast<std::uint64_t>(set_start + static_cast<std::int64_t>(i));
    const std::int64_t c_end = set_list[i * 4 + 0];
    const std::int64_t ch_end = set_list[i * 4 + 1];
    raw_sets.push_back(RawSet{h, geom_dim.count(h) ? geom_dim[h] : -1,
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
      for (std::int64_t ci = rs.c0; ci <= rs.c1 && static_cast<std::size_t>(ci) < set_contents.size(); ++ci) {
        const std::int64_t tidx = static_cast<std::int64_t>(set_contents[ci]) - tri_start;
        if (tidx >= 0 && static_cast<std::size_t>(tidx) < tdims[0]) {
          surf.tris.push_back({
              static_cast<std::uint32_t>(conn[tidx * 3 + 0] - static_cast<std::uint64_t>(node_start)),
              static_cast<std::uint32_t>(conn[tidx * 3 + 1] - static_cast<std::uint64_t>(node_start)),
              static_cast<std::uint32_t>(conn[tidx * 3 + 2] - static_cast<std::uint64_t>(node_start)),
          });
        }
      }
      model.mesh.surfaces.push_back(std::move(surf));
    } else if (rs.dim == 3) {
      const std::uint32_t vi = static_cast<std::uint32_t>(model.mesh.volumes.size());
      handle_to_vidx[rs.handle] = vi;
      FacetVolume vol;
      vol.global_id = global_id.count(rs.handle)
                          ? static_cast<std::uint32_t>(global_id[rs.handle])
                          : (vi + 1);
      vol.name = "Volume_" + std::to_string(vol.global_id);
      model.mesh.volumes.push_back(std::move(vol));
    }
  }

  // Resolve volume child surfaces and GEOM_SENSE_2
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
      for (std::int64_t ci = rs.c0; ci <= rs.c1 && static_cast<std::size_t>(ci) < set_contents.size(); ++ci) {
        const std::uint64_t member = set_contents[ci];
        if (auto vit = handle_to_vidx.find(member); vit != handle_to_vidx.end()) {
          grp.vol_indices.push_back(vit->second);
          if (gname.rfind("mat:", 0) == 0 && gname.size() > 4) {
            model.mesh.volumes[vit->second].material = gname.substr(4);
          }
        } else if (auto sit = handle_to_sidx.find(member); sit != handle_to_sidx.end()) {
          grp.surf_indices.push_back(sit->second);
          if (gname.rfind("boundary:", 0) == 0 && gname.size() > 9) {
            model.mesh.surfaces[sit->second].bc = gname.substr(9);
          }
        }
      }
      model.groups.push_back(std::move(grp));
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
