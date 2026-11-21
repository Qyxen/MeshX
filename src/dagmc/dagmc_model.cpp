// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/dagmc/dagmc_model.hpp"

#include <unordered_map>
#include <utility>

namespace cad2dagmc {

DagmcModel make_dagmc_model(FacetModel mesh, ProvenanceInfo prov) {
  DagmcModel model;
  model.mesh = std::move(mesh);
  model.provenance = std::move(prov);

  std::unordered_map<std::string, std::uint32_t> group_by_name;
  auto get_or_add = [&](const std::string& gname) -> DagmcGroup& {
    auto it = group_by_name.find(gname);
    if (it != group_by_name.end()) {
      return model.groups[it->second];
    }
    const std::uint32_t gi = static_cast<std::uint32_t>(model.groups.size());
    group_by_name[gname] = gi;
    model.groups.push_back(DagmcGroup{gi + 1, gname, {}, {}});
    return model.groups.back();
  };

  for (std::uint32_t vi = 0; vi < model.mesh.volumes.size(); ++vi) {
    const std::string mat = model.mesh.volumes[vi].material.empty()
                                ? "vacuum"
                                : model.mesh.volumes[vi].material;
    const std::string gname =
        (mat.rfind("mat:", 0) == 0) ? mat : ("mat:" + mat);
    get_or_add(gname).vol_indices.push_back(vi);
  }

  for (std::uint32_t si = 0; si < model.mesh.surfaces.size(); ++si) {
    const std::string& bc = model.mesh.surfaces[si].bc;
    if (bc.empty()) {
      continue;
    }
    const std::string gname =
        (bc.rfind("boundary:", 0) == 0) ? bc : ("boundary:" + bc);
    get_or_add(gname).surf_indices.push_back(si);
  }

  return model;
}

}  // namespace cad2dagmc
