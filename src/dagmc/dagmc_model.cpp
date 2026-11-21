// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/dagmc/dagmc_model.hpp"

#include <unordered_map>
#include <utility>

namespace cad2dagmc {

DagmcModel make_dagmc_model(FacetModel mesh) {
  DagmcModel model;
  model.mesh = std::move(mesh);

  std::unordered_map<std::string, std::uint32_t> group_by_name;
  for (std::uint32_t vi = 0; vi < model.mesh.volumes.size(); ++vi) {
    const std::string mat = model.mesh.volumes[vi].material.empty()
                                ? "vacuum"
                                : model.mesh.volumes[vi].material;
    const std::string gname =
        (mat.rfind("mat:", 0) == 0) ? mat : ("mat:" + mat);
    auto it = group_by_name.find(gname);
    if (it != group_by_name.end()) {
      model.groups[it->second].vol_indices.push_back(vi);
    } else {
      const std::uint32_t gi = static_cast<std::uint32_t>(model.groups.size());
      group_by_name[gname] = gi;
      model.groups.push_back(DagmcGroup{gi + 1, gname, {vi}});
    }
  }
  return model;
}

}  // namespace cad2dagmc
