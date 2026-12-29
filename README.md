# Gravity Sim

A C++17 gravity simulator with SFML 3 rendering, collision merging, orbit trails,
asteroid launching, and trajectory previews.

On Windows, run `./run.ps1` to build and launch the Release version. The CMake
presets use MinGW at `C:/msys64/ucrt64/bin/g++.exe` and the bundled Ninja.
CMake downloads SFML and nlohmann/json on the first configure.

The executable is named `gravity_sim` (`gravity_sim.exe` on Windows).
For a toolchain-independent build, use the portable presets:

```sh
cmake --preset portable-release
cmake --build --preset portable-release
ctest --preset portable-release
```

These presets use the compiler and default CMake generator from your environment;
choose a generator with `-G Ninja` or `-G "Visual Studio 17 2022"` if needed.
Use `portable-debug` for Debug. On Linux, install the graphics dependencies listed
in `.github/workflows/ci.yml` and configure with `-DSFML_USE_SYSTEM_DEPS=ON`;
graphics tests on a headless machine require `xvfb-run -a ctest --preset portable-release`.
The existing `local` and `release` presets retain the convenient Windows MinGW
paths; machine-specific overrides belong in `CMakeUserPresets.json`.

Project targets enable GCC/Clang `-Wall -Wextra -Wpedantic` or MSVC `/W4`.
All targets explicitly select C++17 rather than relying on compiler defaults.
Use `-DSIM_WARNINGS_AS_ERRORS=ON` to enforce a clean build, as CI does. Fetched
dependencies do not inherit project warning flags. `.clang-format` defines the
C++ style (`clang-format -i path/to/file.cpp`); `.editorconfig` defines whitespace
and indentation for supported editors. VS Code reads the formatting style from
the repository configuration.

The build places `assets/tuffy.ttf` beside the executable. Assets are resolved
relative to the executable, so launching from a different working directory works.
Saves use a stable user-data directory as described below.

To create a portable distribution after building:

```powershell
cmake --install build/release --component Runtime --prefix build/portable
cpack --config build/release/CPackConfig.cmake -B build/packages
```

The install folder and ZIP contain the executable, font, asset credits, README,
and (for MinGW builds) compiler/thread runtime DLLs. Move or extract the whole
folder together; recipients do not need the source checkout or MSYS2. Packages
target the OS and architecture used to build them; Linux/macOS still require
their system graphics libraries. Run `gravity_sim.exe --check-assets` (or
`./gravity_sim --check-assets` on Linux/macOS) to verify asset loading without opening a window.
The `portable_package` CTest check installs and relocates the app, tests it from
another working directory, and verifies that missing assets report a failure.

Trajectory previews run on a background worker while paused or aiming. Changing
the launch replaces the pending forecast; resuming cancels it. Paths appear as
samples become available, and obsolete results are discarded. The worker sends
only newly calculated samples; queued chunks are appended in order even when
the UI polls slowly, without repeatedly copying complete paths. Live simulation
physics also runs on a background worker. The window renders the last completed
state while integration is in progress, so expensive encounters do not block
pause, reset, camera controls, or closing the window. Pause, reset, load, launch,
and speed changes discard obsolete in-flight work. Selection changes preserve
useful physics batches and all-body forecasts. Accepted merge events remap the
latest selection, including picks made while a batch was running. Saves use
the visible, completed state. Catch-up is bounded to 250 ms of wall time; overloaded
scenes run slower rather than building an unlimited backlog. The physics timing
in the performance HUD reports completed worker batches, not UI polling time.

Live physics requests copy integration state without copying existing orbit
trails, reset bodies, or UI settings. Workers return only new trail samples and
merge events, which are applied in physics order after the result is accepted.
Cancelled batches leave visible trail history intact, and trail sampling stays
tied to simulation time, including when a batch contains several merges.

Trail buffers allocate only when samples arrive and grow geometrically up to the
same 1024-point ring limit. Empty trails allocate no sample storage; a newly
seeded body stores one point. Reset, load, undo, and merges release discarded
history buffers. At 10000 newly seeded bodies, trail objects and sample capacity
use about 0.56 MB on a 64-bit build, compared with 164 MB for fixed rings
(both figures exclude allocator overhead). Fully populated trails retain the
same history length, ring order, and sampling schedule.

Trail rendering simplifies the projected path within half a screen pixel while
keeping its fade within one alpha level. It preserves sharp turns and end
tangents, clips against a radius-padded viewport, and keeps visible crossings
even when the body and both segment endpoints are off-screen. Physics and
stored trail samples are unchanged. Body markers use one batched draw with the
same polygon sizes, overlap order, colors, and black-hole outlines.
Unchanged simulation frames reuse a combined trail mesh; camera edits refresh it
immediately. The mesh cache holds at most one million vertices (about 20 MB),
with streaming draws for larger scenes so cache memory remains bounded.

Trajectory-preview dots also reuse projected geometry until fresh worker samples,
camera changes, or selection changes arrive. Off-screen dots are culled with
padding for their radius while preserving spacing and fade on visible dots.
The preview mesh cache uses the same one-million-vertex budget and streams larger
previews in bounded chunks.

The F4 accuracy HUD computes pairwise energy on a separate background worker.
It displays the latest completed sample's simulation time and matching conservation
baseline, refreshing at most twice per second without restarting unfinished scans.
Reset, load, launch, merge, and hiding the HUD discard obsolete samples. While a
replacement is pending, the HUD shows `Accuracy: calculating...`.

Reset, load, and asteroid launch capture an immutable copy of the bodies for the
new conservation baseline without scanning body pairs on the UI thread. The
accuracy worker measures that original state when the HUD is shown and reuses
the result throughout the conservation interval. Physics can advance while the
HUD is hidden without changing the baseline; hidden HUDs perform no accuracy
pair scans. Merges capture a new baseline in the same way.

## Integration accuracy

Press **O** to switch between **Exact** gravity (the default) and **Barnes-Hut**
gravity for large scenes. Barnes-Hut approximates distant groups using their
total mass and center of mass, with opening angle 0.3. Nearby sources and groups
containing the target body are opened. Scenes of 64 bodies or fewer use exact
gravity in either mode. The HUD always names the selected solver.

Both modes use the same adaptive integrator and swept collision detection.
Encounter step sizing uses conservative spatial bounds to skip distant groups
that cannot require a smaller step; it retains the original pair criterion.
Pathological dense scenes can still require quadratic work. Barnes-Hut forces
are not pairwise symmetric, so momentum and energy can drift. **F4** reports
conservation diagnostics calculated from the original pairwise energy formula.
Use Exact for accuracy-sensitive experiments. Fine steps control integration
resolution independently and cannot eliminate force approximation error.

Switching solvers cancels obsolete live physics and forecasts, invalidates cached
accelerations, and preserves the conservation baseline and any existing accuracy
warning. It cannot repair earlier approximation error; reset/load suitable initial
conditions to retry. Solver mode survives reset, load, and undo as a session
preference and is not stored in snapshots. Live integration and forecasts use
the same selected solver. Invalid/unrepresentable tree inputs use direct scans.

The HUD warns when the adaptive integrator must take a step larger than its
encounter criterion allows. This warning stays visible even if later steps are
safe, because earlier integration error remains. It clears only when reset or
load uses initial conditions without a recorded warning.
Forecasts report the warning separately and do not change the live scene.

Press **P** to toggle Standard (4096 substeps per update) and Fine (16384).
Fine mode allows four times smaller minimum steps at potentially greater CPU
cost; it does not guarantee accuracy for every scene. After a warning, enable
Fine and press **R** to retry from the initial conditions, or **F9** to reload a
known-good snapshot. Changing modes alone cannot repair previous error.
If Fine also warns, use less extreme initial conditions. **Up/Down** changes
playback speed only, so it cannot resolve this numerical limit. The integration
mode is kept across reset/load as a session preference, not stored in snapshots.

## Experiment controls

Custom setup accepts optional unit suffixes: `m`, `km`, `AU` for positions and
radius; `m/s`, `km/s` for velocities; `kg` for mass. Unsuffixed values use SI.
Choose **Body list (L)** to browse bodies with Up/Down, edit with Enter, or remove
with Delete. **New orbit** drafts an Earth-like body 1 AU from the selected
primary. Adjust its position, radius and mass, then press **O** to recalculate
counterclockwise circular velocity before adding it. The calculation includes
the primary's motion and both masses; other bodies may perturb this two-body
approximation. Edits replace the selected body only after all fields validate.
**Clear draft** cancels an edit without changing the body.

Press **G** to hide/show the decorative gravity grid. Hiding it skips grid
preparation and drawing; visibility survives reset/load as a session preference.
Small scenes retain the original per-body distortion. Above 64 bodies, the grid
groups visual influences into at most 64 depth-weighted spatial cells, including
off-screen bodies. Sampling adapts from 5 to 50 pixels with scene complexity and
window size, while grid lines remain 50 pixels apart. This visual approximation
does not change gravity, collisions, trails, or forecasts. Camera changes refresh
the grid immediately; body motion refreshes at most 30 times per second.

The bottom toolbar provides Select, Launch, Pause/Resume, Step, Edit, Save, Load,
Reset, Fit, and forecast controls. The active mouse tool is highlighted and named in the
status panel. Buttons wrap into rows as the window narrows; keyboard shortcuts
remain available when the window is too small for the toolbar.

The status panel distinguishes requested playback speed from **Achieved days/s**,
measured from accepted simulation states over at least half a second of wall time.
Waiting frames count toward that rate; pause, aiming, and changes to the
conservation interval restart the measurement. **Physics: working/idle/held**
shows worker activity. Forecasts report completed integration progress from 0 to
100 percent and working/complete/failed status; replacements restart progress.

- **Select (1)** is the default tool. Click a body to inspect it; click empty
  space to deselect. Choose **Launch (2)**, then left-drag in the scene to aim
  and release to launch an asteroid. Shift-click selects in either tool.
  Switching tools cancels an aiming draft. Clicks on the toolbar or status panel
  never launch asteroids; releasing a launch over either panel cancels it.
  Right-drag pans and the mouse wheel zooms in either tool.
- **Tab / Shift+Tab** selects the next/previous body in scene order, wrapping at
  either end. With no selection, Tab starts at the first body and Shift+Tab at
  the last. This works in either mouse tool, including for overlapping or
  off-screen bodies. Press **F** to follow the selection; cycling while following
  moves the camera to the new body. Selection changes preserve active physics
  work and all-body forecasts. Inside dialogs, Tab keeps its field-navigation role.
- **Preview On/Off (T)** toggles trajectory forecasting. Turning it off cancels
  pending work and clears forecast dots, including while aiming. Launching still
  works with previews off.
- **Days (H)** cycles the forecast horizon through **1, 7, 30, and 90 days**.
  The default is 90 days. Changing the horizon immediately replaces the forecast.
- **Paths: All/One (B)** chooses all body paths or only the selected body's path
  while paused. One-body mode waits for a selection and continues that body's
  path through merges. All bodies still contribute to gravity in either mode;
  only recorded paths are restricted. While aiming, either mode records only
  the draft asteroid's path. Shorter horizons reduce integration work; one-body
  mode reduces stored and transferred samples, without reducing force scans.
  Forecast preferences survive reset/load and are not stored in snapshots.
- **Space** or **Pause/Resume** pauses/resumes. While paused, click **Step 30 min**
  in the toolbar or press **N** to advance exactly one 1800-second physics step and stay
  paused. This uses the background physics worker, independent of playback
  speed. Repeated presses while a step is pending do not queue extra steps.
  Reset, load, launch, edit, undo, and resuming discard an obsolete pending step.
- **Edit** or **F2** opens the selected body's editor. Change mass, radius,
  or X/Y velocity in SI units, using scientific notation if desired. Click a
  field or use Tab/Shift+Tab; Enter or **Apply and pause** commits all fields
  together. Invalid values keep the editor open without changing the scene.
  Esc/**Cancel** returns to the previous pause state. Applying leaves the scene
  paused, preserves position/name/color/black-hole status, and starts a new
  conservation baseline without clearing an existing accuracy warning.
- **Ctrl+Z** undoes the last launch or body edit, keeping up to eight actions.
  It restores the entire state and simulation time from immediately before that
  action, including bodies that have since merged, then pauses and restarts
  trails and the conservation baseline. Undoing an aiming draft cancels it
  without consuming a committed action. Reset/load clear undo history. Playback
  speed, integration mode, and HUD preferences stay unchanged; undo history is
  not saved in snapshots or copied into physics requests.
- **F1** expands/collapses the help panel, which starts collapsed. Selected-body
  details and warnings remain visible in the compact view. Keyboard stepping is
  available even when the window is too small to display the toolbar.

Opening the body editor holds simulation time and cancels an asteroid being
aimed. Time spent in the editor never becomes playback catch-up time. Edits
leave historical trails intact; reset continues to use the original/loaded
starting bodies. Save the edited experiment to make it a reusable starting point.

## Saving experiments

- **F5** opens the save menu. Type a name and press Enter or click Save.
  Names support 1-32 letters, numbers, spaces, hyphens, and underscores, with no
  leading or trailing spaces. Selecting an existing name lets you overwrite it
  after a second confirmation; Esc cancels that confirmation.
- **F9** opens the load menu. Select a snapshot with the mouse or Up/Down, then
  press Enter or click Load. Previous/Next browse pages of saved experiments.
- Simulation time is held while either menu is open. Cancel resumes the prior
  running/paused state. Loading fits the camera and pauses; Space continues.
  The loaded bodies become the new **R** reset point. Opening a menu cancels an
  asteroid still being aimed.
- Named snapshots live in `saves/slot-<name>.json` under the application data directory.
  An existing `simulation.json` appears as **Legacy quick-save** in the menu.
  Saving that entry creates a named copy and leaves the legacy file intact.
- Failed saves/loads stay in the menu with an error. A failed load leaves the
  current scene intact; a failed save does not replace the previous snapshot.

The default data directory is `%LOCALAPPDATA%/GravitySim` on Windows,
`~/Library/Application Support/GravitySim` on macOS, and
`$XDG_DATA_HOME/GravitySim` (or `~/.local/share/GravitySim`) on Linux. The menu
shows the save folder; `gravity_sim --save-directory` prints its full path without
opening a window. Launching from a shortcut or another directory uses the same saves.
For portable use, pass `--portable` or create an empty `portable.txt` beside the
executable: saves then live beside that executable. The folder must be writable.
Existing working-directory saves are left intact. Copy your old `saves` folder
and optional `simulation.json` into the chosen data directory to migrate them.

Snapshots preserve full double precision for positions, velocities, mass, and
radius, plus body names, colors, black hole flags, elapsed time, simulation speed,
launch properties, and whether the integration accuracy limit was reached.
Loading or resetting a warned snapshot preserves its warning; it cannot repair
previous numerical error. Integration mode remains a session preference.
New snapshots use format version 2. Version 1 snapshots still load, but their
unrecorded accuracy history cannot be recovered and defaults to no warning.
An asteroid still being aimed is excluded. Trails,
selection, and conservation baselines restart when loading. Reset starts time at
zero, using the loaded bodies. The versioned JSON format supports up to 10000
bodies and 16 MiB per file. Use distinct names to keep multiple experiments.

Custom setup and asteroid launches share the 10000-body snapshot limit. At the
limit, launches are rejected before forecasting or committing, preserving the
scene and undo history. A merge frees space for another launch.

Snapshots use the same body limits as custom setup: position within +/-1e20 m,
velocity within +/-1e8 m/s, radius from 1e-3 to 1e15 m, and mass from 1e-12 to
1e40 kg. Out-of-range snapshots are rejected without changing the scene. Saving
a scene that has evolved beyond these limits fails without replacing the previous
save.

Snapshot loading accepts files up to 16 MiB and at most 64 JSON nesting levels,
including optional metadata. Files beyond either limit report an error and leave
the current scene and pending launch intact.

Asteroid launches enforce those same position and velocity limits before preview
or commit. An invalid launch is cancelled with a HUD message: pan closer to the
origin for an out-of-range position, or retry with a shorter drag for excessive
velocity. Rejection preserves the scene and undo history.

## Checks

The `simulation` library exposes only `Simulation/` headers. Graphics-independent
trails, forecast/accuracy workers, and throughput measurements live there and can
be used without SFML. `rendering` owns the SFML menus, controller and renderer and
exports `Rendering/` only to its consumers. `SimulationSession` keeps UI choices
in `SessionPreferences preferences`; worker requests copy integration state only.
Session mutations are implemented in `simulation_session.cpp`, with shared
integration templates and small read-only accessors kept in the header.

Setup, save/load and body-edit dialogs share `runDialog` for event pumping,
window close, letterboxed resize and presentation. Their controllers receive SFML
events and mapped pointer positions without owning a window. `dialog_controls`
tests the actual controllers, including setup orbits/edits, invalid body edits,
cancel/apply, overwrite confirmation and paginated loading. All text fields use
the same bounded ASCII editing helper.

Keyboard shortcuts and toolbar actions dispatch shared application commands through
`ApplicationController`. It handles scene input, panel hit testing, and physics
cancellation, returning window, dialog, and timing effects to the main loop.
Controller tests exercise SFML events without opening a window, including disabled
controls, launch cancellation, selection, and repeated manual stepping.

Simulation bodies, trails, selection, pause state, elapsed time, and launch drafts
are exposed through read-only session accessors. Change controls through session
methods so physics revisions invalidate pending physics work. Selection has its
own revision and never invalidates integration, trail geometry, or all-body
forecasts; selected-only forecasts refresh when their tracked body changes.
Physics requests carry no selection snapshot. Merge events are replayed onto
the current selection when accepting a batch, preserving follow/deselect intent.
Cancelling an absent launch draft is a no-op, so camera and tool changes also
preserve pending physics. The session also checks
each batch's originating session, revision, and fractional playback timing before
accepting it; stale or already consumed batches cannot overwrite newer state.

GitHub Actions builds the application and runs all tests from fresh checkouts
on every push and pull request. Linux Release uses system graphics dependencies
and a virtual display with software OpenGL. A separate Linux Clang build enables
AddressSanitizer and UndefinedBehaviorSanitizer; sanitizer findings fail the job.
Leak detection is disabled for this full-suite graphics run because Mesa/X11
retain process-global allocations. Windows Release uses MSYS2 UCRT64/MinGW and
Mesa software rendering. It also extracts the portable ZIP and checks its assets
from another working directory without MSYS2 on PATH, then uploads the verified
ZIP as a workflow artifact. CI does not reuse local CMake caches or generated
dependency trees.

To run the sanitizer configuration on Linux with Clang (or GCC), using the same
graphics dependencies as CI:

```sh
cmake -S . -B build/sanitizers -G Ninja -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=ON \
  -DSFML_USE_SYSTEM_DEPS=ON -DSIM_ENABLE_SANITIZERS=ON
cmake --build build/sanitizers --parallel 2
ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 \
  UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 LIBGL_ALWAYS_SOFTWARE=1 \
  xvfb-run -a ctest --test-dir build/sanitizers --output-on-failure --no-tests=error
```

Sanitizers are off by default and require GCC or Clang on a non-Windows platform.
Enabling the option instruments project libraries, the app, and tests; fetched
third-party libraries keep their normal build settings.

Build outputs belong in `build/`, `build-*`, or `cmake-build-*` directories,
which are ignored by Git. Personal preset overrides belong in the ignored
`CMakeUserPresets.json`. The bundled Ninja in `.tools/` remains a tracked build
tool required by the Windows presets.

Historical standalone benchmark and collision probes are kept in `experiments/`;
they are not part of the automated test suite.

For repeatable integration and background-forecast scaling measurements:

```powershell
cmake --preset release -DSIM_BUILD_BENCHMARKS=ON
cmake --build --preset release --target physics_scaling_benchmark
./build/release/physics_scaling_benchmark.exe --counts 100,1000,3000 --steps 12 --runs 3 --days 1
```

The optional benchmark emits CSV to stdout and build metadata to stderr. It reports
integration time per step, time to the first forecast samples, and full forecast
latency for all-body and selected-body paths. Each workload has one warmup followed
by the requested measured runs. CI builds the benchmark and runs a small correctness
smoke check without enforcing machine-dependent performance thresholds.
See [benchmark methodology and recorded results](experiments/README.md).

```powershell
cmake --preset release
cmake --build --preset release
ctest --test-dir build/release --output-on-failure
```
