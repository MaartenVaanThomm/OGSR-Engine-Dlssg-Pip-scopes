# PiP scope optimization results

Generated 2026-12-12 12:09:59 by tools\compare_scope_bench.ps1.

- base manifest: `pip_run_base_20261210_011316.json` (summary `pip_bench_base_20261210_011325_summary.csv`, game exit code 0)
- opt manifest:  `pip_run_opt_20261212_120358.json` (summary `pip_bench_opt_20261212_120409_summary.csv`, game exit code 0)
- tracy zone times are tracy-csvexport means, converted from ns to ms (CPU: mean_ns column; GPU: per-event export aggregated per zone name).

## Tracy data

- both runs have CPU and GPU exports (see the zone tables below)

| Exe | PiP | Avg FPS | 1% low | Frame time mean / p95 | PiP CPU (QPC) | pip_scope_pass CPU | pip_render GPU |
|---|---|---:|---:|---:|---:|---:|---:|
| base | off | 155.1803 | 126.8593 | 6.444 / 6.974 | - | - | - |
| base | on  | 101.699  | 75.5021  | 9.833 / 10.503  | 2.983 | 2.986 | 3.761 |
| opt  | off | 146.6276  | 113.7734  | 6.820 / 7.403  | - | - | - |
| opt  | on  | 120.288   | 84.9348   | 8.313 / 9.111   | 1.944  | 1.951  | 1.655  |

PiP cost (on - off frame time mean): base 3.389 ms, opt 1.493 ms, change 55.9 %.
Noise band (max segment-mean range, on and off): base 0.151 ms, opt 0.322 ms. Verdict threshold = noise_base + noise_opt = 0.473 ms.
cost row: frames = valid off segments, discarded = valid on segments. base cost row valid=1 (frames=3, discarded=3), opt cost row valid=1 (frames=3, discarded=3).
Discarded frames: base off=463 on=313, opt off=445 on=364.

## One option disabled per run

Delta = cost with the option disabled minus control cost. Positive values favour enabling it. The threshold sums both noise bands. Effects overlap.

| Disabled | Off FPS | On FPS | pip_render GPU ms | Cost ms | Noise ms | Delta ms | Threshold ms | Effect of enabling | Manifest |
|---|---:|---:|---:|---:|---:|---:|---:|---|---|
| combine_direct | 155.3074 | 123.335 | 1.928 | 1.669 | 0.080 | 0.176 | 0.401 | within noise | pip_run_opt_no_r_3dss_pip_op_a72b_20261212_113649.json |
| details_cull | 149.0659 | 121.9968 | 1.726 | 1.489 | 0.086 | -0.004 | 0.408 | within noise | pip_run_opt_no_r_3dss_pip_op_0737_20261212_114048.json |
| lens_bounds | 148.7663 | 101.8152 | 3.689 | 3.100 | 0.139 | 1.607 | 0.461 | faster | pip_run_opt_no_r_3dss_pip_op_1b21_20261212_114435.json |
| light_faces | 148.8863 | 121.2545 | 1.720 | 1.532 | 0.259 | 0.039 | 0.580 | within noise | pip_run_opt_no_r_3dss_pip_op_4af1_20261212_114843.json |
| mrt_trim | 148.4889 | 121.1231 | 1.760 | 1.522 | 0.107 | 0.029 | 0.429 | within noise | pip_run_opt_no_r_3dss_pip_opt_mrt_trim_20261212_115221.json |
| skip_dead | 155.5263 | 124.5134 | 1.860 | 1.603 | 0.315 | 0.110 | 0.637 | within noise | pip_run_opt_no_r_3dss_pip_opt_skip_dead_20261212_115607.json |
| sun_frustum | 159.1981 | 129.0865 | 1.586 | 1.465 | 0.132 | -0.028 | 0.454 | within noise | pip_run_opt_no_r_3dss_pip_op_4a03_20261212_115954.json |

## PiP-pass sub-zones (mean ms, base vs opt)

| Zone | CPU base | CPU opt | GPU base | GPU opt |
|---|---:|---:|---:|---:|
| pip_inner_scene | 2.969 | 1.931 | - | - |
| pip_render | - | - | 3.761 | 1.655 |
| pip_rl_shadowed | 1.106 | 0.431 | - | - |
| pip_rl_shadowed_accum | 0.221 | 0.070 | - | - |
| pip_rl_shadowed_prepare | 0.008 | 0.003 | - | - |
| pip_rl_shadowmap_gen | 0.876 | 0.357 | - | - |
| pip_rr_combine | 0.150 | 0.097 | - | - |
| pip_rr_copy_zbuffer | 0.001 | 0.000 | - | - |
| pip_rr_emissive | 0.032 | 0.004 | - | - |
| pip_rr_gbuffer | 1.174 | 0.545 | - | - |
| pip_rr_gpu_combine | - | - | 0.614 | 0.217 |
| pip_rr_gpu_gbuffer | - | - | 0.812 | 0.210 |
| pip_rr_gpu_lights | - | - | 1.235 | 0.459 |
| pip_rr_light_wait | 0.000 | 0.000 | - | - |
| pip_rr_lights | 1.150 | 0.451 | - | - |
| pip_rr_rain | 0.001 | 0.001 | - | - |
| pip_rr_scene_part1 | 0.108 | 0.067 | - | - |
| pip_rr_sky | 0.020 | 0.018 | - | - |
| pip_rr_sun | 0.294 | 0.717 | - | - |
| pip_rr_tail | 0.000 | 0.000 | - | - |
| pip_rr_wallmarks | 0.015 | 0.008 | - | - |
| pip_scope_pass | 2.986 | 1.951 | - | - |

## Main-pass sub-zones (mean ms, base vs opt)

| Zone | CPU base | CPU opt | GPU base | GPU opt |
|---|---:|---:|---:|---:|
| rl_shadowed | 0.489 | 0.459 | - | - |
| rl_shadowed_accum | 0.079 | 0.076 | - | - |
| rl_shadowed_prepare | 0.004 | 0.004 | - | - |
| rl_shadowmap_gen | 0.406 | 0.379 | - | - |
| rr_combine | 0.338 | 0.336 | - | - |
| rr_copy_zbuffer | 0.000 | 0.000 | - | - |
| rr_emissive | 0.032 | 0.033 | - | - |
| rr_gbuffer | 1.087 | 1.088 | - | - |
| rr_gpu_combine | - | - | 3.107 | 3.246 |
| rr_gpu_gbuffer | - | - | 1.138 | 1.231 |
| rr_gpu_lights | - | - | 0.477 | 0.482 |
| rr_light_wait | 0.000 | 0.000 | - | - |
| rr_lights | 0.529 | 0.500 | - | - |
| rr_occq | 0.017 | 0.018 | - | - |
| rr_rain | 0.001 | 0.001 | - | - |
| rr_scene_part1 | 0.171 | 0.165 | - | - |
| rr_sky | 0.015 | 0.013 | - | - |
| rr_sun | 0.305 | 0.298 | - | - |
| rr_tail | 0.019 | 0.018 | - | - |
| rr_wallmarks | 0.013 | 0.013 | - | - |

## Screenshots

Screenshots are taken at the end of each PiP-on segment (1, 3, 5). Paired by segment via the `[pip_bench] screenshot seg=... attempt=... requested` lines in the run log (last attempt per segment).

| On-segment | base | opt |
|---|---|---|
| on-segment 1 | ![on-segment 1 base](<optimization/screens/base_ss_kpawe_2026-12-10_01-14-09-(l01_escape).png>) | ![on-segment 1 opt](<optimization/screens/opt_ss_kpawe_2026-12-12_12-04-52-(l01_escape).png>) |
| on-segment 3 | ![on-segment 3 base](<optimization/screens/base_ss_kpawe_2026-12-10_01-14-49-(l01_escape).png>) | ![on-segment 3 opt](<optimization/screens/opt_ss_kpawe_2026-12-12_12-05-32-(l01_escape).png>) |
| on-segment 5 | ![on-segment 5 base](<optimization/screens/base_ss_kpawe_2026-12-10_01-15-29-(l01_escape).png>) | ![on-segment 5 opt](<optimization/screens/opt_ss_kpawe_2026-12-12_12-06-12-(l01_escape).png>) |

## Verdict

better (d = cost_base - cost_opt = 1.896 ms, threshold = noise_base + noise_opt = 0.473 ms) (cost rows valid: base=1 opt=1)