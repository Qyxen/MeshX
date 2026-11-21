// SPDX-License-Identifier: BSD-3-Clause
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Ax2.hxx>
#include <gp_Pnt.hxx>

#include <chrono>
#include <cstdio>
#include <filesystem>

#include "cad2dagmc/dagmc/dagmc_model.hpp"
#include "cad2dagmc/dagmc/h5m_writer.hpp"
#include "cad2dagmc/facet/faceting.hpp"
#include "cad2dagmc/geom/imprint.hpp"
#include "cad2dagmc/geom/model.hpp"
#include "cad2dagmc/verify/verify.hpp"

using namespace cad2dagmc;

int main() {
  using Clock = std::chrono::steady_clock;
  auto ms = [](auto dt) {
    return std::chrono::duration<double, std::milli>(dt).count();
  };

  // 5x5 pin lattice (25 fuel pins + 1 moderator block = 26 volumes)
  constexpr int N = 5;
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  for (int ix = 0; ix < N; ++ix) {
    for (int iy = 0; iy < N; ++iy) {
      const gp_Pnt base(1.5 + ix * 3.0, 1.5 + iy * 3.0, 0.0);
      b.Add(comp, BRepPrimAPI_MakeCylinder(gp_Ax2(base, gp_Dir(0, 0, 1)), 0.8, 10.0).Shape());
    }
  }
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), N * 3.0, N * 3.0, 10.0).Shape());

  geom::Model gm;
  (void)gm.set_shape(comp);
  for (std::size_t i = 0; i < N * N; ++i) gm.volumes_mut()[i].material = "UO2";
  gm.volumes_mut()[N * N].material = "water";

  const auto t0 = Clock::now();
  geom::ImprintOptions iopts;
  iopts.overlaps = geom::OverlapPolicy::Priority;
  auto ires = geom::imprint_and_merge(gm, iopts);
  const auto t1 = Clock::now();
  if (ires.is_err()) {
    std::fprintf(stderr, "Imprint failed: %s\n", ires.error().message.c_str());
    return 1;
  }

  auto fres = facet_geom_model(gm, make_faceting_spec(FacetPreset::Medium, gm.bbox().diagonal()));
  const auto t2 = Clock::now();
  if (fres.is_err()) {
    std::fprintf(stderr, "Facet failed: %s\n", fres.error().message.c_str());
    return 1;
  }

  DagmcModel dm = make_dagmc_model(std::move(fres.value().model));
  auto vrep = verify::verify_dagmc_model(dm, {500, 200, 42, true, {}, {}});
  const auto t3 = Clock::now();

  const auto out_h5m = std::filesystem::temp_directory_path() / "cad2dagmc_bench.h5m";
  (void)write_h5m(dm, out_h5m.string());
  const auto t4 = Clock::now();
  std::filesystem::remove(out_h5m);

  std::printf("cad2dagmc 5x5 Pin-Lattice Benchmark (%zu volumes, %zu surfaces, %zu tris):\n",
              vrep.total_volumes, vrep.total_surfaces, vrep.total_triangles);
  std::printf("  Imprint: %.1f ms | Facet: %.1f ms | Verify: %.1f ms | H5M Write: %.1f ms | Total: %.1f ms\n",
              ms(t1 - t0), ms(t2 - t1), ms(t3 - t2), ms(t4 - t3), ms(t4 - t0));
  std::printf("  Watertight: %s (open_edges=%zu, ray_leaks=%zu)\n",
              vrep.watertight ? "YES" : "NO", vrep.total_open_edges, vrep.total_ray_leaks);
  return vrep.passed ? 0 : 1;
}
