#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Phase 10 Python API end-to-end tests."""

from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))
import cad2dagmc


def test_end_to_end():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        off_path = tmp_dir / "cube.off"
        off_path.write_text(
            "OFF\n8 6 0\n"
            "0 0 0\n2 0 0\n2 2 0\n0 2 0\n"
            "0 0 2\n2 0 2\n2 2 2\n0 2 2\n"
            "4 0 3 2 1\n4 4 5 6 7\n4 0 1 5 4\n"
            "4 2 3 7 6\n4 0 4 7 3\n4 1 2 6 5\n",
            encoding="utf-8",
        )
        h5m_v1 = tmp_dir / "cube_v1.h5m"
        h5m_v2 = tmp_dir / "cube_v2.h5m"
        vtk_path = tmp_dir / "cube.vtk"

        p = cad2dagmc.Project(units="cm")
        p.import_cad(off_path)
        rep = p.verify(ray_samples=500, require_materials=False)
        assert rep.watertight and rep.total_open_edges == 0
        p.export_dagmc(h5m_v1, vtk_path=vtk_path)
        assert h5m_v1.exists() and vtk_path.exists()

        # Verify standalone H5M and retag
        rep2 = cad2dagmc.verify_h5m(h5m_v1, ray_samples=500)
        assert rep2.watertight and rep2.total_volumes == 1

        cad2dagmc.retag(h5m_v1, h5m_v2, "vacuum", "steel")
        rep3 = cad2dagmc.verify_h5m(h5m_v2, ray_samples=500)
        assert rep3.passed and rep3.watertight
        print("Phase 10 Python API test PASSED!")


if __name__ == "__main__":
    test_end_to_end()
