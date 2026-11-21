// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/geom/cad_import.hpp"

#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BinTools.hxx>
#include <IGESCAFControl_Reader.hxx>
#include <IGESControl_Reader.hxx>
#include <Quantity_Color.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <STEPControl_Reader.hxx>
#include <ShapeFix_Solid.hxx>
#include <TCollection_AsciiString.hxx>
#include <TDF_Label.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <XCAFApp_Application.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace cad2dagmc::geom {
namespace {

std::string lower_ext(std::string_view path) {
  std::string ext = std::filesystem::path(path).extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

std::string read_header_bytes(std::string_view filepath, std::size_t max_bytes = 512) {
  std::ifstream in(std::string(filepath), std::ios::binary);
  if (!in) {
    return {};
  }
  std::string buf(max_bytes, '\0');
  in.read(buf.data(), static_cast<std::streamsize>(max_bytes));
  buf.resize(static_cast<std::size_t>(in.gcount()));
  return buf;
}

struct XcafSolidEntry {
  TopoDS_Shape solid;
  std::string name;
  Rgb color;
  bool has_color = false;
};

std::string label_name(const TDF_Label& lbl) {
  Handle(TDataStd_Name) attr;
  if (lbl.FindAttribute(TDataStd_Name::GetID(), attr) && !attr.IsNull()) {
    TCollection_AsciiString asc(attr->Get());
    return std::string(asc.ToCString());
  }
  return {};
}

// Sew open shells/faces into solids when a CAD file contains only surfaces.
TopoDS_Shape sew_to_solids(const TopoDS_Shape& shape, double tol) {
  BRepBuilderAPI_Sewing sewer(tol);
  sewer.Add(shape);
  sewer.Perform();
  const TopoDS_Shape sewn = sewer.SewedShape();

  BRep_Builder builder;
  TopoDS_Compound comp;
  builder.MakeCompound(comp);
  for (TopExp_Explorer exp(sewn, TopAbs_SOLID); exp.More(); exp.Next()) {
    builder.Add(comp, exp.Current());
  }
  for (TopExp_Explorer exp(sewn, TopAbs_SHELL, TopAbs_SOLID); exp.More(); exp.Next()) {
    ShapeFix_Solid fix;
    TopoDS_Solid solid = fix.SolidFromShell(TopoDS::Shell(exp.Current()));
    if (!solid.IsNull()) {
      builder.Add(comp, solid);
    }
  }
  return comp;
}

void collect_xcaf_solids(const Handle(XCAFDoc_ShapeTool)& st,
                         const Handle(XCAFDoc_ColorTool)& ct,
                         const TDF_Label& lbl,
                         const TopLoc_Location& parent_loc,
                         bool sew_shells,
                         double sewing_tol,
                         std::vector<XcafSolidEntry>& out) {
  TDF_Label ref = lbl;
  if (st->IsReference(lbl)) {
    st->GetReferredShape(lbl, ref);
  }
  const TopLoc_Location cur_loc = parent_loc * st->GetLocation(lbl);
  if (st->IsAssembly(ref)) {
    TDF_LabelSequence kids;
    st->GetComponents(ref, kids);
    for (Standard_Integer i = 1; i <= kids.Length(); ++i) {
      collect_xcaf_solids(st, ct, kids.Value(i), cur_loc, sew_shells, sewing_tol, out);
    }
    return;
  }

  TopoDS_Shape sh = st->GetShape(ref);
  if (sh.IsNull()) {
    return;
  }
  if (!cur_loc.IsIdentity()) {
    sh = sh.Moved(cur_loc);
  }

  std::string name = label_name(lbl);
  if (name.empty()) {
    name = label_name(ref);
  }

  Quantity_Color qcol;
  const bool has_col = ct->GetColor(lbl, XCAFDoc_ColorGen, qcol) ||
                       ct->GetColor(lbl, XCAFDoc_ColorSurf, qcol) ||
                       ct->GetColor(ref, XCAFDoc_ColorGen, qcol) ||
                       ct->GetColor(ref, XCAFDoc_ColorSurf, qcol);
  const Rgb rgb = has_col ? Rgb{static_cast<float>(qcol.Red()),
                                static_cast<float>(qcol.Green()),
                                static_cast<float>(qcol.Blue())}
                          : Rgb{};

  std::size_t added = 0;
  for (TopExp_Explorer exp(sh, TopAbs_SOLID); exp.More(); exp.Next()) {
    out.push_back(XcafSolidEntry{exp.Current(), name, rgb, has_col});
    ++added;
  }
  if (added == 0 && sew_shells) {
    TopoDS_Shape sewn = sew_to_solids(sh, sewing_tol);
    for (TopExp_Explorer exp(sewn, TopAbs_SOLID); exp.More(); exp.Next()) {
      out.push_back(XcafSolidEntry{exp.Current(), name, rgb, has_col});
    }
  }
}

LengthUnit detect_xcaf_unit(const Handle(TDocStd_Document)& doc,
                            LengthUnit fallback) {
  Standard_Real scale_m = 0.0;
  if (XCAFDoc_DocumentTool::GetLengthUnit(doc, scale_m) && scale_m > 0.0) {
    if (std::abs(scale_m - 0.001) < 1e-6) return LengthUnit::Millimeter;
    if (std::abs(scale_m - 0.01) < 1e-5)  return LengthUnit::Centimeter;
    if (std::abs(scale_m - 1.0) < 1e-4)   return LengthUnit::Meter;
    if (std::abs(scale_m - 0.0254) < 1e-5) return LengthUnit::Inch;
    if (std::abs(scale_m - 0.3048) < 1e-4) return LengthUnit::Foot;
  }
  return fallback;
}

Result<Model> build_model_from_entries(const std::vector<XcafSolidEntry>& entries,
                                       LengthUnit source_unit,
                                       const CadImportOptions& opts,
                                       const std::string& source_name) {
  BRep_Builder builder;
  TopoDS_Compound comp;
  builder.MakeCompound(comp);
  for (const auto& e : entries) {
    builder.Add(comp, e.solid);
  }

  Model model(opts.working_unit);
  Status st = model.set_shape(comp, source_unit, source_name);
  if (st.is_err()) {
    return Result<Model>::err(st.error().code, st.error().message);
  }

  auto& vols = model.volumes_mut();
  for (std::size_t i = 0; i < std::min(vols.size(), entries.size()); ++i) {
    if (!entries[i].name.empty()) {
      vols[i].name = entries[i].name;
    }
    if (entries[i].has_color) {
      vols[i].color = entries[i].color;
    }
  }
  return Result<Model>::ok(std::move(model));
}

template <typename CafReader, typename PlainReader>
Result<Model> import_step_or_iges(std::string_view filepath,
                                  const CadImportOptions& opts,
                                  const char* label) {
  const std::string path_str(filepath);
  Handle(TDocStd_Document) doc;
  XCAFApp_Application::GetApplication()->NewDocument("MDTV-XCAF", doc);

  CafReader caf;
  caf.SetColorMode(Standard_True);
  caf.SetNameMode(Standard_True);
  caf.SetLayerMode(Standard_True);
  if (caf.Perform(path_str.c_str(), doc)) {
    const Handle(XCAFDoc_ShapeTool) st = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
    const Handle(XCAFDoc_ColorTool) ct = XCAFDoc_DocumentTool::ColorTool(doc->Main());
    TDF_LabelSequence roots;
    st->GetFreeShapes(roots);

    std::vector<XcafSolidEntry> entries;
    for (Standard_Integer i = 1; i <= roots.Length(); ++i) {
      collect_xcaf_solids(st, ct, roots.Value(i), TopLoc_Location{},
                          opts.sew_shells, opts.sewing_tol, entries);
    }
    const LengthUnit src_unit =
        opts.override_source_unit.value_or(detect_xcaf_unit(doc, LengthUnit::Millimeter));
    doc->Close();
    if (!entries.empty()) {
      return build_model_from_entries(entries, src_unit, opts, path_str);
    }
  } else if (!doc.IsNull()) {
    doc->Close();
  }

  // Fallback to plain reader if XCAF yielded no solids.
  PlainReader reader;
  if (reader.ReadFile(path_str.c_str()) != IFSelect_RetDone) {
    return Result<Model>::err(ErrorCode::IoError,
                              std::string("Failed to read ") + label + " file: " + path_str);
  }
  reader.TransferRoots();
  TopoDS_Shape shape = reader.OneShape();
  if (shape.IsNull()) {
    return Result<Model>::err(ErrorCode::GeometryError,
                              std::string(label) + " file produced an empty shape");
  }
  TopExp_Explorer has_solid(shape, TopAbs_SOLID);
  if (!has_solid.More() && opts.sew_shells) {
    shape = sew_to_solids(shape, opts.sewing_tol);
  }

  const LengthUnit src_unit = opts.override_source_unit.value_or(LengthUnit::Millimeter);
  Model model(opts.working_unit);
  Status st = model.set_shape(shape, src_unit, path_str);
  if (st.is_err()) {
    return Result<Model>::err(st.error().code, st.error().message);
  }
  return Result<Model>::ok(std::move(model));
}

Result<Model> import_brep_file(std::string_view filepath,
                               const CadImportOptions& opts) {
  const std::string path_str(filepath);
  BRep_Builder builder;
  TopoDS_Shape shape;
  bool ok = BRepTools::Read(shape, path_str.c_str(), builder) && !shape.IsNull();
  if (!ok) {
    ok = BinTools::Read(shape, path_str.c_str()) && !shape.IsNull();
  }
  if (!ok) {
    return Result<Model>::err(ErrorCode::IoError,
                              "Failed to read OCCT BREP file: " + path_str);
  }
  const LengthUnit src_unit = opts.override_source_unit.value_or(opts.working_unit);
  Model model(opts.working_unit);
  Status st = model.set_shape(shape, src_unit, path_str);
  if (st.is_err()) {
    return Result<Model>::err(st.error().code, st.error().message);
  }
  return Result<Model>::ok(std::move(model));
}

std::string replace_all(std::string text,
                        std::string_view from,
                        std::string_view to) {
  std::size_t pos = 0;
  while ((pos = text.find(from, pos)) != std::string::npos) {
    text.replace(pos, from.size(), to);
    pos += to.size();
  }
  return text;
}

}  // namespace

CadFormat probe_cad_format(std::string_view filepath) {
  const std::string head = read_header_bytes(filepath);
  if (!head.empty()) {
    if (head.find("ISO-10303-21") != std::string::npos) return CadFormat::Step;
    if (head.find("DBRep_DrawableShape") != std::string::npos ||
        head.find("CASCADE Topology") != std::string::npos ||
        head.find("BinTools") != std::string::npos) {
      return CadFormat::Brep;
    }
    if (head.rfind("ply", 0) == 0) return CadFormat::Ply;
    if (head.rfind("OFF", 0) == 0) return CadFormat::Off;
    if (head.size() >= 80 && head[72] == 'S' && head[79] == '1') {
      return CadFormat::Iges;
    }
    if (head.rfind("solid ", 0) == 0 && head.find("facet") != std::string::npos) {
      return CadFormat::Stl;
    }
    if (head.find("$MeshFormat") != std::string::npos) return CadFormat::Msh;
    if (head.find("# vtk DataFile") != std::string::npos) return CadFormat::Vtk;
  }

  const std::string ext = lower_ext(filepath);
  if (ext == ".step" || ext == ".stp") return CadFormat::Step;
  if (ext == ".iges" || ext == ".igs") return CadFormat::Iges;
  if (ext == ".brep" || ext == ".brp") return CadFormat::Brep;
  if (ext == ".stl") return CadFormat::Stl;
  if (ext == ".obj") return CadFormat::Obj;
  if (ext == ".ply") return CadFormat::Ply;
  if (ext == ".off") return CadFormat::Off;
  if (ext == ".msh") return CadFormat::Msh;
  if (ext == ".vtk") return CadFormat::Vtk;
  return CadFormat::Unknown;
}

const char* cad_format_name(CadFormat fmt) {
  switch (fmt) {
    case CadFormat::Step:     return "STEP";
    case CadFormat::Iges:     return "IGES";
    case CadFormat::Brep:     return "BREP";
    case CadFormat::Stl:      return "STL";
    case CadFormat::Obj:      return "OBJ";
    case CadFormat::Ply:      return "PLY";
    case CadFormat::Off:      return "OFF";
    case CadFormat::Msh:      return "MSH";
    case CadFormat::Vtk:      return "VTK";
    case CadFormat::External: return "External";
    case CadFormat::Unknown:  return "Unknown";
  }
  return "Unknown";
}

Result<Model> import_cad(std::string_view filepath,
                         const CadImportOptions& opts) {
  if (!std::filesystem::exists(std::filesystem::path(filepath))) {
    return Result<Model>::err(ErrorCode::IoError,
                              "File does not exist: " + std::string(filepath));
  }

  const CadFormat fmt = probe_cad_format(filepath);
  switch (fmt) {
    case CadFormat::Step:
      return import_step_or_iges<STEPCAFControl_Reader, STEPControl_Reader>(
          filepath, opts, "STEP");
    case CadFormat::Iges:
      return import_step_or_iges<IGESCAFControl_Reader, IGESControl_Reader>(
          filepath, opts, "IGES");
    case CadFormat::Brep:
      return import_brep_file(filepath, opts);
    case CadFormat::Stl:
    case CadFormat::Obj:
    case CadFormat::Ply:
    case CadFormat::Off:
    case CadFormat::Msh:
    case CadFormat::Vtk:
      return Result<Model>::err(
          ErrorCode::UnsupportedFormat,
          "Faceted format (" + std::string(cad_format_name(fmt)) +
              ") must be loaded via import_faceted_file()");
    default:
      break;
  }

  // Check external converter hooks (Step 3.7).
  const std::string ext = lower_ext(filepath);
  for (const ConverterHook& hook : opts.converters) {
    if (hook.extension == ext) {
      namespace fs = std::filesystem;
      const fs::path tmp_out =
          fs::temp_directory_path() / "cad2dagmc_converted.step";
      fs::remove(tmp_out);
      const std::string cmd = replace_all(
          replace_all(hook.command_template, "{input}", filepath),
          "{output}", tmp_out.string());
      if (std::system(cmd.c_str()) != 0 || !fs::exists(tmp_out)) {
        return Result<Model>::err(ErrorCode::IoError,
                                  "External converter failed: " + cmd);
      }
      auto res = import_cad(tmp_out.string(), opts);
      fs::remove(tmp_out);
      return res;
    }
  }

  return Result<Model>::err(ErrorCode::UnsupportedFormat,
                            "Unsupported CAD format: " + std::string(filepath));
}

Result<Model> import_brep_bytes(std::string_view brep_data,
                                const CadImportOptions& opts) {
  if (brep_data.empty()) {
    return Result<Model>::err(ErrorCode::InvalidArgument, "Empty BREP buffer");
  }
  std::istringstream stream(std::string(brep_data), std::ios::binary);
  BRep_Builder builder;
  TopoDS_Shape shape;
  try {
    BRepTools::Read(shape, stream, builder);
  } catch (...) {
    shape.Nullify();
  }
  if (shape.IsNull()) {
    try {
      stream.clear();
      stream.seekg(0);
      BinTools::Read(shape, stream);
    } catch (...) {
      shape.Nullify();
    }
  }
  if (shape.IsNull()) {
    return Result<Model>::err(ErrorCode::GeometryError,
                              "Failed to parse in-memory OCCT BREP data");
  }
  const LengthUnit src_unit = opts.override_source_unit.value_or(opts.working_unit);
  Model model(opts.working_unit);
  Status st = model.set_shape(shape, src_unit, "<memory>");
  if (st.is_err()) {
    return Result<Model>::err(st.error().code, st.error().message);
  }
  return Result<Model>::ok(std::move(model));
}

}  // namespace cad2dagmc::geom
