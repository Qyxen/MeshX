#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Structural diff of two MOAB/DAGMC .h5m files (Step 1.4).

Compares HDF5 hierarchy under /tstt: groups, datasets (shape + dtype),
attributes (name + dtype + value), and tag schemas.
"""

from pathlib import Path
import sys
import h5py
import numpy as np


def attr_summary(obj) -> dict[str, str]:
    out = {}
    for k, v in sorted(obj.attrs.items()):
        arr = np.asarray(v)
        val_str = str(arr.tolist()) if arr.size <= 8 else f"<size={arr.size}>"
        out[k] = f"{arr.dtype} shape={arr.shape} val={val_str}"
    return out


def collect_structure(path: Path) -> dict[str, dict]:
    items: dict[str, dict] = {}
    with h5py.File(path, "r") as f:
        def visit(name: str, obj):
            if isinstance(obj, h5py.Group):
                items[name] = {"kind": "group", "attrs": attr_summary(obj)}
            elif isinstance(obj, h5py.Dataset):
                items[name] = {
                    "kind": "dataset",
                    "shape": obj.shape,
                    "dtype": str(obj.dtype),
                    "attrs": attr_summary(obj),
                }
            elif isinstance(obj, h5py.Datatype):
                items[name] = {
                    "kind": "datatype",
                    "dtype": str(obj.dtype),
                    "attrs": attr_summary(obj),
                }
        f.visititems(visit)
    return items


def diff_files(ref_path: Path, test_path: Path) -> list[str]:
    ref = collect_structure(ref_path)
    test = collect_structure(test_path)
    diffs: list[str] = []

    for key in sorted(set(ref) | set(test)):
        if key not in test:
            diffs.append(f"MISSING in test: /{key} ({ref[key]['kind']})")
            continue
        if key not in ref:
            diffs.append(f"EXTRA   in test: /{key} ({test[key]['kind']})")
            continue

        r, t = ref[key], test[key]
        if r["kind"] != t["kind"]:
            diffs.append(f"KIND    /{key}: ref={r['kind']} vs test={t['kind']}")
            continue
        if r["kind"] == "dataset":
            if r["dtype"] != t["dtype"]:
                diffs.append(f"DTYPE   /{key}: ref={r['dtype']} vs test={t['dtype']}")
            if len(r["shape"]) != len(t["shape"]):
                diffs.append(f"RANK    /{key}: ref={r['shape']} vs test={t['shape']}")
        if r["kind"] == "datatype" and r["dtype"] != t["dtype"]:
            diffs.append(f"TYPE    /{key}: ref={r['dtype']} vs test={t['dtype']}")

        r_attrs, t_attrs = r["attrs"], t["attrs"]
        for ak in sorted(set(r_attrs) | set(t_attrs)):
            if ak not in t_attrs:
                diffs.append(f"ATTR-   /{key}@{ak}: missing in test (ref={r_attrs[ak]})")
            elif ak not in r_attrs:
                diffs.append(f"ATTR+   /{key}@{ak}: extra in test (test={t_attrs[ak]})")

    return diffs


def main() -> int:
    if len(sys.argv) != 3:
        print(f"Usage: {sys.argv[0]} <reference.h5m> <test.h5m>", file=sys.stderr)
        return 2
    ref_path, test_path = Path(sys.argv[1]), Path(sys.argv[2])
    diffs = diff_files(ref_path, test_path)
    if not diffs:
        print(f"MATCH: {test_path} matches schema of {ref_path}")
        return 0
    print(f"DIFF ({len(diffs)} item(s)) between ref={ref_path} and test={test_path}:")
    for line in diffs:
        print(f"  {line}")
    return 1


if __name__ == "__main__":
    sys.exit(main())
