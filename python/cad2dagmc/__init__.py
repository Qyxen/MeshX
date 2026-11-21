# SPDX-License-Identifier: BSD-3-Clause
"""cad2dagmc Python API — simple, readable wrapper over libcad2dagmc_c."""

from .project import (
    Project,
    VerifyReport,
    VolumeInfo,
    from_brep_bytes,
    from_build123d,
    from_cadquery,
    retag,
    run_recipe,
    verify_h5m,
)

__all__ = [
    "Project",
    "VerifyReport",
    "VolumeInfo",
    "from_brep_bytes",
    "from_build123d",
    "from_cadquery",
    "retag",
    "run_recipe",
    "verify_h5m",
]
__version__ = "0.1.0"
