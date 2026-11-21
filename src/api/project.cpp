// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/api/project.hpp"

#include <optional>
#include <utility>

#include "cad2dagmc/dagmc/companion_io.hpp"
#include "cad2dagmc/dagmc/dagmc_model.hpp"
#include "cad2dagmc/dagmc/h5m_writer.hpp"
#include "cad2dagmc/dagmc/materials.hpp"
#include "cad2dagmc/facet/facet_import.hpp"
#include "cad2dagmc/facet/faceting.hpp"
#include "cad2dagmc/geom/cad_import.hpp"
#include "cad2dagmc/geom/healer.hpp"
#include "cad2dagmc/geom/imprint.hpp"
#include "cad2dagmc/geom/model.hpp"
#include "cad2dagmc/geom/persistence.hpp"
#include "cad2dagmc/verify/verify.hpp"

namespace cad2dagmc::api {
namespace {

geom::OverlapPolicy parse_overlap_policy(std::string_view s) {
  if (s == "ignore")   return geom::OverlapPolicy::Ignore;
  if (s == "priority") return geom::OverlapPolicy::Priority;
  if (s == "split")    return geom::OverlapPolicy::Split;
  return geom::OverlapPolicy::Error;
}

BoundaryKind parse_bc_kind(std::string_view s) {
  if (s == "vacuum" || s == "Vacuum")     return BoundaryKind::Vacuum;
  if (s == "white" || s == "White")       return BoundaryKind::White;
  if (s == "periodic" || s == "Periodic") return BoundaryKind::Periodic;
  return BoundaryKind::Reflecting;
}

VerifySummary to_verify_summary(const verify::VerifyReport& r) {
  VerifySummary out;
  out.passed = r.passed;
  out.watertight = r.watertight;
  out.total_volumes = r.total_volumes;
  out.total_surfaces = r.total_surfaces;
  out.total_triangles = r.total_triangles;
  out.total_open_edges = r.total_open_edges;
  out.total_ray_leaks = r.total_ray_leaks;
  out.total_faceted_overlaps = r.total_faceted_overlaps;
  out.text_report = verify::format_verify_report_text(r);
  for (const auto& iss : r.issues) {
    const char* sev = (iss.severity == verify::Severity::Info)
                          ? "info"
                          : (iss.severity == verify::Severity::Warning ? "warning" : "error");
    out.issues.push_back(
        IssueSummary{sev, iss.code, iss.entity_id, iss.location, iss.message});
  }
  return out;
}

}  // namespace

struct Project::Impl {
  LengthUnit working_unit = LengthUnit::Centimeter;
  geom::Model geom_model;
  std::optional<DagmcModel> dagmc_model;
  std::optional<verify::VerifyReport> last_verify;
  bool want_graveyard = false;
  GraveyardOptions graveyard_opts;

  explicit Impl(LengthUnit u) : working_unit(u), geom_model(u) {}
};

Project::Project(LengthUnit working_unit)
    : impl_(std::make_unique<Impl>(working_unit)) {}

Project::~Project() = default;
Project::Project(Project&&) noexcept = default;
Project& Project::operator=(Project&&) noexcept = default;

Status Project::import_cad(std::string_view filepath) {
  const geom::CadFormat fmt = geom::probe_cad_format(filepath);
  if (fmt == geom::CadFormat::Stl || fmt == geom::CadFormat::Obj ||
      fmt == geom::CadFormat::Ply || fmt == geom::CadFormat::Off) {
    FacetImportOptions fopts;
    fopts.working_unit = impl_->working_unit;
    auto fres = import_faceted_file(filepath, fopts);
    if (fres.is_err()) {
      return Status::err(fres.error().code, fres.error().message);
    }
    impl_->dagmc_model = make_dagmc_model(std::move(fres.value()));
    impl_->last_verify.reset();
    return Status::ok();
  }

  geom::CadImportOptions opts;
  opts.working_unit = impl_->working_unit;
  auto res = geom::import_cad(filepath, opts);
  if (res.is_err()) {
    return Status::err(res.error().code, res.error().message);
  }
  impl_->geom_model = std::move(res.value());
  impl_->dagmc_model.reset();
  impl_->last_verify.reset();
  return Status::ok();
}

Status Project::import_brep_bytes(std::string_view brep_data) {
  geom::CadImportOptions opts;
  opts.working_unit = impl_->working_unit;
  auto res = geom::import_brep_bytes(brep_data, opts);
  if (res.is_err()) {
    return Status::err(res.error().code, res.error().message);
  }
  impl_->geom_model = std::move(res.value());
  impl_->dagmc_model.reset();
  impl_->last_verify.reset();
  return Status::ok();
}

Status Project::heal(double tolerance, bool unify_faces) {
  geom::HealOptions opts;
  opts.tolerance = tolerance;
  opts.unify_same_domain = unify_faces;
  auto res = geom::heal_model(impl_->geom_model, opts);
  if (res.is_err()) {
    return Status::err(res.error().code, res.error().message);
  }
  return Status::ok();
}

Status Project::imprint(double fuzzy,
                        std::string_view overlaps_policy,
                        ProgressSink progress,
                        CancelToken cancel) {
  geom::ImprintOptions opts;
  opts.fuzzy = fuzzy;
  opts.overlaps = parse_overlap_policy(overlaps_policy);
  opts.progress = std::move(progress);
  opts.cancel = std::move(cancel);
  auto res = geom::imprint_and_merge(impl_->geom_model, opts);
  if (res.is_err()) {
    return Status::err(res.error().code, res.error().message);
  }
  return Status::ok();
}

std::size_t Project::assign_from_cad_names() {
  return cad2dagmc::assign_from_cad_names(impl_->geom_model).assigned;
}

std::size_t Project::assign_material_by_glob(std::string_view pattern,
                                             std::string_view material,
                                             bool overwrite) {
  return cad2dagmc::assign_material_by_glob(impl_->geom_model, pattern, material,
                                            overwrite)
      .assigned;
}

std::size_t Project::assign_material_by_color(Rgb color,
                                              std::string_view material,
                                              float tol,
                                              bool overwrite) {
  return cad2dagmc::assign_material_by_color(impl_->geom_model, color, material,
                                             tol, overwrite)
      .assigned;
}

std::size_t Project::assign_material(const std::vector<std::uint32_t>& volume_ids,
                                     std::string_view material,
                                     bool overwrite) {
  std::vector<VolumeId> ids;
  ids.reserve(volume_ids.size());
  for (std::uint32_t raw : volume_ids) ids.push_back(VolumeId{raw});
  return cad2dagmc::assign_material_to_volumes(impl_->geom_model, ids, material,
                                               overwrite)
      .assigned;
}

std::vector<std::uint32_t> Project::unassigned_volumes() const {
  std::vector<std::uint32_t> out;
  for (VolumeId id : cad2dagmc::find_unassigned_volumes(impl_->geom_model)) {
    out.push_back(id.value);
  }
  return out;
}

std::size_t Project::assign_bc_by_plane(Vec3 point,
                                        Vec3 normal,
                                        std::string_view kind,
                                        double tol) {
  return cad2dagmc::assign_bc_by_plane(impl_->geom_model, point, normal,
                                       parse_bc_kind(kind), tol);
}

void Project::enable_graveyard(double margin_fraction,
                               double margin_abs,
                               double thickness) {
  impl_->want_graveyard = true;
  impl_->graveyard_opts = GraveyardOptions{margin_fraction, margin_abs, thickness};
}

Status Project::facet(double deflection,
                      double angular_deg,
                      ProgressSink progress,
                      CancelToken cancel) {
  FacetingSpec spec;
  spec.deflection = deflection;
  spec.angular_deg = angular_deg;
  spec.progress = std::move(progress);
  spec.cancel = std::move(cancel);

  auto fres = facet_geom_model(impl_->geom_model, spec);
  if (fres.is_err()) {
    return Status::err(fres.error().code, fres.error().message);
  }
  FacetModel mesh = std::move(fres.value().model);
  if (impl_->want_graveyard) {
    Status gst = add_graveyard(mesh, impl_->graveyard_opts);
    if (gst.is_err()) {
      return gst;
    }
  }

  ProvenanceInfo prov;
  prov.working_unit = std::string(unit_name(impl_->geom_model.working_unit()));
  prov.source_unit = std::string(unit_name(impl_->geom_model.source_unit()));
  prov.unit_scale = impl_->geom_model.unit_scale();
  impl_->dagmc_model = make_dagmc_model(std::move(mesh), std::move(prov));
  impl_->last_verify.reset();
  return Status::ok();
}

Result<VerifySummary> Project::verify(std::size_t ray_samples,
                                      std::size_t overlap_samples,
                                      bool require_materials) {
  if (!impl_->dagmc_model.has_value()) {
    return Result<VerifySummary>::err(ErrorCode::InvalidArgument,
                                      "Run facet() before verify()");
  }
  verify::VerifyOptions vopts;
  vopts.ray_samples = ray_samples;
  vopts.overlap_samples = overlap_samples;
  vopts.require_materials = require_materials;
  impl_->last_verify = verify::verify_dagmc_model(*impl_->dagmc_model, vopts);
  return Result<VerifySummary>::ok(to_verify_summary(*impl_->last_verify));
}

Status Project::export_dagmc(std::string_view h5m_path,
                             std::string_view vtk_path,
                             std::string_view report_json_path) {
  if (!impl_->dagmc_model.has_value()) {
    return Status::err(ErrorCode::InvalidArgument,
                       "Run facet() before export_dagmc()");
  }
  Status st = write_h5m(*impl_->dagmc_model, h5m_path);
  if (st.is_err()) {
    return st;
  }
  if (!vtk_path.empty()) {
    Status vst = write_vtk(*impl_->dagmc_model, vtk_path);
    if (vst.is_err()) return vst;
  }
  if (!report_json_path.empty() && impl_->last_verify.has_value()) {
    Status jst = verify::write_verify_report_json(*impl_->last_verify, report_json_path);
    if (jst.is_err()) return jst;
  }
  return Status::ok();
}

Status Project::save(std::string_view project_dir) const {
  return geom::save_model_project(impl_->geom_model, project_dir);
}

Status Project::load(std::string_view project_dir) {
  auto res = geom::load_model_project(project_dir);
  if (res.is_err()) {
    return Status::err(res.error().code, res.error().message);
  }
  impl_->geom_model = std::move(res.value());
  impl_->dagmc_model.reset();
  impl_->last_verify.reset();
  return Status::ok();
}

std::vector<VolumeSummary> Project::volumes() const {
  std::vector<VolumeSummary> out;
  for (const auto& v : impl_->geom_model.volumes()) {
    out.push_back(VolumeSummary{v.id.value, v.name, v.material, v.color, v.volume, v.bbox});
  }
  return out;
}

std::vector<SurfaceSummary> Project::surfaces() const {
  std::vector<SurfaceSummary> out;
  for (const auto& s : impl_->geom_model.surfaces()) {
    out.push_back(SurfaceSummary{s.id.value, s.fwd_vol.value, s.rev_vol.value, s.area, s.bc});
  }
  return out;
}

BBox Project::bbox() const { return impl_->geom_model.bbox(); }

MeshBuffer Project::mesh_buffer() const {
  MeshBuffer buf;
  if (!impl_->dagmc_model.has_value()) {
    return buf;
  }
  const FacetModel& mesh = impl_->dagmc_model->mesh;
  buf.nodes = mesh.nodes;
  for (const FacetSurface& s : mesh.surfaces) {
    const std::uint32_t vid = (s.fwd_vol >= 0)
                                  ? mesh.volumes[s.fwd_vol].global_id
                                  : 0;
    for (const auto& t : s.tris) {
      buf.triangles.push_back(t);
      buf.tri_volume_ids.push_back(vid);
      buf.tri_surface_ids.push_back(s.global_id);
    }
  }
  if (impl_->last_verify.has_value()) {
    for (const auto& oe : impl_->last_verify->open_edge_coords) {
      buf.open_edges.emplace_back(oe.a, oe.b);
    }
  }
  return buf;
}

bool Project::has_geometry() const { return !impl_->geom_model.empty(); }
bool Project::has_facets() const { return impl_->dagmc_model.has_value(); }

}  // namespace cad2dagmc::api
