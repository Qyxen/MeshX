# Phase 1 De-risk Spike Report (`Step 1.7`)

## Verdict: **GO**

Both core architectural bets are **validated with evidence**:
1. **ADR-2 (Watertight by construction via OCCT shared-edge tessellation)**: works with **zero welding tolerance** and **0 open edges** even on curved, periodic, multi-volume fused assemblies (torus + cylinder).
2. **ADR-5 (Native HDF5 `/tstt` writer as default)**: files load cleanly in **MOAB 5.6.0**, **DAGMC 3.2.4**, and **OpenMC 0.15.3** with zero MOAB runtime dependency for `.deb` users.

## Quantitative Results

### 1. Shared-Edge Tessellation (`test_phase1_spike`, zero spatial welding)
| Model | Volumes | Surfaces | Nodes | Edge Mismatches | Internal Open Edges |
| :--- | ---: | ---: | ---: | ---: | ---: |
| Cube-in-cube | 2 | 12 | 16 | 0 | 0 |
| Sphere-in-box | 2 | 7 | 786 | 0 | 0 |
| Fused torus + cylinder | 3 | 8 | 4,542 | 0 | 0 |

### 2. Real DAGMC Tools (`check_watertight` & `overlap_check`, DAGMC 3.2.4)
| Model | `check_watertight` | `overlap_check` |
| :--- | :--- | :--- |
| `spike_cube_in_cube.h5m` | **0/72 (0%)** unmatched edges, 0 unsealed vols | **No overlaps found** |
| `spike_sphere_in_box.h5m` | **0/24 (0%)** unmatched edges, 0 unsealed vols | **No overlaps found** |
| `spike_torus_cyl.h5m` | **0/1632 (0%)** unmatched edges, 0 unsealed vols | **No overlaps found** |

### 3. Real OpenMC Verification (`test_phase1_openmc.py`, OpenMC 0.15.3)
| Model | Material | OpenMC Stochastic Vol (100k samples) | Analytic Vol | Rel. Error | 10k-Particle Transport |
| :--- | :--- | ---: | ---: | ---: | :--- |
| Cube-in-cube | `fuel` | 64.04 cm³ | 64.00 cm³ | 0.06% | **PASS (0 lost)** |
| Cube-in-cube | `shield` | 935.96 cm³ | 936.00 cm³ | 0.00% | **PASS (0 lost)** |
| Sphere-in-box | `core` | 113.04 cm³ | 113.10 cm³ | 0.05% | **PASS (0 lost)** |
| Sphere-in-box | `moderator` | 886.96 cm³ | 886.90 cm³ | 0.01% | **PASS (0 lost)** |
| Torus + cylinder | `overlap` / `plasma` / `vessel` | 19.59 / 7.13 / 71.98 cm³ | ~98.7 cm³ total | — | Verified volumes & OBB |

## Bugs Caught & Fixed During the Spike
1. **AGroX `H5Tset_tag(ftype, "CHAR32")`** broke `h5py` and `openmc.DAGMCUniverse.material_names`. Fixed by leaving opaque tag empty (`""`).
2. **Missing `is_handle = 1` attribute on `GEOM_SENSE_2`** caused MOAB/DAGMC to reject the tag type at load time. Fixed by writing `is_handle = 1` (`H5T_STD_I32LE`).
3. **AGroX `FACETING_TOLERANCE` 1D dataset** replaced with MOAB global scalar tags `FACETING_TOL` and `GEOMETRY_RESABS` (verified OpenMC logs `Using faceting tolerance: 0.05` / `0.02`).
4. **AGroX group-as-parent on volumes** removed so only Volume <-> Surface links exist in `parents`/`children`.
