#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Phase 1 OpenMC + DAGMC smoke test (Step 1.5).

Verifies that cad2dagmc-written .h5m files load in OpenMC + DAGMC, build
OBB trees cleanly, pass OpenMC's official stochastic volume calculation
against analytic volumes, and run 10,000-particle fixed-source transport
with zero lost particles.
"""

import math
from pathlib import Path
import sys
import tempfile
import numpy as np
import openmc

OPENMC_EXEC = str(Path(sys.executable).parent / "openmc")


def build_dummy_mgxs(names: list[str], path: Path) -> None:
    groups = openmc.mgxs.EnergyGroups([0.0, 20.0e6])
    mgxs_lib = openmc.MGXSLibrary(groups)
    for name in names:
        xs = openmc.XSdata(name, groups)
        xs.order = 0
        xs.set_total([0.1])
        xs.set_absorption([0.05])
        xs.set_scatter_matrix(np.array([[[0.05]]]))
        mgxs_lib.add_xsdata(xs)
    mgxs_lib.export_to_hdf5(str(path))


def verify_model(h5m_path: Path, expected_materials: set[str],
                 expected_volumes: dict[str, float] | None = None,
                 run_transport: bool = True):
    dag_univ = openmc.DAGMCUniverse(str(h5m_path), auto_geom_ids=True)
    mats_found = set(dag_univ.material_names)
    bbox = dag_univ.bounding_box
    print(f"=== {h5m_path.name} ===")
    print(f"  materials={sorted(mats_found)} bbox=({bbox.lower_left} .. {bbox.upper_right})")
    assert expected_materials.issubset(mats_found), (
        f"Expected {expected_materials}, got {mats_found}"
    )

    geom = openmc.Geometry(dag_univ.bounded_universe())

    mat_names = sorted(expected_materials)
    mat_by_name = {}
    for name in mat_names:
        m = openmc.Material(name=name)
        m.add_macroscopic(name)
        mat_by_name[name] = m
    mats = openmc.Materials(list(mat_by_name.values()))

    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        mgxs_path = tmp_dir / "mgxs.h5"
        build_dummy_mgxs(mat_names, mgxs_path)
        mats.cross_sections = str(mgxs_path)

        # 1. Official OpenMC stochastic volume calculation (100,000 samples)
        vol_calc = openmc.VolumeCalculation(
            list(mat_by_name.values()),
            samples=100_000,
            lower_left=bbox.lower_left,
            upper_right=bbox.upper_right,
        )
        vol_settings = openmc.Settings()
        vol_settings.energy_mode = "multi-group"
        vol_settings.run_mode = "volume"
        vol_settings.volume_calculations = [vol_calc]

        model = openmc.Model(geometry=geom, materials=mats, settings=vol_settings)
        model.export_to_xml(tmp)
        openmc.calculate_volumes(cwd=tmp, openmc_exec=OPENMC_EXEC, output=False)
        vol_calc.load_results(tmp_dir / "volume_1.h5")

        for name in mat_names:
            got = vol_calc.volumes[mat_by_name[name].id].nominal_value
            if expected_volumes and name in expected_volumes:
                exp = expected_volumes[name]
                rel_err = abs(got - exp) / exp
                print(f"  material '{name}': vol={got:.2f} cm^3 (expected {exp:.2f}, rel_err={rel_err:.4f})")
                assert rel_err < 0.03, f"Volume mismatch for '{name}': {got} vs {exp}"
            else:
                print(f"  material '{name}': vol={got:.2f} cm^3")
                assert got > 0.0, f"Material '{name}' has zero volume!"

        # 2. Real OpenMC fixed-source particle transport (10,000 particles)
        if run_transport:
            tr_settings = openmc.Settings()
            tr_settings.energy_mode = "multi-group"
            tr_settings.run_mode = "fixed source"
            tr_settings.batches = 5
            tr_settings.particles = 2000
            tr_settings.max_lost_particles = 1
            center = tuple(0.5 * (np.array(bbox.lower_left) + np.array(bbox.upper_right)))
            tr_settings.source = openmc.IndependentSource(
                space=openmc.stats.Point(center),
                angle=openmc.stats.Isotropic(),
                energy=openmc.stats.Discrete([1.0e6], [1.0]),
            )
            tr_settings.export_to_xml(tmp)
            openmc.run(cwd=tmp, openmc_exec=OPENMC_EXEC, output=False)
            print("  OpenMC fixed-source transport (10,000 particles): PASSED")


def main():
    base = Path("build/dev/tests")
    verify_model(
        base / "spike_cube_in_cube.h5m",
        expected_materials={"fuel", "shield"},
        expected_volumes={"fuel": 64.0, "shield": 936.0},
        run_transport=True,
    )
    sphere_v = (4.0 / 3.0) * math.pi * (3.0 ** 3)
    verify_model(
        base / "spike_sphere_in_box.h5m",
        expected_materials={"core", "moderator"},
        expected_volumes={"core": sphere_v, "moderator": 1000.0 - sphere_v},
        run_transport=True,
    )
    # Note: OpenMC 0.15.3 multi-group mode crashes on void cells (even in pure CSG),
    # so for the unboxed torus+cyl model we verify stochastic volumes here.
    verify_model(
        base / "spike_torus_cyl.h5m",
        expected_materials={"plasma", "vessel", "overlap"},
        expected_volumes=None,
        run_transport=False,
    )
    print("ALL OpenMC + DAGMC volume & transport tests PASSED!")


if __name__ == "__main__":
    main()
