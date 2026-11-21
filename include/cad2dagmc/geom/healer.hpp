// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "cad2dagmc/core/entity_id.hpp"
#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/geom/model.hpp"

namespace cad2dagmc::geom {

struct HealOptions {
  double tolerance = 1e-6;
  bool unify_same_domain = false;  // Off by default (changes face counts)
  bool remove_duplicates = true;
  bool fix_negative_volumes = true;
};

struct HealIssue {
  VolumeId volume;
  std::string kind;
  std::string message;
};

struct HealReport {
  std::size_t solids_in = 0;
  std::size_t solids_out = 0;
  std::size_t fixed_solids = 0;
  std::size_t inverted_fixed = 0;
  std::size_t duplicates_removed = 0;
  std::size_t invalid_solids = 0;
  std::vector<HealIssue> issues;
};

// Heal and validate all solids in `model` in place, preserving persistent IDs.
Result<HealReport> heal_model(Model& model, const HealOptions& opts = {});

}  // namespace cad2dagmc::geom
