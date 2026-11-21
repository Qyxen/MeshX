# AGENT.md — cad2dagmc Engineering Rules

## 1. Core Philosophy: Always Keep It Simple
"Simple" means **simple coding style, never simple/dumbed-down algorithms**.
- Write plain, direct C++20 and Python that is easy to read and understand.
- Prefer plain data structs and free functions over deep inheritance, abstract factories, or heavy template metaprogramming.
- Keep functions short with flat control flow (early returns, minimal nesting).
- Avoid premature abstraction: only introduce a polymorphic interface when multiple interchangeable implementations are actively used.
- Add brief comments explaining *why* (especially geometry/topology invariants), not *what*.

## 2. Repository Hygiene
- **Line limit**: every `.hpp` and `.cpp` file must be `<= 500` lines.
- **SPDX header**: every source file starts with `SPDX-License-Identifier: BSD-3-Clause`.
- **Flat structure**: avoid deep nested folders; keep one clear responsibility per file.
- **Error handling**: use `cad2dagmc::Result<T>` across module boundaries instead of throwing exceptions.
- **No mutable globals**: pass state, tolerances, and sinks explicitly.
- **Check before committing**: run `python3 tools/check_repo_hygiene.py`.

## 3. Architecture & Layering (Enforced One-Way DAG)
Dependencies only flow downward:
```text
cad2dagmc_core
  -> cad2dagmc_geom
       -> cad2dagmc_facet
            -> cad2dagmc_dagmc
                 -> cad2dagmc_verify
                      -> cad2dagmc_api
                           -> cad2dagmc_py | cad2dagmc_cli | cad2dagmc_gui
```
- `cad2dagmc_render` may depend on `cad2dagmc_core`, `cad2dagmc_geom`, and `cad2dagmc_facet` only.
- **OCCT handles never cross `cad2dagmc_api`** (`cad2dagmc::Project` is the only facade used by Python, CLI, and GUI).

## 4. Domain Rules
- **Watertight by construction first**: shared-edge tessellation is the primary path; geometric weld/seal is the fallback and faceted-input path.
- **Explicit units and tolerances**: no hidden default tolerances inside algorithms; working units are explicit everywhere (default `cm`).
- **Progress and cancellation**: every operation that can take > 1 s accepts `ProgressSink` and `CancelToken`.
- **General, not special-cased**: never branch on entity names, file names, or hard-coded bounding boxes.
