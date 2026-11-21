// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/geom/healer.hpp"

#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepTools_History.hxx>
#include <BRep_Builder.hxx>
#include <GProp_GProps.hxx>
#include <ShapeFix_Shape.hxx>
#include <ShapeFix_Solid.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>

#include <cmath>
#include <vector>

namespace cad2dagmc::geom {
namespace {

struct SolidSignature {
  double volume = 0.0;
  Vec3 center;
  BBox bbox;
};

SolidSignature compute_signature(const TopoDS_Shape& solid, const BBox& bbox) {
  GProp_GProps props;
  BRepGProp::VolumeProperties(solid, props);
  const gp_Pnt cm = props.CentreOfMass();
  return SolidSignature{props.Mass(), {cm.X(), cm.Y(), cm.Z()}, bbox};
}

bool is_duplicate(const SolidSignature& a, const SolidSignature& b, double tol) {
  const double vtol = std::max(tol, std::abs(a.volume) * 1e-6);
  if (std::abs(std::abs(a.volume) - std::abs(b.volume)) > vtol) {
    return false;
  }
  const double ctol = std::max(tol * 10.0, a.bbox.diagonal() * 1e-6);
  return length(a.center - b.center) <= ctol &&
         length(a.bbox.lo - b.bbox.lo) <= ctol &&
         length(a.bbox.hi - b.bbox.hi) <= ctol;
}

}  // namespace

Result<HealReport> heal_model(Model& model, const HealOptions& opts) {
  if (model.empty()) {
    return Result<HealReport>::err(ErrorCode::InvalidArgument,
                                   "Cannot heal an empty Model");
  }

  HealReport report;
  report.solids_in = model.volumes().size();

  BRep_Builder builder;
  TopoDS_Compound out_comp;
  builder.MakeCompound(out_comp);

  Handle(BRepTools_History) history = new BRepTools_History();
  std::vector<SolidSignature> kept_sigs;

  for (const VolumeInfo& vinfo : model.volumes()) {
    TopoDS_Solid solid = model.solid_shape(vinfo.id);
    if (solid.IsNull()) {
      continue;
    }

    TopoDS_Shape cur = solid;

    // 1. Fix inverted / negative-volume solids before ShapeFix_Shape.
    if (opts.fix_negative_volumes) {
      GProp_GProps props;
      BRepGProp::VolumeProperties(cur, props);
      if (props.Mass() < 0.0) {
        cur.Reverse();
        ++report.inverted_fixed;
      }
    }

    // 2. General ShapeFix_Shape (wire/face/edge repair)
    Handle(ShapeFix_Shape) sfix = new ShapeFix_Shape(cur);
    sfix->SetPrecision(opts.tolerance);
    sfix->SetMaxTolerance(std::max(opts.tolerance * 100.0, 1e-4));
    sfix->SetMinTolerance(opts.tolerance * 0.1);
    sfix->Perform();
    TopoDS_Shape fixed = sfix->Shape();
    if (!fixed.IsNull() && !fixed.IsSame(cur)) {
      cur = fixed;
      ++report.fixed_solids;
    }

    // 3. Optional unify same-domain faces (off by default)
    if (opts.unify_same_domain) {
      ShapeUpgrade_UnifySameDomain unifier(cur, Standard_True, Standard_True,
                                           Standard_False);
      unifier.SetLinearTolerance(opts.tolerance);
      unifier.Build();
      if (!unifier.Shape().IsNull()) {
        cur = unifier.Shape();
      }
    }

    // 4. Duplicate solid removal
    const SolidSignature sig = compute_signature(cur, vinfo.bbox);
    if (opts.remove_duplicates) {
      bool dup = false;
      for (const SolidSignature& prev : kept_sigs) {
        if (is_duplicate(sig, prev, opts.tolerance)) {
          dup = true;
          break;
        }
      }
      if (dup) {
        history->Remove(solid);
        ++report.duplicates_removed;
        report.issues.push_back(
            HealIssue{vinfo.id, "duplicate_removed",
                      "Removed duplicate solid '" + vinfo.name + "'"});
        continue;
      }
    }
    kept_sigs.push_back(sig);

    // 5. Validate with BRepCheck_Analyzer
    BRepCheck_Analyzer check(cur);
    if (!check.IsValid()) {
      ++report.invalid_solids;
      report.issues.push_back(
          HealIssue{vinfo.id, "invalid_solid",
                    "Solid '" + vinfo.name + "' still has BRepCheck warnings"});
    }

    if (!cur.IsSame(solid)) {
      history->AddModified(solid, cur);
    }
    builder.Add(out_comp, cur);
  }

  Status st = model.apply_operation(out_comp, history);
  if (st.is_err()) {
    return Result<HealReport>::err(st.error().code, st.error().message);
  }
  report.solids_out = model.volumes().size();
  return Result<HealReport>::ok(std::move(report));
}

}  // namespace cad2dagmc::geom
