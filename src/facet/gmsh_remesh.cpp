// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/facet/gmsh_facet.hpp"

#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <numeric>
#include <set>
#include <sstream>
#include <thread>

namespace cad2dagmc {
namespace {

struct RemeshTempGuard {
  std::filesystem::path dir;
  ~RemeshTempGuard() {
    if (!dir.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  }
};

struct MeshTopoHint {
  bool needs_classify = false;
  bool has_smooth_closed = false;
};

BBox facet_model_bbox(const FacetModel& mesh) {
  BBox b;
  for (const auto& s : mesh.surfaces) {
    for (const auto& t : s.tris) {
      b.expand(mesh.nodes[t[0]]); b.expand(mesh.nodes[t[1]]); b.expand(mesh.nodes[t[2]]);
    }
  }
  return b;
}

BBox volume_bbox_of(const FacetModel& mesh, std::size_t vi) {
  BBox b;
  for (std::uint32_t si : mesh.volumes[vi].surf_indices) {
    if (si >= mesh.surfaces.size()) continue;
    for (const auto& t : mesh.surfaces[si].tris) {
      b.expand(mesh.nodes[t[0]]); b.expand(mesh.nodes[t[1]]); b.expand(mesh.nodes[t[2]]);
    }
  }
  return b;
}

// Detect closed (sphere/torus) or multi-loop (cylinder/hole) patches in O(T)
// so Gmsh can skip doomed non-classified CreateGeometry attempts.
MeshTopoHint analyze_mesh_topology(const FacetModel& mesh) {
  MeshTopoHint hint;
  for (const auto& s : mesh.surfaces) {
    if (s.tris.empty()) continue;
    std::unordered_map<std::uint64_t, int> edge_cnt;
    edge_cnt.reserve(s.tris.size() * 2);
    for (const auto& t : s.tris) {
      for (int k = 0; k < 3; ++k) {
        std::uint32_t a = t[static_cast<std::size_t>(k)];
        std::uint32_t b = t[static_cast<std::size_t>((k + 1) % 3)];
        if (a > b) std::swap(a, b);
        ++edge_cnt[(static_cast<std::uint64_t>(a) << 32) | b];
      }
    }
    std::unordered_map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> adj;
    std::unordered_map<std::uint32_t, int> deg;
    std::size_t bedges = 0;
    for (const auto& [ek, cnt] : edge_cnt) {
      if (cnt != 1) continue;
      ++bedges;
      const auto u = static_cast<std::uint32_t>(ek >> 32);
      const auto v = static_cast<std::uint32_t>(ek & 0xFFFFFFFFULL);
      if (++deg[u] > 2 || ++deg[v] > 2) hint.needs_classify = true;
      auto add_nbr = [&](std::uint32_t p, std::uint32_t q) {
        auto& e = adj[p];
        if (deg[p] == 1) e.first = q;
        else e.second = q;
      };
      add_nbr(u, v); add_nbr(v, u);
    }
    if (bedges == 0) {
      hint.needs_classify = true;
      bool any_sharp = false;
      std::unordered_map<std::uint64_t, Vec3> edge_nrm;
      edge_nrm.reserve(s.tris.size() * 2);
      for (const auto& t : s.tris) {
        const Vec3 n = normalized(cross(mesh.nodes[t[1]] - mesh.nodes[t[0]],
                                        mesh.nodes[t[2]] - mesh.nodes[t[0]]));
        for (int k = 0; k < 3 && !any_sharp; ++k) {
          std::uint32_t a = t[static_cast<std::size_t>(k)];
          std::uint32_t b = t[static_cast<std::size_t>((k + 1) % 3)];
          if (a > b) std::swap(a, b);
          const auto [it, ins] = edge_nrm.emplace((static_cast<std::uint64_t>(a) << 32) | b, n);
          if (!ins && dot(it->second, n) < 0.7660444) any_sharp = true;  // > 40 deg crease
        }
      }
      if (!any_sharp && s.tris.size() >= 16) hint.has_smooth_closed = true;
      continue;
    }
    if (hint.needs_classify) continue;
    std::set<std::uint32_t> vis;
    int loops = 0;
    for (const auto& [start, _] : adj) {
      if (!vis.insert(start).second) continue;
      if (++loops > 1) { hint.needs_classify = true; break; }
      std::uint32_t prev = start, cur = adj[start].first;
      while (cur != start && vis.insert(cur).second) {
        const auto& nb = adj[cur];
        const std::uint32_t nxt = (nb.first == prev) ? nb.second : nb.first;
        prev = cur; cur = nxt;
      }
    }
  }
  return hint;
}

Result<FacetModel> build_remeshed_facet_model(const FacetModel& orig,
                                              const GmshMshData& msh,
                                              const FacetingSpec& spec,
                                              bool classified) {
  FacetModel out;
  out.faceting_tol = orig.faceting_tol;
  out.geometry_resabs = orig.geometry_resabs;

  std::unordered_map<int, std::size_t> msh_surf_by_tag;
  for (std::size_t mi = 0; mi < msh.surfaces.size(); ++mi) {
    msh_surf_by_tag[msh.surfaces[mi].tag] = mi;
  }
  bool exact_tags = !classified && msh.surfaces.size() == orig.surfaces.size();
  if (exact_tags) {
    for (std::size_t si = 0; si < orig.surfaces.size(); ++si) {
      if (msh_surf_by_tag.count(static_cast<int>(si + 1)) == 0) { exact_tags = false; break; }
    }
  }

  if (exact_tags) {
    out.volumes = orig.volumes;
    out.surfaces = orig.surfaces;
    for (std::size_t si = 0; si < out.surfaces.size(); ++si) {
      out.surfaces[si].tris = msh.surfaces[msh_surf_by_tag[static_cast<int>(si + 1)]].tris;
    }
    std::unordered_map<int, std::size_t> msh_vol_by_tag;
    for (std::size_t mv = 0; mv < msh.volumes.size(); ++mv) {
      msh_vol_by_tag[msh.volumes[mv].tag] = mv;
    }
    for (std::size_t vi = 0; vi < out.volumes.size(); ++vi) {
      out.volumes[vi].tets.clear();
      if (auto it = msh_vol_by_tag.find(static_cast<int>(vi + 1)); it != msh_vol_by_tag.end()) {
        out.volumes[vi].tets = msh.volumes[it->second].tets;
      }
    }
  } else {
    out.volumes.resize(orig.volumes.size());
    for (std::size_t vi = 0; vi < orig.volumes.size(); ++vi) {
      out.volumes[vi].global_id = orig.volumes[vi].global_id;
      out.volumes[vi].name = orig.volumes[vi].name;
      out.volumes[vi].material = orig.volumes[vi].material;
    }
    out.surfaces.resize(msh.surfaces.size());
    for (std::size_t si = 0; si < msh.surfaces.size(); ++si) {
      out.surfaces[si].global_id = static_cast<std::uint32_t>(si + 1);
      out.surfaces[si].tris = msh.surfaces[si].tris;
    }
    const double diag = std::max(1e-6, facet_model_bbox(orig).diagonal());
    std::vector<bool> mv_used(msh.volumes.size(), false);
    for (std::size_t vi = 0; vi < orig.volumes.size() && !msh.volumes.empty(); ++vi) {
      const BBox ob = volume_bbox_of(orig, vi);
      std::size_t best_mv = std::numeric_limits<std::size_t>::max();
      double best_score = std::numeric_limits<double>::infinity();
      for (std::size_t mv = 0; mv < msh.volumes.size(); ++mv) {
        if (mv_used[mv]) continue;
        const double score = detail::bbox_max_corner_diff(ob, msh.volumes[mv].bbox) / diag;
        if (score < best_score) { best_score = score; best_mv = mv; }
      }
      if (best_mv != std::numeric_limits<std::size_t>::max()) {
        mv_used[best_mv] = true;
        out.volumes[vi].tets = msh.volumes[best_mv].tets;
        for (int stag : msh.volumes[best_mv].surface_tags) {
          const int ast = std::abs(stag);
          auto it = msh_surf_by_tag.find(ast);
          if (it == msh_surf_by_tag.end()) continue;
          const std::uint32_t si = static_cast<std::uint32_t>(it->second);
          out.volumes[vi].surf_indices.push_back(si);
          if (stag < 0) out.surfaces[si].rev_vol = static_cast<std::int32_t>(vi);
          else if (out.surfaces[si].fwd_vol < 0) out.surfaces[si].fwd_vol = static_cast<std::int32_t>(vi);
          else out.surfaces[si].rev_vol = static_cast<std::int32_t>(vi);
        }
      }
    }
  }

  out.nodes = detail::compact_referenced_nodes(msh.nodes, out.surfaces, out.volumes);
  orient_volumes_outward(out);
  std::size_t total_tris = 0;
  for (const auto& s : out.surfaces) total_tris += s.tris.size();
  if (total_tris == 0) {
    return Result<FacetModel>::err(ErrorCode::FacetingError,
                                   "Gmsh discrete remesh produced no surface triangles");
  }
  if (spec.generate_volume_tets && total_tetrahedra(out) == 0) {
    return Result<FacetModel>::err(ErrorCode::FacetingError,
                                   "Gmsh discrete remesh produced no 3D tetrahedra");
  }
  return Result<FacetModel>::ok(std::move(out));
}

Result<FacetModel> remesh_single_batch_gmsh(const std::string& gmsh_bin,
                                          const FacetModel& in_mesh,
                                          const FacetingSpec& spec,
                                          const BBox& global_bbox,
                                          int worker_threads) {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  RemeshTempGuard tmp{std::filesystem::temp_directory_path() /
                      ("cad2dagmc_remesh_" + std::to_string(::getpid()) + "_" +
                       std::to_string(stamp) + "_" + std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id())))};
  std::error_code ec;
  std::filesystem::create_directories(tmp.dir, ec);
  if (ec) return Result<FacetModel>::err(ErrorCode::IoError, "Failed to create Gmsh remesh temp directory");

  const std::filesystem::path in_msh = tmp.dir / "in.msh";
  const std::filesystem::path geo_path = tmp.dir / "remesh.geo";
  const std::filesystem::path out_msh = tmp.dir / "out.msh";
  if (Status wst = write_facet_model_msh(in_mesh, in_msh.string(), false, {}, {}, true); wst.is_err()) {
    return Result<FacetModel>::err(wst.error().code, wst.error().message);
  }

  std::vector<std::pair<BBox, FacetingOverride>> overrides;
  for (const auto& [vid, ov] : spec.per_volume) {
    for (std::size_t vi = 0; vi < in_mesh.volumes.size(); ++vi) {
      if (in_mesh.volumes[vi].global_id == vid.value) overrides.emplace_back(volume_bbox_of(in_mesh, vi), ov);
    }
  }
  for (const auto& [sid, ov] : spec.per_surface) {
    for (const auto& s : in_mesh.surfaces) {
      if (s.global_id == sid.value) {
        BBox sb;
        for (const auto& t : s.tris) { sb.expand(in_mesh.nodes[t[0]]); sb.expand(in_mesh.nodes[t[1]]); sb.expand(in_mesh.nodes[t[2]]); }
        overrides.emplace_back(sb, ov);
      }
    }
  }

  const MeshTopoHint hint = analyze_mesh_topology(in_mesh);
  struct AttemptPlan { bool classify; int reparam; bool safe_fallback; };
  std::vector<AttemptPlan> plans;
  if (!hint.needs_classify) {
    plans.push_back({false, 0, false});
    plans.push_back({true, hint.has_smooth_closed ? 1 : 0, false});
    plans.push_back({true, 0, true});
  } else {
    plans.push_back({true, hint.has_smooth_closed ? 1 : 0, false});
    if (!hint.has_smooth_closed) plans.push_back({true, 1, false});
    plans.push_back({true, 0, true});
  }

  bool classified = false;
  Status last_err = Status::ok();
  for (const AttemptPlan& p : plans) {
    std::filesystem::remove(out_msh, ec);
    classified = p.classify;
    const int nthreads = p.safe_fallback ? 1 : std::max(1, worker_threads);
    std::ofstream geo_out(geo_path);
    if (!geo_out) return Result<FacetModel>::err(ErrorCode::IoError, "Failed to write Gmsh remesh .geo");
    std::ostringstream out;
    out << std::setprecision(12)
        << "General.NumThreads = " << nthreads << ";\nMesh.MaxNumThreads1D = " << nthreads << ";\n"
        << "Mesh.MaxNumThreads2D = " << nthreads << ";\nMesh.MaxNumThreads3D = " << nthreads << ";\n"
        << "Merge \"in.msh\";\nCreateTopology;\n";
    if (p.classify) out << "ClassifySurfaces{40 * Pi / 180, 1, " << p.reparam << ", 180 * Pi / 180};\n";
    out << "CreateGeometry;\n";
    detail::append_gmsh_sizing_and_solve(out, global_bbox, spec, overrides, p.safe_fallback, false, "out.msh");
    geo_out << out.str();
    geo_out.close();

    std::string gmsh_log;
    last_err = detail::run_gmsh_process(gmsh_bin, tmp.dir, geo_path, nthreads, spec.cancel, gmsh_log);
    if (last_err.is_ok()) break;
    if (last_err.error().code == ErrorCode::Cancelled) {
      return Result<FacetModel>::err(last_err.error().code, last_err.error().message);
    }
  }
  if (last_err.is_err()) return Result<FacetModel>::err(last_err.error().code, last_err.error().message);

  auto parsed = parse_gmsh_msh4(out_msh.string());
  if (parsed.is_err()) return Result<FacetModel>::err(parsed.error().code, parsed.error().message);
  return build_remeshed_facet_model(in_mesh, parsed.value(), spec, classified);
}

struct BatchData {
  FacetModel mesh;
  std::vector<std::size_t> orig_vol_indices;
  std::size_t tri_count = 0;
};

std::vector<BatchData> build_parallel_batches(const FacetModel& in_mesh, int max_batches) {
  const std::size_t V = in_mesh.volumes.size();
  const std::size_t S = in_mesh.surfaces.size();
  std::vector<int> parent(V);
  std::iota(parent.begin(), parent.end(), 0);
  auto find_root = [&](int x) {
    while (parent[x] != x) { parent[x] = parent[parent[x]]; x = parent[x]; }
    return x;
  };
  for (const auto& s : in_mesh.surfaces) {
    if (s.fwd_vol >= 0 && s.rev_vol >= 0 && s.fwd_vol != s.rev_vol) {
      const int ra = find_root(s.fwd_vol), rb = find_root(s.rev_vol);
      if (ra != rb) parent[rb] = ra;
    }
  }
  std::unordered_map<int, std::size_t> comp_slot;
  struct Comp { std::vector<std::size_t> vols; std::size_t tris = 0; };
  std::vector<Comp> comps;
  for (std::size_t vi = 0; vi < V; ++vi) {
    const int r = find_root(static_cast<int>(vi));
    auto [it, ins] = comp_slot.emplace(r, comps.size());
    if (ins) comps.emplace_back();
    comps[it->second].vols.push_back(vi);
  }
  for (const auto& s : in_mesh.surfaces) {
    if (s.fwd_vol >= 0) comps[comp_slot[find_root(s.fwd_vol)]].tris += s.tris.size();
    else if (s.rev_vol >= 0) comps[comp_slot[find_root(s.rev_vol)]].tris += s.tris.size();
  }
  for (const auto& s : in_mesh.surfaces) {
    if (s.fwd_vol < 0 && s.rev_vol < 0) return {};  // orphan surfaces fall back to single batch
  }
  if (comps.size() <= 1 || max_batches <= 1) return {};

  std::sort(comps.begin(), comps.end(), [](const Comp& a, const Comp& b) { return a.tris > b.tris; });
  const std::size_t W = std::min<std::size_t>(comps.size(), static_cast<std::size_t>(max_batches));
  std::vector<std::size_t> load(W, 0);
  std::vector<std::vector<std::size_t>> bin_vols(W);
  for (const auto& c : comps) {
    const std::size_t bi = static_cast<std::size_t>(std::min_element(load.begin(), load.end()) - load.begin());
    load[bi] += c.tris;
    bin_vols[bi].insert(bin_vols[bi].end(), c.vols.begin(), c.vols.end());
  }

  std::vector<int> vol_to_bin(V, 0);
  for (std::size_t bi = 0; bi < W; ++bi) {
    for (std::size_t vi : bin_vols[bi]) vol_to_bin[vi] = static_cast<int>(bi);
  }
  std::vector<BatchData> out(W);
  std::vector<std::unordered_map<std::uint32_t, std::uint32_t>> g2l_vol(W);
  for (std::size_t bi = 0; bi < W; ++bi) {
    out[bi].mesh.faceting_tol = in_mesh.faceting_tol;
    out[bi].mesh.geometry_resabs = in_mesh.geometry_resabs;
    out[bi].orig_vol_indices = bin_vols[bi];
    out[bi].tri_count = load[bi];
    out[bi].mesh.volumes.reserve(bin_vols[bi].size());
    for (std::size_t vi : bin_vols[bi]) {
      g2l_vol[bi][static_cast<std::uint32_t>(vi)] = static_cast<std::uint32_t>(out[bi].mesh.volumes.size());
      FacetVolume v = in_mesh.volumes[vi];
      v.surf_indices.clear(); v.tets.clear();
      out[bi].mesh.volumes.push_back(std::move(v));
    }
  }
  for (std::size_t si = 0; si < S; ++si) {
    const FacetSurface& src = in_mesh.surfaces[si];
    const int bi = (src.fwd_vol >= 0) ? vol_to_bin[src.fwd_vol] : vol_to_bin[src.rev_vol];
    FacetSurface dst = src;
    const auto lsi = static_cast<std::uint32_t>(out[bi].mesh.surfaces.size());
    if (src.fwd_vol >= 0) {
      const std::uint32_t lvi = g2l_vol[bi][static_cast<std::uint32_t>(src.fwd_vol)];
      dst.fwd_vol = static_cast<std::int32_t>(lvi);
      out[bi].mesh.volumes[lvi].surf_indices.push_back(lsi);
    }
    if (src.rev_vol >= 0) {
      const std::uint32_t lvi = g2l_vol[bi][static_cast<std::uint32_t>(src.rev_vol)];
      dst.rev_vol = static_cast<std::int32_t>(lvi);
      out[bi].mesh.volumes[lvi].surf_indices.push_back(lsi);
    }
    out[bi].mesh.surfaces.push_back(std::move(dst));
  }
  for (auto& b : out) {
    b.mesh.nodes = detail::compact_referenced_nodes(in_mesh.nodes, b.mesh.surfaces, b.mesh.volumes);
  }
  return out;
}

}  // namespace

Result<FacetModel> remesh_facet_model_gmsh(const FacetModel& in_mesh, const FacetingSpec& spec) {
  const std::string gmsh_bin = find_gmsh_executable();
  if (gmsh_bin.empty()) {
    return Result<FacetModel>::err(ErrorCode::FacetingError,
                                   "Gmsh executable not found on PATH or /usr/bin/gmsh. Install 'gmsh' to remesh .h5m/discrete models.");
  }
  if (in_mesh.nodes.empty() || in_mesh.surfaces.empty()) {
    return Result<FacetModel>::err(ErrorCode::InvalidArgument, "Cannot remesh an empty FacetModel");
  }
  const BBox global_bbox = facet_model_bbox(in_mesh);
  const int total_threads = detail::resolve_gmsh_threads(spec);
  std::vector<BatchData> batches = build_parallel_batches(in_mesh, spec.parallel ? total_threads : 1);
  if (batches.size() <= 1) {
    return remesh_single_batch_gmsh(gmsh_bin, in_mesh, spec, global_bbox, total_threads);
  }

  const int per_worker_threads = std::max(1, total_threads / static_cast<int>(batches.size()));
  std::vector<Result<FacetModel>> results;
  results.reserve(batches.size());
  for (std::size_t i = 0; i < batches.size(); ++i) {
    results.push_back(Result<FacetModel>::err(ErrorCode::FacetingError, "Not run"));
  }
  std::vector<std::thread> workers;
  workers.reserve(batches.size());
  for (std::size_t bi = 0; bi < batches.size(); ++bi) {
    workers.emplace_back([&, bi]() {
      results[bi] = remesh_single_batch_gmsh(gmsh_bin, batches[bi].mesh, spec, global_bbox, per_worker_threads);
    });
  }
  for (auto& w : workers) w.join();

  FacetModel merged;
  merged.faceting_tol = in_mesh.faceting_tol;
  merged.geometry_resabs = in_mesh.geometry_resabs;
  merged.volumes.resize(in_mesh.volumes.size());
  for (std::size_t bi = 0; bi < batches.size(); ++bi) {
    if (results[bi].is_err()) return Result<FacetModel>::err(results[bi].error().code, results[bi].error().message);
    FacetModel& sub = results[bi].value();
    const auto node_off = static_cast<std::uint32_t>(merged.nodes.size());
    const auto surf_off = static_cast<std::uint32_t>(merged.surfaces.size());
    merged.nodes.insert(merged.nodes.end(), sub.nodes.begin(), sub.nodes.end());
    for (std::size_t lvi = 0; lvi < sub.volumes.size(); ++lvi) {
      const std::size_t ovi = batches[bi].orig_vol_indices[lvi];
      FacetVolume mv = std::move(sub.volumes[lvi]);
      for (std::uint32_t& si : mv.surf_indices) si += surf_off;
      for (auto& tet : mv.tets) for (int k = 0; k < 4; ++k) tet[static_cast<std::size_t>(k)] += node_off;
      merged.volumes[ovi] = std::move(mv);
    }
    for (auto& s : sub.surfaces) {
      s.global_id = static_cast<std::uint32_t>(merged.surfaces.size() + 1);
      for (auto& t : s.tris) for (int k = 0; k < 3; ++k) t[static_cast<std::size_t>(k)] += node_off;
      if (s.fwd_vol >= 0) s.fwd_vol = static_cast<std::int32_t>(batches[bi].orig_vol_indices[static_cast<std::size_t>(s.fwd_vol)]);
      if (s.rev_vol >= 0) s.rev_vol = static_cast<std::int32_t>(batches[bi].orig_vol_indices[static_cast<std::size_t>(s.rev_vol)]);
      merged.surfaces.push_back(std::move(s));
    }
  }
  return Result<FacetModel>::ok(std::move(merged));
}

}  // namespace cad2dagmc
