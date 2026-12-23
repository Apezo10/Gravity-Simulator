# Physics scaling benchmark

## Grid preparation benchmark

With `SIM_BUILD_BENCHMARKS=ON`, build `grid_scaling_benchmark` and run
`./build/release/grid_scaling_benchmark.exe` on Windows (omit `.exe` elsewhere).
It emits CSV for 100, 1000, 3000, and 10000 bodies at 800x600 and 1920x1080.
Each case uses low-mass bodies on a deterministic lattice with 5e10 m spacing,
one untimed warmup, and five camera pans, reporting median rebuild time.
The measurement includes field aggregation and mesh preparation, excluding drawing,
physics, window creation, and initial allocation. It also reports the number of
distortion groups and sampling spacing. Use Release with sanitizers off for timings.
`--smoke` checks both viewport sizes with 100 bodies and one measured pan. CI runs
this functional check without machine-dependent timing thresholds.

The decorative grid retains per-body distortion for up to 64 bodies. Larger scenes
combine influences in an 8x8 screen-space partition, with separate edge cells for
off-screen influences. Centers are weighted by visual depth rather than mass;
depths are summed. This bounds each point's scan to 64 groups while preserving
distant contributions. Samples use 5, 10, 25, or 50 pixel spacing, targeting at most
200000 well evaluations per rebuild; very large viewports can exceed that target
at the coarsest spacing. Grouping and coarser sampling approximate the decorative
field only. Existing small-scene appearance checks and clustered reference checks
guard the exact cases; large-scene tests verify finite geometry and bounded work.

`physics_scaling_benchmark` measures the selected gravity solver and background
forecast worker without opening a window. Build it with `SIM_BUILD_BENCHMARKS=ON`;
it links the simulation and threading libraries and does not use SFML rendering.
It is excluded from portable app packages.

The benchmark now accepts `--solver exact|tree` (default `exact`). Solver choice
is recorded in stderr metadata and in an appended CSV column. Use otherwise
identical options for comparisons. `tree` enables Barnes-Hut above 64 bodies;
both modes use the spatial encounter scan. The prior recorded baseline below
predates that scan and is retained as historical data.

The balanced spatial tree uses median splits, leaf buckets of at most eight
bodies, mass-weighted centers, and a width/distance opening threshold of 0.3.
Any node containing the target body is opened to prevent self-force; nearby
leaves are summed directly. Median splits terminate even for coincident points.
This is a binary spatial partition applying the
[Barnes-Hut grouping criterion](https://arborjs.org/docs/barnes-hut), rather than
a fixed four-child quadtree. Dense/adversarial workloads can approach quadratic
cost, and ordinary Barnes-Hut traversal does not enforce pairwise force symmetry.

Encounter traversal bounds each target's minimum distance to a node, maximum
individual source mass, and maximum relative speed from velocity component
ranges. It prunes only if no source can tighten the current step limit. Leaf
pairs use the original criterion; outward rounding and conservative slack guard
pruning boundaries. The search is capped at the largest step the integrator
could take, so distant pairs that cannot constrain that step need no evaluation.
This optimization applies to Exact mode too and does not approximate step sizing.

`gravity_tree` tests compare encounter limits to brute force on randomized and
collinear scenes with mass/speed outliers, compare force error against direct
sums, and compare ten-day trajectories and conservation for a massive disk.
They also cover small-scene fallback, collision chains, degenerate bounds,
cancellation, solver changes, and synchronous/background equivalence. CI runs
an additional 128-body tree forecast smoke benchmark without timing thresholds.

```powershell
cmake --preset release -DSIM_BUILD_BENCHMARKS=ON
cmake --build --preset release --target physics_scaling_benchmark
./build/release/physics_scaling_benchmark.exe --counts 100,1000,3000 --steps 12 --runs 3 --days 1 |
  Set-Content -Encoding utf8 build/physics-scaling.csv
```

On Linux, configure with `cmake -S . -B build/benchmark -G Ninja
-DCMAKE_BUILD_TYPE=Release -DSIM_BUILD_BENCHMARKS=ON`, build the same target,
and run `./build/benchmark/physics_scaling_benchmark` with the same arguments.
Use an optimized build with sanitizers disabled for comparable timings.

## Methodology

- Body counts include one solar-mass primary. The remaining bodies have mass
  1e12 kg and radius 1000 m, occupy a disk with fixed radial extent, and start
  with circular velocities around the primary. Golden-angle placement is
  deterministic and uses no random generator. Adding bodies increases density;
  this is a sparse orbital workload, not a dense merger or extreme encounter test.
- All workloads use the Standard integrator and 1800-second physics steps.
  The scene's initial accelerations are calculated before timing. Integration
  times exclude system copying and include the requested number of updates.
- Forecast latency uses the actual `AsyncTrajectoryPreview` worker. Timing starts
  before submitting the snapshot and ends when the final result is consumed.
  It includes request copying, scheduling, integration, sample transfer, and
  appending paths. A long-lived worker is reused across runs; thread startup and
  shutdown are outside the measurements. Rendering and UI frame delays are excluded.
- The foreground consumer requests a 1 ms sleep between polls. OS timer granularity
  can make it longer, especially on Windows, so short forecasts can finish before
  the first poll. First-sample latency measures visibility to this consumer, not
  the instant the worker calculates a point. Larger forecasts publish progressively.
- Each workload has one untimed warmup and three measured runs by default. CSV
  reports minimum, median, maximum, and median milliseconds per physics step;
  forecast rows also report median first-sample latency and recorded point count.
  One forecast day is 48 updates and four points per recorded path. Selected mode
  tracks the last orbiter, while every body continues to contribute gravity.
- A numerical checksum must match across repetitions of each workload. Unexpected
  merges, accuracy warnings, worker failures, nonfinite checksums, and incorrect
  sample counts fail the benchmark rather than producing misleading timing rows.
  Checksums are for repeatability within a build; cross-platform floating-point
  results need not be bit-identical.

`--counts` accepts comma-separated positive counts up to the shared application
limit. `--steps`, `--runs`, and `--days` control integration updates, measured
repetitions, and forecast horizon. `--timeout-seconds` defaults to 120 per run;
integration checks it between updates, while forecasts cancel pending work when
it expires. Failed runs return a nonzero exit code and may leave partial CSV;
only use complete, successful runs for comparisons. `--help` lists defaults.

CI enables the target on Linux Release, Linux ASan/UBSan, and Windows Release.
An eight-body smoke run checks all workloads, sample counts and repeatability;
an invalid-count check verifies failure. No timing thresholds are used.

## Spatial solver measurements

Measured on 2026-12-23 on Windows 11 Home 10.0.26300, AMD Ryzen 9 8945HX,
GNU 15.2.0 UCRT64, 64-bit Release (`-O3 -DNDEBUG`, sanitizers off). Exact and
tree runs were sequential, with no simultaneous builds or test runs. Each used
`--counts 100,1000,3000 --steps 12 --runs 3 --days 1`, one warmup per workload,
and either `--solver exact` or `--solver tree` (opening angle 0.3).
Raw CSV: [Exact](results/physics_scaling_spatial_exact_windows.csv),
[Barnes-Hut](results/physics_scaling_spatial_tree_windows.csv).

| Bodies | Exact ms/step | Barnes-Hut ms/step | Exact all-path forecast ms | Barnes-Hut all-path forecast ms |
| ---: | ---: | ---: | ---: | ---: |
| 100 | 0.143 | 0.226 | 16.30 | 16.06 |
| 1,000 | 8.396 | 7.875 | 410.08 | 386.04 |
| 3,000 | 69.358 | 31.918 | 3337.58 | 1548.12 |

At 3000 bodies, conservative encounter pruning alone reduces integration from
the prior 134.941 ms/step to 69.358 ms/step. Barnes-Hut reduces it further to
31.918 ms/step, about 2.2 times faster than current Exact and 4.2 times faster
than the prior baseline. At 100 bodies the tree is slower: tree traversal has
overhead and is intended for larger populations. These are local measurements,
not portable timing guarantees. The workload's orbiters have tiny masses compared
with the primary; matching printed checksums between solvers does not establish
their accuracy for strongly interacting systems. The separate force-error and
massive-disk tests provide numerical checks for those cases.

## Recorded Windows baseline (before spatial solver changes)

Measured on 2026-12-22 with Windows 11 Home 10.0.26300, an AMD Ryzen 9 8945HX
(16 cores / 32 logical processors), and GNU 15.2.0 UCRT64, 64-bit Release
(`-O3 -DNDEBUG`, sanitizers off). Physics integration uses one thread; forecast
integration runs on one background worker. No other test/build workload was run
concurrently. These are local measurements, not a hardware-independent guarantee.

The command above used 12 integration updates, a one-day forecast, one warmup,
and three measured runs. [Raw CSV](results/physics_scaling_windows.csv) and the
measurements below provide a baseline for future solver changes.

| Bodies | Integration ms/step | All paths: first sample / complete (ms) | Selected path: first sample / complete (ms) |
| ---: | ---: | ---: | ---: |
| 100 | 0.200 | 15.79 / 15.79 | 15.67 / 15.67 |
| 1,000 | 16.187 | 186.72 / 740.36 | 189.73 / 721.25 |
| 3,000 | 134.941 | 1,636.04 / 6,417.97 | 1,645.80 / 6,516.62 |

These medians show integration becoming about 81 times slower for ten times as
many bodies, then about 8.3 times slower for another threefold increase. This is
consistent with the exact solver's quadratic acceleration and encounter-limit
pair scans; fixed overhead also affects small scenes. This benchmark measures
whole updates, so it does not attribute time to individual functions.

Selected-body forecasts reduce recorded points from 400/4,000/12,000 to four,
but completion latency remains similar. Reducing path storage cannot remove the
pairwise integration cost. These historical measurements motivated the optional
Barnes-Hut solver and spatial encounter scan described above. Exact gravity
remains the default and the reference for numerical comparisons.
