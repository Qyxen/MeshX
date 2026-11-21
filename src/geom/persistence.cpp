// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/geom/persistence.hpp"

#include <BRep_Builder.hxx>
#include <BinTools.hxx>

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>

namespace cad2dagmc::geom {
namespace {

std::string json_escape(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (char c : s) {
    if (c == '"' || c == '\\') {
      out.push_back('\\');
    }
    out.push_back(c);
  }
  return out;
}

// Simple helpers to extract fields from our versioned project.json without
// requiring an external JSON library.
bool extract_string(const std::string& text,
                    const std::string& key,
                    std::string& out) {
  const std::string needle = "\"" + key + "\": \"";
  const std::size_t pos = text.find(needle);
  if (pos == std::string::npos) {
    return false;
  }
  std::size_t i = pos + needle.size();
  out.clear();
  while (i < text.size() && text[i] != '"') {
    if (text[i] == '\\' && i + 1 < text.size()) {
      ++i;
    }
    out.push_back(text[i++]);
  }
  return i < text.size();
}

bool extract_double(const std::string& text,
                    const std::string& key,
                    double& out) {
  const std::string needle = "\"" + key + "\": ";
  const std::size_t pos = text.find(needle);
  if (pos == std::string::npos) {
    return false;
  }
  try {
    out = std::stod(text.substr(pos + needle.size()));
    return true;
  } catch (...) {
    return false;
  }
}

}  // namespace

Status save_model_project(const Model& model, std::string_view dir_path) {
  if (model.empty()) {
    return Status::err(ErrorCode::InvalidArgument, "Cannot save an empty Model");
  }

  namespace fs = std::filesystem;
  const fs::path dir(dir_path);
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) {
    return Status::err(ErrorCode::IoError, "Cannot create project directory");
  }

  const fs::path brep_path = dir / "geometry.brep";
  if (!BinTools::Write(model.compound(), brep_path.string().c_str())) {
    return Status::err(ErrorCode::IoError, "Failed to write geometry.brep");
  }

  const fs::path json_path = dir / "project.json";
  std::ofstream out(json_path);
  if (!out) {
    return Status::err(ErrorCode::IoError, "Failed to open project.json for writing");
  }

  const ToleranceContext& tol = model.tolerances();
  out << std::setprecision(15);
  out << "{\n";
  out << "  \"version\": 1,\n";
  out << "  \"working_unit\": \"" << unit_name(model.working_unit()) << "\",\n";
  out << "  \"source_unit\": \"" << unit_name(model.source_unit()) << "\",\n";
  out << "  \"tolerances\": {\n";
  out << "    \"fuzzy\": " << tol.fuzzy << ",\n";
  out << "    \"sewing\": " << tol.sewing << ",\n";
  out << "    \"merge\": " << tol.merge << ",\n";
  out << "    \"deflection\": " << tol.deflection << ",\n";
  out << "    \"angular_deg\": " << tol.angular_deg << ",\n";
  out << "    \"seal\": " << tol.seal << "\n";
  out << "  },\n";
  out << "  \"volumes\": [\n";
  const auto& vols = model.volumes();
  for (std::size_t i = 0; i < vols.size(); ++i) {
    const VolumeInfo& v = vols[i];
    out << "    {\"id\": " << v.id.value
        << ", \"name\": \"" << json_escape(v.name) << "\""
        << ", \"material\": \"" << json_escape(v.material) << "\""
        << ", \"source\": \"" << json_escape(v.source) << "\""
        << ", \"r\": " << v.color.r
        << ", \"g\": " << v.color.g
        << ", \"b\": " << v.color.b << "}";
    if (i + 1 < vols.size()) {
      out << ",";
    }
    out << "\n";
  }
  out << "  ]\n";
  out << "}\n";
  return Status::ok();
}

Result<Model> load_model_project(std::string_view dir_path) {
  namespace fs = std::filesystem;
  const fs::path dir(dir_path);
  const fs::path brep_path = dir / "geometry.brep";
  const fs::path json_path = dir / "project.json";

  std::ifstream in(json_path);
  if (!in) {
    return Result<Model>::err(ErrorCode::IoError, "Cannot open project.json");
  }
  std::ostringstream buf;
  buf << in.rdbuf();
  const std::string text = buf.str();

  double version = 0;
  if (!extract_double(text, "version", version) || static_cast<int>(version) != 1) {
    return Result<Model>::err(ErrorCode::UnsupportedFormat,
                              "Unsupported project.json schema version");
  }

  std::string work_str = "cm";
  std::string src_str = "cm";
  extract_string(text, "working_unit", work_str);
  extract_string(text, "source_unit", src_str);
  const LengthUnit work_unit = parse_unit(work_str).value_or(LengthUnit::Centimeter);

  TopoDS_Shape shape;
  if (!BinTools::Read(shape, brep_path.string().c_str()) || shape.IsNull()) {
    return Result<Model>::err(ErrorCode::IoError, "Failed to read geometry.brep");
  }

  // geometry.brep is already stored in working_unit, so scale factor is 1.0.
  Model model(work_unit);
  Status st = model.set_shape(shape, work_unit);
  if (st.is_err()) {
    return Result<Model>::err(st.error().code, st.error().message);
  }

  ToleranceContext tol = model.tolerances();
  extract_double(text, "fuzzy", tol.fuzzy);
  extract_double(text, "sewing", tol.sewing);
  extract_double(text, "merge", tol.merge);
  extract_double(text, "deflection", tol.deflection);
  extract_double(text, "angular_deg", tol.angular_deg);
  extract_double(text, "seal", tol.seal);
  model.set_tolerances(tol);

  // Parse volume metadata lines inside "volumes": [ ... ].
  const std::size_t vpos = text.find("\"volumes\"");
  if (vpos != std::string::npos) {
    std::istringstream lines(text.substr(vpos));
    std::string line;
    std::size_t idx = 0;
    auto& vols = model.volumes_mut();
    while (std::getline(lines, line) && idx < vols.size()) {
      if (line.find("\"id\":") == std::string::npos) {
        continue;
      }
      double id_val = 0, r = 0.7, g = 0.7, b = 0.7;
      extract_double(line, "id", id_val);
      extract_string(line, "name", vols[idx].name);
      extract_string(line, "material", vols[idx].material);
      extract_string(line, "source", vols[idx].source);
      if (extract_double(line, "r", r)) vols[idx].color.r = static_cast<float>(r);
      if (extract_double(line, "g", g)) vols[idx].color.g = static_cast<float>(g);
      if (extract_double(line, "b", b)) vols[idx].color.b = static_cast<float>(b);
      ++idx;
    }
  }

  return Result<Model>::ok(std::move(model));
}

}  // namespace cad2dagmc::geom
