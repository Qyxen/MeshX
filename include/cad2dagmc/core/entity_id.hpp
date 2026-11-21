// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <compare>
#include <cstdint>
#include <functional>

namespace cad2dagmc {

// Strongly-typed 1-based entity identifier (0 means invalid / unset).
template <typename Tag>
struct StrongId {
  std::uint32_t value = 0;

  constexpr bool valid() const { return value != 0; }
  constexpr explicit operator bool() const { return valid(); }
  constexpr auto operator<=>(const StrongId&) const = default;
};

struct VolumeTag {};
struct SurfaceTag {};
struct CurveTag {};
struct VertexTag {};
struct MaterialTag {};
struct GroupTag {};

using VolumeId = StrongId<VolumeTag>;
using SurfaceId = StrongId<SurfaceTag>;
using CurveId = StrongId<CurveTag>;
using VertexId = StrongId<VertexTag>;
using MaterialId = StrongId<MaterialTag>;
using GroupId = StrongId<GroupTag>;

}  // namespace cad2dagmc

namespace std {
template <typename Tag>
struct hash<cad2dagmc::StrongId<Tag>> {
  std::size_t operator()(cad2dagmc::StrongId<Tag> id) const noexcept {
    return std::hash<std::uint32_t>{}(id.value);
  }
};
}  // namespace std
