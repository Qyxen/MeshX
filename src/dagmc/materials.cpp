// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/dagmc/materials.hpp"

#include <BRepAdaptor_Surface.hxx>
#include <GeomAbs_SurfaceType.hxx>
#include <gp_Pln.hxx>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

#include "cad2dagmc/geom/queries.hpp"

namespace cad2dagmc {
namespace {

constexpr std::size_t kMaxBareMaterialNameLen = 27;  // "mat:" (4) + 27 + NUL = 32

void apply_material(geom::VolumeInfo& v,
                    std::string_view mat,
                    bool overwrite,
                    AssignmentReport& report) {
  if (!v.material.empty() && v.material != mat) {
    if (!overwrite) {
      report.conflicts.push_back(
          AssignmentConflict{v.id, v.material, std::string(mat)});
      return;
    }
  }
  v.material = std::string(mat);
  ++report.assigned;
}

// Append an axis-aligned box shell (12 triangles) to `mesh`.
// If `inward` is true, normals point inward (used for the graveyard inner wall).
void append_box_tris(FacetModel& mesh,
                     Vec3 lo,
                     Vec3 hi,
                     bool inward,
                     std::vector<std::array<std::uint32_t, 3>>& out_tris) {
  const std::uint32_t base = static_cast<std::uint32_t>(mesh.nodes.size());
  const std::array<Vec3, 8> corners = {{
      {lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z},
      {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z},
      {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z},
      {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z},
  }};
  for (const Vec3& p : corners) {
    mesh.nodes.push_back(p);
  }
  // 12 outward-oriented triangles for [lo, hi].
  static constexpr std::array<std::array<std::uint32_t, 3>, 12> kTris = {{
      {0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7},
      {0, 1, 5}, {0, 5, 4}, {2, 3, 7}, {2, 7, 6},
      {0, 4, 7}, {0, 7, 3}, {1, 2, 6}, {1, 6, 5},
  }};
  for (const auto& t : kTris) {
    if (inward) {
      out_tris.push_back({base + t[0], base + t[2], base + t[1]});
    } else {
      out_tris.push_back({base + t[0], base + t[1], base + t[2]});
    }
  }
}

}  // namespace

const char* boundary_kind_name(BoundaryKind kind) {
  switch (kind) {
    case BoundaryKind::Reflecting: return "Reflecting";
    case BoundaryKind::Vacuum:     return "Vacuum";
    case BoundaryKind::White:      return "White";
    case BoundaryKind::Periodic:   return "Periodic";
  }
  return "Reflecting";
}

Status validate_material_name(std::string_view name) {
  if (name.empty()) {
    return Status::err(ErrorCode::InvalidArgument, "Material name is empty");
  }
  if (name.rfind("mat:", 0) == 0) {
    name.remove_prefix(4);
  }
  if (name.empty() || name.size() > kMaxBareMaterialNameLen) {
    return Status::err(
        ErrorCode::InvalidArgument,
        "Material name '" + std::string(name) + "' exceeds 27-character DAGMC limit");
  }
  for (unsigned char c : name) {
    if (c < 0x20 || c > 0x7E) {
      return Status::err(ErrorCode::InvalidArgument,
                         "Material name contains non-ASCII characters");
    }
  }
  return Status::ok();
}

Status MaterialRegistry::add(const MaterialDef& def) {
  Status st = validate_material_name(def.name);
  if (st.is_err()) {
    return st;
  }
  if (find(def.name) != nullptr) {
    return Status::err(ErrorCode::InvalidArgument,
                       "Duplicate material name: " + def.name);
  }
  defs_.push_back(def);
  return Status::ok();
}

const MaterialDef* MaterialRegistry::find(std::string_view name) const {
  for (const MaterialDef& d : defs_) {
    if (d.name == name) {
      return &d;
    }
  }
  return nullptr;
}

AssignmentReport assign_from_cad_names(geom::Model& model, bool overwrite) {
  AssignmentReport report;
  for (geom::VolumeInfo& v : model.volumes_mut()) {
    if (v.name.rfind("mat:", 0) == 0 && v.name.size() > 4) {
      apply_material(v, std::string_view(v.name).substr(4), overwrite, report);
    }
  }
  return report;
}

AssignmentReport assign_material_by_glob(geom::Model& model,
                                         std::string_view pattern,
                                         std::string_view material,
                                         bool overwrite) {
  return assign_material_to_volumes(
      model, geom::select_volumes_by_glob(model, pattern), material, overwrite);
}

AssignmentReport assign_material_by_color(geom::Model& model,
                                          Rgb color,
                                          std::string_view material,
                                          float tol,
                                          bool overwrite) {
  return assign_material_to_volumes(
      model, geom::select_volumes_by_color(model, color, tol), material, overwrite);
}

AssignmentReport assign_material_to_volumes(geom::Model& model,
                                            const std::vector<VolumeId>& ids,
                                            std::string_view material,
                                            bool overwrite) {
  AssignmentReport report;
  for (VolumeId id : ids) {
    if (geom::VolumeInfo* v = model.find_volume(id)) {
      apply_material(*v, material, overwrite, report);
    }
  }
  return report;
}

std::vector<VolumeId> find_unassigned_volumes(const geom::Model& model) {
  std::vector<VolumeId> out;
  for (const geom::VolumeInfo& v : model.volumes()) {
    if (v.material.empty()) {
      out.push_back(v.id);
    }
  }
  return out;
}

std::size_t assign_bc_by_plane(geom::Model& model,
                               Vec3 plane_point,
                               Vec3 plane_normal,
                               BoundaryKind kind,
                               double tol) {
  const Vec3 n = normalized(plane_normal);
  if (length_sq(n) < 0.5) {
    return 0;
  }

  std::size_t count = 0;
  const std::string bc_str = boundary_kind_name(kind);
  for (geom::SurfaceInfo& s : model.surfaces_mut()) {
    if (s.kind != geom::SurfaceKind::Plane) {
      continue;
    }
    const TopoDS_Face face = model.face_shape(s.id);
    if (face.IsNull()) {
      continue;
    }
    const BRepAdaptor_Surface surf(face, Standard_False);
    if (surf.GetType() != GeomAbs_Plane) {
      continue;
    }
    const gp_Pln pln = surf.Plane();
    const gp_Dir fn = pln.Axis().Direction();
    const Vec3 fnorm = normalized({fn.X(), fn.Y(), fn.Z()});
    if (std::abs(dot(fnorm, n)) < 1.0 - 1e-4) {
      continue;
    }
    const gp_Pnt loc = pln.Location();
    const Vec3 fp{loc.X(), loc.Y(), loc.Z()};
    if (std::abs(dot(fp - plane_point, n)) <= tol) {
      s.bc = bc_str;
      ++count;
    }
  }
  return count;
}

Status validate_boundary_conditions(const geom::Model& model) {
  for (const geom::SurfaceInfo& s : model.surfaces()) {
    if (s.bc.empty()) {
      continue;
    }
    if (s.fwd_vol.valid() && s.rev_vol.valid()) {
      return Status::err(
          ErrorCode::VerificationError,
          "Boundary condition '" + s.bc + "' on surface " +
              std::to_string(s.id.value) +
              " is invalid: surface is shared by two volumes (must be exterior)",
          s.id.value);
    }
  }
  return Status::ok();
}

Status add_graveyard(FacetModel& mesh, const GraveyardOptions& opts) {
  if (mesh.nodes.empty() || mesh.volumes.empty()) {
    return Status::err(ErrorCode::InvalidArgument,
                       "Cannot add graveyard to an empty FacetModel");
  }
  if (opts.thickness <= 0.0) {
    return Status::err(ErrorCode::InvalidArgument,
                       "Graveyard thickness must be > 0");
  }
  for (const FacetVolume& v : mesh.volumes) {
    if (v.material == "Graveyard" || v.material == "mat:Graveyard") {
      return Status::err(ErrorCode::InvalidArgument,
                         "Model already contains a Graveyard volume");
    }
  }

  BBox bb;
  for (const Vec3& p : mesh.nodes) {
    bb.expand(p);
  }
  const double margin =
      (opts.margin_abs > 0.0) ? opts.margin_abs
                              : std::max(1.0, bb.diagonal() * opts.margin_fraction);

  const Vec3 inner_lo = {bb.lo.x - margin, bb.lo.y - margin, bb.lo.z - margin};
  const Vec3 inner_hi = {bb.hi.x + margin, bb.hi.y + margin, bb.hi.z + margin};
  const Vec3 outer_lo = {inner_lo.x - opts.thickness, inner_lo.y - opts.thickness,
                         inner_lo.z - opts.thickness};
  const Vec3 outer_hi = {inner_hi.x + opts.thickness, inner_hi.y + opts.thickness,
                         inner_hi.z + opts.thickness};

  const std::uint32_t vol_idx = static_cast<std::uint32_t>(mesh.volumes.size());
  const std::uint32_t inner_si = static_cast<std::uint32_t>(mesh.surfaces.size());
  const std::uint32_t outer_si = inner_si + 1;

  FacetSurface inner_surf;
  inner_surf.global_id = inner_si + 1;
  inner_surf.fwd_vol = static_cast<std::int32_t>(vol_idx);
  append_box_tris(mesh, inner_lo, inner_hi, /*inward=*/true, inner_surf.tris);

  FacetSurface outer_surf;
  outer_surf.global_id = outer_si + 1;
  outer_surf.fwd_vol = static_cast<std::int32_t>(vol_idx);
  append_box_tris(mesh, outer_lo, outer_hi, /*inward=*/false, outer_surf.tris);

  mesh.surfaces.push_back(std::move(inner_surf));
  mesh.surfaces.push_back(std::move(outer_surf));

  FacetVolume gvol;
  gvol.global_id = vol_idx + 1;
  gvol.name = "Graveyard";
  gvol.material = "Graveyard";
  gvol.surf_indices = {inner_si, outer_si};
  mesh.volumes.push_back(std::move(gvol));
  return Status::ok();
}

}  // namespace cad2dagmc
