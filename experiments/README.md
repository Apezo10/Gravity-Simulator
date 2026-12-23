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

`physics_scaling_benchmark` measures the existing exact solver and background
forecast worker without opening a window. Build it with `SIM_BUILD_BENCHMARKS=ON`;
it links the simulation and threading libraries and does not use SFML rendering.
It is excluded from portable app packages.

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

## Recorded Windows baseline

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
pairwise integration cost. This supports profiling both pair scans before further
rendering optimization when targeting scenes with thousands of bodies. An optional
approximate solver is worth prototyping for that scale, while retaining the exact
solver as an accuracy reference. Accelerating gravity alone still leaves the
encounter-limit scan quadratic. No solver or physics behavior is changed here.
