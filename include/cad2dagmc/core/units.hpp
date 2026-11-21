// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <optional>
#include <string_view>

namespace cad2dagmc {

enum class LengthUnit {
  Millimeter,
  Centimeter,
  Meter,
  Inch,
  Foot,
};

constexpr double meters_per_unit(LengthUnit unit) {
  switch (unit) {
    case LengthUnit::Millimeter: return 0.001;
    case LengthUnit::Centimeter: return 0.01;
    case LengthUnit::Meter:      return 1.0;
    case LengthUnit::Inch:       return 0.0254;
    case LengthUnit::Foot:       return 0.3048;
  }
  return 0.01;
}

constexpr double unit_scale_factor(LengthUnit from, LengthUnit to) {
  return meters_per_unit(from) / meters_per_unit(to);
}

constexpr std::string_view unit_name(LengthUnit unit) {
  switch (unit) {
    case LengthUnit::Millimeter: return "mm";
    case LengthUnit::Centimeter: return "cm";
    case LengthUnit::Meter:      return "m";
    case LengthUnit::Inch:       return "in";
    case LengthUnit::Foot:       return "ft";
  }
  return "cm";
}

inline std::optional<LengthUnit> parse_unit(std::string_view text) {
  if (text == "mm" || text == "MM") return LengthUnit::Millimeter;
  if (text == "cm" || text == "CM") return LengthUnit::Centimeter;
  if (text == "m"  || text == "M")  return LengthUnit::Meter;
  if (text == "in" || text == "IN") return LengthUnit::Inch;
  if (text == "ft" || text == "FT") return LengthUnit::Foot;
  return std::nullopt;
}

}  // namespace cad2dagmc
