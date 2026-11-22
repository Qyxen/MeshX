# SPDX-License-Identifier: BSD-3-Clause
"""Sphinx configuration for MeshX documentation."""

from __future__ import annotations

import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "python"))

project = "MeshX"
copyright = "2026, MeshX Contributors (BSD-3-Clause)"
author = "MeshX Contributors"
release = "0.1.0"
version = "0.1.0"

extensions = [
    "sphinx.ext.autodoc",
    "sphinx.ext.napoleon",
    "sphinx.ext.viewcode",
    "sphinx.ext.intersphinx",
    "sphinx_copybutton",
    "sphinx_design",
]

templates_path = ["_templates"]
exclude_patterns = [
    "_build",
    "Thumbs.db",
    ".DS_Store",
    "adr/**",
    "agrox_audit.md",
    "spike_report.md",
    "user_guide.md",
    "versions.md",
    "dagmc_format.md",
]

source_suffix = ".rst"
master_doc = "index"

html_theme = "furo"
html_title = "MeshX 0.1.0"
html_logo = "_static/meshx.svg"
html_favicon = "_static/meshx.svg"
html_static_path = ["_static"]
html_css_files = ["meshx_viewer.css"]
html_js_files = ["meshx_viewer.js"]

html_theme_options = {
    "light_css_variables": {
        "color-brand-primary": "#2563EB",
        "color-brand-content": "#1D4ED8",
    },
    "dark_css_variables": {
        "color-brand-primary": "#60A5FA",
        "color-brand-content": "#93C5FD",
    },
    "source_repository": "https://github.com/approx-infinity/cad2dagmc",
    "source_branch": "gui",
    "source_directory": "docs/",
}

autodoc_member_order = "bysource"
autodoc_typehints = "description"
napoleon_google_docstring = True
napoleon_numpy_docstring = True

intersphinx_mapping = {
    "python": ("https://docs.python.org/3", None),
}

# Preserve generated assets even when built without libmeshx_c.so
if not os.environ.get("MESHX_LIB"):
    for cand in [
        ROOT / "build" / "release" / "libmeshx_c.so",
        ROOT / "build" / "dev" / "libmeshx_c.so",
        ROOT / "build" / "gui" / "libmeshx_c.so",
    ]:
        if cand.exists():
            os.environ["MESHX_LIB"] = str(cand)
            break
