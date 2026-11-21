# DAGMC `.h5m` Format Contract (`Step 1.2`)

Verified against **MOAB 5.6.0**, **DAGMC 3.2.4**, **OpenMC 0.15.3**, and **h5py 3.16.0**.

## 1. Root Layout (`/tstt`)
- Root group `/tstt` with scalar `H5T_STD_U64LE` attribute `max_id` equal to the largest allocated entity handle.
- Committed enum datatype `/tstt/elemtypes` (`H5T_STD_U8LE`): `Edge=1, Tri=2, Quad=3, Polygon=4, Tet=5, Pyramid=6, Prism=7, Knife=8, Hex=9, Polyhedron=10`.

## 2. Nodes & Elements
- `/tstt/nodes/coordinates`: `H5T_IEEE_F64LE`, shape `(N, 3)`, scalar `H5T_STD_I64LE` attribute `start_id = 1`. Handles `1 .. N`.
- `/tstt/elements/Tri3`: scalar attribute `element_type = 2` (using `/tstt/elemtypes`).
  - `/tstt/elements/Tri3/connectivity`: `H5T_STD_U64LE`, shape `(T, 3)`, 1-based node handles, scalar `H5T_STD_I64LE` attribute `start_id = N + 1`. Handles `N+1 .. N+T`.

## 3. Entity Sets (`/tstt/sets`)
Sets are ordered: Surfaces `[0..S)`, Volumes `[S..S+V)`, Material/BC Groups `[S+V..S+V+G)`, with handles starting at `set_start = N + T + 1`.
- `/tstt/sets/list`: `H5T_STD_I64LE`, shape `(S+V+G, 4)`, scalar `start_id = set_start`. Each row is `[contents_end, children_end, parents_end, flags]` with `flags = 2` (`MESHSET_SET`).
- **Surface sets**: `contents` = triangle handles; `parents` = owning Volume set handle(s) (1 for exterior, 2 for shared).
- **Volume sets**: `children` = bounding Surface set handles; `parents` = empty (**do NOT** add material groups as parents).
- **Group sets**: `contents` = member Volume (or Surface) set handles; no parent/child links.

## 4. Required Tags (`/tstt/tags`)
Every tag group has scalar `H5T_STD_I32LE` attribute `class = 1` (sparse) and a committed datatype `type`.

| Tag | HDF5 Type | Extra Attributes | Values |
| :--- | :--- | :--- | :--- |
| `CATEGORY` | `H5T_OPAQUE(32)` with **empty tag `""`** | `default` (32 zero bytes) | `"Surface"`, `"Volume"`, `"Group"` on all sets |
| `GEOM_DIMENSION` | `H5T_STD_I32LE` | `default = -1` | `2` (Surface), `3` (Volume), `4` (Group) |
| `GLOBAL_ID` | `H5T_STD_I32LE` | `default = 0` | 1-based IDs per dimension |
| `GEOM_SENSE_2` | `H5T_ARRAY([2], H5T_STD_U64LE)` | **`is_handle = 1`** (`H5T_STD_I32LE`), `default = [0, 0]` | `[fwd_vol_handle, rev_vol_handle]` per Surface (`0` = exterior) |
| `NAME` | `H5T_OPAQUE(32)` with **empty tag `""`** | `default` (32 zero bytes) | `"mat:<name>"` on Group sets (max 31 ASCII chars) |
| `FACETING_TOL` | `H5T_IEEE_F64LE` | `default = tol`, `global = tol` | Global mesh tag (no `id_list`/`values` needed) |
| `GEOMETRY_RESABS` | `H5T_IEEE_F64LE` | `default = resabs`, `global = resabs` | Global mesh tag |

## 5. Sense & Orientation Convention (Verified by OpenMC Ray-Fire)
- Triangle winding on a Surface defines its normal by right-hand rule (`(p1 - p0) x (p2 - p0)`).
- **`fwd_vol` (`GEOM_SENSE_2[0]`)** is the volume from which the surface normal points **outward** (positive signed volume when summed with forward winding).
- **`rev_vol` (`GEOM_SENSE_2[1]`)** is the volume into which the surface normal points **inward** (`0` for exterior surfaces).

## 6. Critical Pitfalls Caught in Phase 1
1. **Opaque tag name MUST be `""`**: setting `H5Tset_tag(ftype, "CHAR32")` (as AGroX did) causes `h5py` and `openmc.DAGMCUniverse.material_names` to fail with `OSError: no appropriate function for conversion path`.
2. **`is_handle = 1` attribute on `GEOM_SENSE_2` is mandatory**: without it, MOAB rejects the file with `Tag type in file does not match type in database for "GEOM_SENSE_2"`.
3. **Material groups are `contents`, not `parents`**: putting groups in volume `parents` breaks topology semantics.
4. **Curve (dim 1) and Vertex (dim 0) sets**: not required by MOAB `mbsize`, DAGMC `check_watertight`, `overlap_check`, `GeomQueryTool`, or OpenMC 0.15.3 (verified). Can be added optionally in Phase 6.7 if downstream tools need them.
