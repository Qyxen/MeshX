# SPDX-License-Identifier: BSD-3-Clause
"""PEP 517 build backend for meshx.

Delegates to scikit-build-core when OpenCASCADE development files and
scikit-build-core are available (forcing the system compiler when an active
Conda environment lacks occt), and falls back to a pure-Python / editable
wheel when MESHX_PURE_PYTHON=1 or a prebuilt libmeshx_c.so already exists.
"""

from __future__ import annotations

import base64
from contextlib import contextmanager
import hashlib
import os
from pathlib import Path
import re
import sys
import zipfile

ROOT = Path(__file__).resolve().parent.parent


def _load_pyproject() -> dict:
    text = (ROOT / "pyproject.toml").read_text(encoding="utf-8")
    if sys.version_info >= (3, 11):
        import tomllib

        return tomllib.loads(text)
    # Minimal fallback for Python 3.10 when tomllib is absent.
    ver_m = re.search(r'^version\s*=\s*"([^"]+)"', text, re.MULTILINE)
    desc_m = re.search(r'^description\s*=\s*"([^"]+)"', text, re.MULTILINE)
    req_m = re.search(r'^requires-python\s*=\s*"([^"]+)"', text, re.MULTILINE)
    return {
        "project": {
            "name": "meshx",
            "version": ver_m.group(1) if ver_m else "0.1.0",
            "description": desc_m.group(1) if desc_m else "",
            "requires-python": req_m.group(1) if req_m else ">=3.10",
            "dependencies": ["gmsh"],
            "optional-dependencies": {},
            "scripts": {
                "meshx-mcp": "meshx.mcp_server:main",
                "meshx-chat": "meshx.chat_agent:main",
            },
        }
    }


def _dir_has_occt_config(d: Path) -> bool:
    return (d / "OpenCASCADEConfig.cmake").is_file() or (d / "opencascade-config.cmake").is_file()


def _system_occt_dir() -> Path | None:
    candidates = [
        Path("/usr/lib/x86_64-linux-gnu/cmake/opencascade"),
        Path("/usr/lib/aarch64-linux-gnu/cmake/opencascade"),
        Path("/usr/lib/cmake/opencascade"),
        Path("/usr/local/lib/cmake/opencascade"),
    ]
    for cand in candidates:
        if _dir_has_occt_config(cand):
            return cand
    return None


def _conda_occt_dir() -> Path | None:
    prefix = os.environ.get("CONDA_PREFIX")
    if not prefix:
        return None
    cand = Path(prefix) / "lib" / "cmake" / "opencascade"
    return cand if _dir_has_occt_config(cand) else None


def _has_occt_dev() -> bool:
    if os.environ.get("OpenCASCADE_DIR") or os.environ.get("CMAKE_PREFIX_PATH"):
        return True
    return _conda_occt_dir() is not None or _system_occt_dir() is not None


def _conda_missing_occt() -> bool:
    return bool(
        os.environ.get("CONDA_PREFIX")
        and _conda_occt_dir() is None
        and _system_occt_dir() is not None
        and Path("/usr/bin/g++").is_file()
    )


def _find_prebuilt_lib() -> Path | None:
    env_lib = os.environ.get("MESHX_LIB")
    if env_lib and Path(env_lib).is_file():
        return Path(env_lib)
    candidates = [
        ROOT / "build" / "gui" / "libmeshx_c.so",
        ROOT / "build" / "dev" / "libmeshx_c.so",
        ROOT / "build" / "release" / "libmeshx_c.so",
        ROOT / "build" / "libmeshx_c.so",
        Path("/usr/local/lib/libmeshx_c.so"),
        Path("/usr/lib/libmeshx_c.so"),
        Path("/usr/lib/x86_64-linux-gnu/libmeshx_c.so"),
        Path("/usr/lib/aarch64-linux-gnu/libmeshx_c.so"),
    ]
    return next((c for c in candidates if c.is_file()), None)


def _skbuild_module():
    try:
        import scikit_build_core.build as sb  # type: ignore

        return sb
    except ImportError:
        return None


def _use_pure_python() -> bool:
    flag = os.environ.get("MESHX_PURE_PYTHON", "").strip().lower()
    if flag in {"1", "true", "yes"}:
        return True
    if flag in {"0", "false", "no"}:
        return False
    sb = _skbuild_module()
    if sb is None:
        return _find_prebuilt_lib() is not None
    if not _has_occt_dev() and _find_prebuilt_lib() is not None:
        return True
    return False


@contextmanager
def _cmake_env():
    if not _conda_missing_occt():
        yield
        return
    conda_prefix = os.environ["CONDA_PREFIX"]
    keys = ("CC", "CXX", "CMAKE_ARGS", "PATH", "CONDA_PREFIX")
    saved = {k: os.environ.get(k) for k in keys}
    try:
        if not os.environ.get("CC") and Path("/usr/bin/gcc").is_file():
            os.environ["CC"] = "/usr/bin/gcc"
        if not os.environ.get("CXX") and Path("/usr/bin/g++").is_file():
            os.environ["CXX"] = "/usr/bin/g++"
        # Strip conda bin/prefix so FindHDF5 / FindNetCDF don't mix conda libs with system OCCT.
        conda_norm = str(Path(conda_prefix).resolve())
        path_parts = [
            p for p in os.environ.get("PATH", "").split(os.pathsep)
            if p and not str(Path(p).resolve()).startswith(conda_norm)
        ]
        os.environ["PATH"] = os.pathsep.join(path_parts)
        os.environ.pop("CONDA_PREFIX", None)

        cmake_args = os.environ.get("CMAKE_ARGS", "")
        extra = [
            "-DCMAKE_C_COMPILER=/usr/bin/gcc",
            "-DCMAKE_CXX_COMPILER=/usr/bin/g++",
            f"-DCMAKE_IGNORE_PREFIX_PATH={conda_prefix}",
        ]
        for item in extra:
            key = item.split("=", 1)[0]
            if key not in cmake_args:
                cmake_args = f"{cmake_args} {item}".strip()
        os.environ["CMAKE_ARGS"] = cmake_args
        yield
    finally:
        for k, v in saved.items():
            if v is None:
                os.environ.pop(k, None)
            else:
                os.environ[k] = v


def _metadata_text(proj: dict) -> str:
    name = proj["name"]
    version = proj["version"]
    lines = [
        "Metadata-Version: 2.1",
        f"Name: {name}",
        f"Version: {version}",
    ]
    if proj.get("description"):
        lines.append(f"Summary: {proj['description']}")
    lines.append("License: BSD-3-Clause")
    if proj.get("requires-python"):
        lines.append(f"Requires-Python: {proj['requires-python']}")
    for dep in proj.get("dependencies", []):
        lines.append(f"Requires-Dist: {dep}")
    for extra, deps in proj.get("optional-dependencies", {}).items():
        lines.append(f"Provides-Extra: {extra}")
        for dep in deps:
            lines.append(f'Requires-Dist: {dep}; extra == "{extra}"')
    readme = ROOT / proj.get("readme", "README.md")
    if readme.is_file():
        lines.append("Description-Content-Type: text/markdown")
        lines.append("")
        lines.append(readme.read_text(encoding="utf-8"))
    else:
        lines.append("")
    return "\n".join(lines)


def _entry_points_text(proj: dict) -> str:
    scripts = proj.get("scripts", {})
    if not scripts:
        return ""
    lines = ["[console_scripts]"]
    for name, target in scripts.items():
        lines.append(f"{name} = {target}")
    lines.append("")
    return "\n".join(lines)


def _dist_info_files(proj: dict) -> dict[str, bytes]:
    dist_info = f"{proj['name']}-{proj['version']}.dist-info"
    files = {
        f"{dist_info}/METADATA": _metadata_text(proj).encode("utf-8"),
        f"{dist_info}/WHEEL": (
            "Wheel-Version: 1.0\n"
            "Generator: meshx-pep517\n"
            "Root-Is-Purelib: true\n"
            "Tag: py3-none-any\n"
        ).encode("utf-8"),
    }
    ep = _entry_points_text(proj)
    if ep:
        files[f"{dist_info}/entry_points.txt"] = ep.encode("utf-8")
    return files


def _write_pure_wheel(wheel_directory: str, editable: bool) -> str:
    proj = _load_pyproject()["project"]
    wheel_name = f"{proj['name']}-{proj['version']}-py3-none-any.whl"
    out_path = Path(wheel_directory) / wheel_name
    out_path.parent.mkdir(parents=True, exist_ok=True)

    entries: dict[str, bytes] = {}
    if editable:
        entries[f"{proj['name']}.pth"] = f"{ROOT / 'python'}\n".encode("utf-8")
    else:
        pkg_root = ROOT / "python" / "meshx"
        for src in sorted(pkg_root.rglob("*")):
            if src.is_file() and "__pycache__" not in src.parts and src.suffix != ".pyc":
                rel = src.relative_to(ROOT / "python").as_posix()
                entries[rel] = src.read_bytes()

    entries.update(_dist_info_files(proj))
    dist_info = f"{proj['name']}-{proj['version']}.dist-info"
    record_lines: list[str] = []
    with zipfile.ZipFile(out_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for arcname, data in entries.items():
            zf.writestr(arcname, data)
            digest = base64.urlsafe_b64encode(hashlib.sha256(data).digest()).rstrip(b"=").decode("ascii")
            record_lines.append(f"{arcname},sha256={digest},{len(data)}")
        record_lines.append(f"{dist_info}/RECORD,,")
        zf.writestr(f"{dist_info}/RECORD", ("\n".join(record_lines) + "\n").encode("utf-8"))
    return wheel_name


def get_requires_for_build_wheel(config_settings=None) -> list[str]:
    if _use_pure_python():
        return []
    sb = _skbuild_module()
    if sb is None:
        return ["scikit-build-core>=0.9"]
    return sb.get_requires_for_build_wheel(config_settings)


def get_requires_for_build_editable(config_settings=None) -> list[str]:
    if _use_pure_python():
        return []
    sb = _skbuild_module()
    if sb is None:
        return ["scikit-build-core>=0.9"]
    return sb.get_requires_for_build_editable(config_settings)


def prepare_metadata_for_build_wheel(metadata_directory: str, config_settings=None) -> str:
    if _use_pure_python():
        proj = _load_pyproject()["project"]
        dist_info = f"{proj['name']}-{proj['version']}.dist-info"
        out = Path(metadata_directory)
        for rel, data in _dist_info_files(proj).items():
            target = out / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
        return dist_info
    sb = _skbuild_module()
    assert sb is not None
    with _cmake_env():
        return sb.prepare_metadata_for_build_wheel(metadata_directory, config_settings)


def prepare_metadata_for_build_editable(metadata_directory: str, config_settings=None) -> str:
    if _use_pure_python():
        return prepare_metadata_for_build_wheel(metadata_directory, config_settings)
    sb = _skbuild_module()
    assert sb is not None
    with _cmake_env():
        return sb.prepare_metadata_for_build_editable(metadata_directory, config_settings)


def build_wheel(wheel_directory: str, config_settings=None, metadata_directory=None) -> str:
    if _use_pure_python():
        return _write_pure_wheel(wheel_directory, editable=False)
    sb = _skbuild_module()
    if sb is None:
        raise RuntimeError(
            "scikit-build-core is required to build meshx from source when no prebuilt libmeshx_c.so is available."
        )
    with _cmake_env():
        return sb.build_wheel(wheel_directory, config_settings, metadata_directory)


def build_editable(wheel_directory: str, config_settings=None, metadata_directory=None) -> str:
    if _use_pure_python():
        return _write_pure_wheel(wheel_directory, editable=True)
    sb = _skbuild_module()
    if sb is None:
        raise RuntimeError(
            "scikit-build-core is required to build meshx from source when no prebuilt libmeshx_c.so is available."
        )
    with _cmake_env():
        return sb.build_editable(wheel_directory, config_settings, metadata_directory)


def build_sdist(sdist_directory: str, config_settings=None) -> str:
    sb = _skbuild_module()
    if sb is None:
        raise RuntimeError("scikit-build-core is required to build a source distribution.")
    return sb.build_sdist(sdist_directory, config_settings)
