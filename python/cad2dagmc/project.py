# SPDX-License-Identifier: BSD-3-Clause
"""Python facade for cad2dagmc backed by libcad2dagmc_c.so."""

from __future__ import annotations

import ctypes
from dataclasses import dataclass
import os
from pathlib import Path


class _CVerifyResult(ctypes.Structure):
    _fields_ = [
        ("passed", ctypes.c_int),
        ("watertight", ctypes.c_int),
        ("total_volumes", ctypes.c_size_t),
        ("total_surfaces", ctypes.c_size_t),
        ("total_triangles", ctypes.c_size_t),
        ("total_open_edges", ctypes.c_size_t),
        ("total_ray_leaks", ctypes.c_size_t),
        ("total_faceted_overlaps", ctypes.c_size_t),
    ]


@dataclass
class VolumeInfo:
    id: int
    name: str
    material: str
    volume: float


@dataclass
class VerifyReport:
    passed: bool
    watertight: bool
    total_volumes: int
    total_surfaces: int
    total_triangles: int
    total_open_edges: int
    total_ray_leaks: int
    total_faceted_overlaps: int

    @classmethod
    def _from_c(cls, r: _CVerifyResult) -> "VerifyReport":
        return cls(
            passed=bool(r.passed),
            watertight=bool(r.watertight),
            total_volumes=r.total_volumes,
            total_surfaces=r.total_surfaces,
            total_triangles=r.total_triangles,
            total_open_edges=r.total_open_edges,
            total_ray_leaks=r.total_ray_leaks,
            total_faceted_overlaps=r.total_faceted_overlaps,
        )


def _find_library() -> Path:
    env_path = os.environ.get("CAD2DAGMC_LIB")
    if env_path:
        return Path(env_path)
    repo_root = Path(__file__).resolve().parents[2]
    candidates = [
        repo_root / "build" / "dev" / "libcad2dagmc_c.so",
        repo_root / "build" / "release" / "libcad2dagmc_c.so",
        Path("/usr/lib/libcad2dagmc_c.so"),
        Path("/usr/lib/x86_64-linux-gnu/libcad2dagmc_c.so"),
    ]
    for c in candidates:
        if c.exists():
            return c
    raise FileNotFoundError(
        "Could not locate libcad2dagmc_c.so. Build cad2dagmc or set CAD2DAGMC_LIB."
    )


_LIB: ctypes.CDLL | None = None


def _lib() -> ctypes.CDLL:
    global _LIB
    if _LIB is not None:
        return _LIB
    lib = ctypes.CDLL(str(_find_library()))
    c_vp = ctypes.c_void_p
    c_char_p = ctypes.c_char_p
    c_double = ctypes.c_double
    c_size = ctypes.c_size_t
    c_int = ctypes.c_int

    lib.c2d_project_new.argtypes = [c_char_p]
    lib.c2d_project_new.restype = c_vp
    lib.c2d_project_free.argtypes = [c_vp]
    lib.c2d_last_error.argtypes = [c_vp]
    lib.c2d_last_error.restype = c_char_p

    lib.c2d_import_cad.argtypes = [c_vp, c_char_p]
    lib.c2d_import_cad.restype = c_int
    lib.c2d_import_brep.argtypes = [c_vp, c_char_p, c_size]
    lib.c2d_import_brep.restype = c_int
    lib.c2d_heal.argtypes = [c_vp, c_double, c_int]
    lib.c2d_heal.restype = c_int
    lib.c2d_imprint.argtypes = [c_vp, c_double, c_char_p]
    lib.c2d_imprint.restype = c_int

    lib.c2d_assign_from_cad_names.argtypes = [c_vp]
    lib.c2d_assign_from_cad_names.restype = c_size
    lib.c2d_assign_material_glob.argtypes = [c_vp, c_char_p, c_char_p, c_int]
    lib.c2d_assign_material_glob.restype = c_size
    lib.c2d_assign_material_ids.argtypes = [
        c_vp, ctypes.POINTER(ctypes.c_uint32), c_size, c_char_p, c_int
    ]
    lib.c2d_assign_material_ids.restype = c_size
    lib.c2d_assign_bc_plane.argtypes = [
        c_vp, c_double, c_double, c_double, c_double, c_double, c_double,
        c_char_p, c_double,
    ]
    lib.c2d_assign_bc_plane.restype = c_size
    lib.c2d_enable_graveyard.argtypes = [c_vp, c_double, c_double, c_double]

    lib.c2d_facet.argtypes = [c_vp, c_double, c_double]
    lib.c2d_facet.restype = c_int
    lib.c2d_facet_with_mesher.argtypes = [
        c_vp, c_double, c_double, c_double, c_double, c_char_p
    ]
    lib.c2d_facet_with_mesher.restype = c_int
    lib.c2d_facet_mesh.argtypes = [
        c_vp, c_double, c_double, c_double, c_double, c_char_p, c_int
    ]
    lib.c2d_facet_mesh.restype = c_int
    lib.c2d_facet_mesh_algo.argtypes = [
        c_vp, c_double, c_double, c_double, c_double, c_char_p, c_int, c_int, c_int
    ]
    lib.c2d_facet_mesh_algo.restype = c_int
    lib.c2d_is_gmsh_available.argtypes = []
    lib.c2d_is_gmsh_available.restype = c_int
    lib.c2d_tet_count.argtypes = [c_vp]
    lib.c2d_tet_count.restype = c_size
    lib.c2d_verify.argtypes = [
        c_vp, c_size, c_size, c_int, ctypes.POINTER(_CVerifyResult)
    ]
    lib.c2d_verify.restype = c_int
    lib.c2d_export_dagmc.argtypes = [c_vp, c_char_p, c_char_p, c_char_p]
    lib.c2d_export_dagmc.restype = c_int
    lib.c2d_export_dagmc_ex.argtypes = [c_vp, c_char_p, c_char_p, c_char_p, c_char_p]
    lib.c2d_export_dagmc_ex.restype = c_int
    lib.c2d_export_tet_h5m.argtypes = [c_vp, c_char_p]
    lib.c2d_export_tet_h5m.restype = c_int

    lib.c2d_volume_count.argtypes = [c_vp]
    lib.c2d_volume_count.restype = c_size
    lib.c2d_volume_info.argtypes = [
        c_vp, c_size, ctypes.POINTER(ctypes.c_uint32),
        ctypes.c_char_p, c_size, ctypes.c_char_p, c_size,
        ctypes.POINTER(c_double),
    ]
    lib.c2d_volume_info.restype = c_int

    lib.c2d_mesh_counts.argtypes = [
        c_vp, ctypes.POINTER(c_size), ctypes.POINTER(c_size)
    ]
    lib.c2d_mesh_copy.argtypes = [
        c_vp, ctypes.POINTER(c_double), ctypes.POINTER(ctypes.c_uint32)
    ]
    lib.c2d_mesh_copy.restype = c_int

    lib.c2d_verify_h5m.argtypes = [
        c_char_p, c_size, c_char_p, ctypes.POINTER(_CVerifyResult)
    ]
    lib.c2d_verify_h5m.restype = c_int
    lib.c2d_retag_h5m.argtypes = [c_char_p, c_char_p, c_char_p, c_char_p]
    lib.c2d_retag_h5m.restype = c_int
    lib.c2d_run_recipe_file.argtypes = [c_char_p, ctypes.POINTER(_CVerifyResult)]
    lib.c2d_run_recipe_file.restype = c_int

    _LIB = lib
    return lib


class Project:
    """High-level cad2dagmc conversion project."""

    def __init__(self, units: str = "cm"):
        self._lib = _lib()
        self._ptr = self._lib.c2d_project_new(units.encode())

    def __del__(self):
        if getattr(self, "_ptr", None):
            self._lib.c2d_project_free(self._ptr)
            self._ptr = None

    def _check(self, rc: int) -> None:
        if rc != 0:
            msg = self._lib.c2d_last_error(self._ptr).decode(errors="replace")
            raise RuntimeError(msg or "cad2dagmc operation failed")

    def import_cad(self, filepath: str | Path) -> "Project":
        self._check(self._lib.c2d_import_cad(self._ptr, str(filepath).encode()))
        return self

    def import_brep_bytes(self, data: bytes) -> "Project":
        self._check(self._lib.c2d_import_brep(self._ptr, data, len(data)))
        return self

    def heal(self, tolerance: float = 1e-6, unify_faces: bool = False) -> "Project":
        self._check(self._lib.c2d_heal(self._ptr, tolerance, int(unify_faces)))
        return self

    def imprint(self, fuzzy: float = 0.0, overlaps: str = "error") -> "Project":
        self._check(self._lib.c2d_imprint(self._ptr, fuzzy, overlaps.encode()))
        return self

    def assign_from_cad_names(self) -> int:
        return int(self._lib.c2d_assign_from_cad_names(self._ptr))

    def assign_material_by_glob(
        self, pattern: str, material: str, overwrite: bool = True
    ) -> int:
        return int(
            self._lib.c2d_assign_material_glob(
                self._ptr, pattern.encode(), material.encode(), int(overwrite)
            )
        )

    def assign_material(
        self, volumes: list[int], material: str, overwrite: bool = True
    ) -> int:
        arr = (ctypes.c_uint32 * len(volumes))(*volumes)
        return int(
            self._lib.c2d_assign_material_ids(
                self._ptr, arr, len(volumes), material.encode(), int(overwrite)
            )
        )

    def assign_bc_by_plane(
        self,
        point: tuple[float, float, float],
        normal: tuple[float, float, float],
        kind: str = "Reflecting",
        tol: float = 1e-4,
    ) -> int:
        return int(
            self._lib.c2d_assign_bc_plane(
                self._ptr,
                point[0], point[1], point[2],
                normal[0], normal[1], normal[2],
                kind.encode(), tol,
            )
        )

    def add_graveyard(
        self, margin_fraction: float = 0.20, margin_abs: float = 0.0,
        thickness: float = 5.0
    ) -> "Project":
        self._lib.c2d_enable_graveyard(
            self._ptr, margin_fraction, margin_abs, thickness
        )
        return self

    def facet(
        self,
        deflection: float = 0.0,
        angular_deg: float = 15.0,
        min_mesh_size: float = 0.0,
        max_mesh_size: float = 0.0,
        mesher: str = "occt",
        volume_tets: bool = False,
        gmsh_algorithm_2d: int = 5,
        gmsh_algorithm_3d: int = 10,
    ) -> "Project":
        self._check(
            self._lib.c2d_facet_mesh_algo(
                self._ptr, deflection, angular_deg, min_mesh_size, max_mesh_size,
                mesher.encode(), int(volume_tets),
                int(gmsh_algorithm_2d), int(gmsh_algorithm_3d),
            )
        )
        return self

    def verify(
        self,
        ray_samples: int = 1000,
        overlap_samples: int = 500,
        require_materials: bool = True,
    ) -> VerifyReport:
        res = _CVerifyResult()
        self._check(
            self._lib.c2d_verify(
                self._ptr, ray_samples, overlap_samples,
                int(require_materials), ctypes.byref(res),
            )
        )
        return VerifyReport._from_c(res)

    def export_dagmc(
        self,
        h5m_path: str | Path | None = None,
        vtk_path: str | Path | None = None,
        report_json_path: str | Path | None = None,
        msh_path: str | Path | None = None,
        tet_h5m_path: str | Path | None = None,
    ) -> None:
        self._check(
            self._lib.c2d_export_dagmc_ex(
                self._ptr,
                str(h5m_path).encode() if h5m_path else None,
                str(vtk_path).encode() if vtk_path else None,
                str(report_json_path).encode() if report_json_path else None,
                str(msh_path).encode() if msh_path else None,
            )
        )
        if tet_h5m_path:
            self._check(self._lib.c2d_export_tet_h5m(self._ptr, str(tet_h5m_path).encode()))

    @property
    def tet_count(self) -> int:
        return int(self._lib.c2d_tet_count(self._ptr))

    @property
    def volumes(self) -> list[VolumeInfo]:
        count = self._lib.c2d_volume_count(self._ptr)
        out: list[VolumeInfo] = []
        for i in range(count):
            vid = ctypes.c_uint32()
            vol = ctypes.c_double()
            nbuf = ctypes.create_string_buffer(256)
            mbuf = ctypes.create_string_buffer(256)
            if self._lib.c2d_volume_info(
                self._ptr, i, ctypes.byref(vid),
                nbuf, 256, mbuf, 256, ctypes.byref(vol),
            ) == 0:
                out.append(
                    VolumeInfo(
                        id=vid.value,
                        name=nbuf.value.decode(),
                        material=mbuf.value.decode(),
                        volume=vol.value,
                    )
                )
        return out

    def triangles(self):
        """Return (nodes[N,3] float64, tris[M,3] uint32) as NumPy arrays."""
        import numpy as np

        n_nodes = ctypes.c_size_t()
        n_tris = ctypes.c_size_t()
        self._lib.c2d_mesh_counts(
            self._ptr, ctypes.byref(n_nodes), ctypes.byref(n_tris)
        )
        nodes = np.empty((n_nodes.value, 3), dtype=np.float64)
        tris = np.empty((n_tris.value, 3), dtype=np.uint32)
        if n_nodes.value > 0 and n_tris.value > 0:
            self._check(
                self._lib.c2d_mesh_copy(
                    self._ptr,
                    nodes.ctypes.data_as(ctypes.POINTER(ctypes.c_double)),
                    tris.ctypes.data_as(ctypes.POINTER(ctypes.c_uint32)),
                )
            )
        return nodes, tris


def from_brep_bytes(data: bytes, units: str = "cm") -> Project:
    return Project(units=units).import_brep_bytes(data)


def from_cadquery(cq_obj, units: str = "cm") -> Project:
    """Create a Project from a CadQuery Workplane/Shape/Assembly via BREP."""
    import io

    buf = io.BytesIO()
    shape = cq_obj.val() if hasattr(cq_obj, "val") else cq_obj
    shape.exportBrep(buf)
    return from_brep_bytes(buf.getvalue(), units=units)


def from_build123d(b123d_obj, units: str = "cm") -> Project:
    """Create a Project from a build123d Shape/Compound via BREP."""
    import tempfile

    with tempfile.NamedTemporaryFile(suffix=".brep") as tmp:
        b123d_obj.export_brep(tmp.name)
        return Project(units=units).import_cad(tmp.name)


def verify_h5m(
    h5m_path: str | Path,
    ray_samples: int = 1000,
    report_json_path: str | Path | None = None,
) -> VerifyReport:
    res = _CVerifyResult()
    rc = _lib().c2d_verify_h5m(
        str(h5m_path).encode(),
        ray_samples,
        str(report_json_path).encode() if report_json_path else None,
        ctypes.byref(res),
    )
    if rc != 0:
        raise RuntimeError(f"Failed to verify {h5m_path}")
    return VerifyReport._from_c(res)


def retag(
    in_path: str | Path, out_path: str | Path, old_material: str, new_material: str
) -> None:
    rc = _lib().c2d_retag_h5m(
        str(in_path).encode(),
        str(out_path).encode(),
        old_material.encode(),
        new_material.encode(),
    )
    if rc != 0:
        raise RuntimeError(f"Failed to retag {in_path}")


def run_recipe(recipe_path: str | Path) -> VerifyReport:
    res = _CVerifyResult()
    rc = _lib().c2d_run_recipe_file(str(recipe_path).encode(), ctypes.byref(res))
    if rc != 0:
        raise RuntimeError(f"Failed to run recipe {recipe_path}")
    return VerifyReport._from_c(res)


def is_gmsh_available() -> bool:
    return bool(_lib().c2d_is_gmsh_available())
