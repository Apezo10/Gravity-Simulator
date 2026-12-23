#pragma once
#include "planet_system.hpp"
#include "orbit_trail.hpp"
#include "simulation_timing.hpp"
#include <optional>
#include <memory>
#include <deque>
#include <utility>
#include "input_limits.hpp"
#include "accuracy_stats.hpp"
#include "preview_settings.hpp"

struct AsteroidLaunch {
    static constexpr double speedPerPixel = 300.0;
    double x, y;
    double vx = 0, vy = 0;
    double radius = 1000.0, mass = 1.0e12;

    std::optional<std::size_t> invalidField() const {
        const double values[] = {x, y, vx, vy, radius, mass};
        for (std::size_t field = 0; field < 6; ++field) {
            if (!InputLimits::valid(field, values[field])) return field;
        }
        return std::nullopt;
    }

    bool addTo(PlanetSystem& system) const {
        if (invalidField() || system.getBodies().size() >= InputLimits::maxBodies) return false;
        system.addAsteroid(x, y, vx, vy, radius, mass);
        return true;
    }
};

enum class MouseTool { Select, Launch };

// Application state independent of the window and keyboard bindings.
class SimulationSession {
    friend struct SimulationSessionTestAccess;
    std::vector<Planet> initialBodies;
    bool initialAccuracyLimited = false;
    SimulationTiming timing;
    int stepsSinceTrailSample = 0;
    std::uint64_t revision = 0;
    std::uint64_t selectionRevisionValue = 0;
    // Freeze the start of each conservation interval without scanning pairs.
    // Copies sent to workers share this immutable snapshot, even after physics
    // advances or the UI resets/launches again.
    std::shared_ptr<const std::vector<Planet>> accuracyBaseline;
    std::uint64_t conservationInterval = 0;

    // Integer quarter-speed units represent 0.25x through 4x exactly.
    int speedQuarters = 4;
    double launchMass = 1.0e12;
    double launchRadius = 1000.0;

    struct UndoState {
        PlanetSystem system;
        SimulationTiming timing;
        int stepsSinceTrailSample;
        std::optional<std::size_t> selected;
        double elapsedSeconds;
        bool following;
    };
    std::deque<UndoState> undoHistory;

    bool validateLaunch(const AsteroidLaunch& draft) {
        if (system.getBodies().size() >= InputLimits::maxBodies) {
            fileStatus = "Launch rejected: " + InputLimits::bodyCountError();
            return false;
        }
        const auto field = draft.invalidField();
        if (!field) return true;
        fileStatus = std::string("Launch rejected: ") + InputLimits::error(*field);
        if (*field < 2) fileStatus += "\nPan closer to the origin and try again.";
        else if (*field < 4) fileStatus += "\nUse a shorter drag and try again.";
        return false;
    }

    void rememberUndo() {
        undoHistory.push_back({system, timing, stepsSinceTrailSample, selected, elapsedSeconds, following});
        if (undoHistory.size() > 8) undoHistory.pop_front();
    }

    void restartTrails() {
        const auto& bodies = system.getBodies();
        // Fresh buffers release high-water storage after reset/load/undo.
        std::vector<OrbitTrail> fresh(bodies.size());
        for (std::size_t i = 0; i < bodies.size(); ++i) fresh[i].add(bodies[i]);
        trails.swap(fresh);
    }

    void applyTrailMerge(std::size_t survivorIndex, std::size_t removedIndex) {
        trails[survivorIndex] = OrbitTrail{
        };
        trails.erase(trails.begin() + removedIndex);
    }

    static void remapSelection(std::optional<std::size_t>& selected,
        std::size_t survivorIndex, std::size_t removedIndex) {
        if (!selected) {
            return;
        }


        // Follow the survivor, or shift an index affected by the removal.
        if (*selected == removedIndex) {
            selected = survivorIndex;
        } else if (*selected > removedIndex) {
            --*selected;
        }
    }

    void remapSelectedBody(std::size_t survivorIndex, std::size_t removedIndex) {
        const auto previous = selected;
        remapSelection(selected, survivorIndex, removedIndex);
        if (selected != previous) ++selectionRevisionValue;
    }

    template <typename State, typename Merge, typename Sample>
    static void stepPhysics(State& state, const SimulationCancellation& cancellation,
        Merge merged, Sample sampled) {
        cancellation.check();
        ++state.revision;
        const auto merges = state.system.update(PHYSICS_STEP_SECONDS, cancellation);
        for (const auto& [survivorIndex, removedIndex] : merges) {
            merged(survivorIndex, removedIndex);
        }
        if (!merges.empty()) {
            state.accuracyBaseline = std::make_shared<const std::vector<Planet>>(state.system.getBodies());
            ++state.conservationInterval;
        }
        state.elapsedSeconds += PHYSICS_STEP_SECONDS;
        if (++state.stepsSinceTrailSample == 4) {
            sampled(state.system.getBodies());
            state.stepsSinceTrailSample = 0;
        }
    }

    // Stepping and playback share physics and trail sampling. A manual step
    // never consumes the fractional playback tick or depends on speed.
    template <typename State, typename Merge, typename Sample>
    static void advancePhysics(State& state, std::int64_t microseconds,
        const SimulationCancellation& cancellation, Merge merged, Sample sampled) {
        state.timing.advance(microseconds, [&](double) {
            stepPhysics(state, cancellation, merged, sampled);
        }, state.speedQuarters);
    }

public:
    // A worker owns only integration state and the new trail events produced
    // by its batch. Existing trails, reset bodies and UI state stay on the UI.
    class Advance {
        friend class SimulationSession;
        const SimulationSession* owner;
        const std::uint64_t sourceRevision;
        const SimulationTiming sourceTiming;
        PlanetSystem system;
        SimulationTiming timing;
        int stepsSinceTrailSample;
        std::uint64_t revision;
        std::shared_ptr<const std::vector<Planet>> accuracyBaseline;
        std::uint64_t conservationInterval;
        int speedQuarters;
        double elapsedSeconds;
        struct TrailUpdate {
            bool isMerge = false;
            std::size_t survivor = 0, removed = 0;
            std::vector<WorldPoint> points;
        };
        std::vector<TrailUpdate> trailUpdates;

        explicit Advance(const SimulationSession& source)
            : owner(&source), sourceRevision(source.revision), sourceTiming(source.timing),
              system(source.system), timing(source.timing),
              stepsSinceTrailSample(source.stepsSinceTrailSample), revision(source.revision),
              accuracyBaseline(source.accuracyBaseline), conservationInterval(source.conservationInterval),
              speedQuarters(source.speedQuarters), elapsedSeconds(source.elapsedSeconds) {}

    public:
        Advance(const Advance&) = delete;
        Advance& operator=(const Advance&) = delete;
        Advance& operator=(Advance&&) = delete;
        Advance(Advance&& other) noexcept
            : owner(std::exchange(other.owner, nullptr)), sourceRevision(other.sourceRevision),
              sourceTiming(other.sourceTiming),
              system(std::move(other.system)), timing(other.timing),
              stepsSinceTrailSample(other.stepsSinceTrailSample), revision(other.revision),
              accuracyBaseline(std::move(other.accuracyBaseline)),
              conservationInterval(other.conservationInterval), speedQuarters(other.speedQuarters),
              elapsedSeconds(other.elapsedSeconds),
              trailUpdates(std::move(other.trailUpdates)) {}

        bool isCurrentFor(const SimulationSession& session) const {
            // Fractional ticks can change without moving bodies. Check timing
            // directly so those changes don't invalidate render geometry caches.
            return owner == &session && sourceRevision == session.revision &&
                sourceTiming == session.timing;
        }

        void stepOnce(const SimulationCancellation& cancellation = {}) {
            stepPhysics(*this, cancellation,
                [this](std::size_t survivor, std::size_t removed) {
                    trailUpdates.push_back({true, survivor, removed, {}});
                },
                [this](const std::vector<Planet>& bodies) {
                    TrailUpdate update;
                    update.points.reserve(bodies.size());
                    for (const auto& body : bodies) update.points.push_back({body.getX(), body.getY()});
                    trailUpdates.push_back(std::move(update));
                });
        }

        void advance(std::int64_t microseconds, const SimulationCancellation& cancellation = {}) {
            advancePhysics(*this, microseconds, cancellation,
                [this](std::size_t survivor, std::size_t removed) {
                    trailUpdates.push_back({true, survivor, removed, {}});
                },
                [this](const std::vector<Planet>& bodies) {
                    TrailUpdate update;
                    update.points.reserve(bodies.size());
                    for (const auto& body : bodies) {
                        update.points.push_back({body.getX(), body.getY()});
                    }
                    trailUpdates.push_back(std::move(update));
                });
        }
    };

private:
    PlanetSystem system;
    std::vector<OrbitTrail> trails;
    bool paused = false;
    std::optional<std::size_t> selected;
    double elapsedSeconds = 0;
    std::optional<AsteroidLaunch> launch;

public:
    // Presentation preferences do not affect integration and survive commits.
    MouseTool mouseTool = MouseTool::Select;
    PreviewSettings previewSettings;
    bool following = false;
    bool showPerformance = false;
    bool showAccuracy = false;
    bool showHelp = false;
    bool showGrid = true;
    std::string fileStatus;

    const PlanetSystem& getSystem() const { return system; }
    const std::vector<OrbitTrail>& getTrails() const { return trails; }
    std::optional<std::size_t> selectedBody() const { return selected; }
    double elapsedTime() const { return elapsedSeconds; }
    bool isPaused() const { return paused; }
    const std::optional<AsteroidLaunch>& pendingLaunch() const { return launch; }

    bool wantsPreview() const {
        return previewSettings.enabled && (paused || launch) &&
            (!previewSettings.selectedOnly || selected || launch);
    }

    void setPaused(bool enabled) {
        if (paused == enabled) return;
        paused = enabled;
        ++revision;
    }

    // Invalid picks clear selection; callers cannot retain an out-of-range index.
    void selectBody(std::optional<std::size_t> index) {
        if (index && *index >= system.getBodies().size()) index.reset();
        if (selected == index) return;
        selected = index;
        if (!selected) following = false;
        ++selectionRevisionValue;
    }

    // Loaded bodies become the reset point; rebuild transient state and caches.
    void restore(const std::vector<Planet>& bodies, double elapsed, int quarters,
        double mass, double radius, bool accuracyLimited = false) {
        initialBodies = bodies;
        initialAccuracyLimited = accuracyLimited;
        reset();
        elapsedSeconds = elapsed;
        speedQuarters = quarters;
        setLaunchProperties(mass, radius);
        paused = true;
    }

    explicit SimulationSession(const PlanetSystem& initial) : initialBodies(initial.getBodies()),
        initialAccuracyLimited(initial.accuracyLimitReached()) {
        system.setApproximateGravity(initial.usesApproximateGravity());
        reset();
    }

    SimulationSession(const SimulationSession&) = default;
    // Replacing a live session must go through restore(), which invalidates work.
    SimulationSession& operator=(const SimulationSession&) = delete;

    double speed() const {
        return speedQuarters / 4.0;
    }
    std::uint64_t accuracyInterval() const { return conservationInterval; }
    const std::shared_ptr<const std::vector<Planet>>& getAccuracyBaselineBodies() const {
        return accuracyBaseline;
    }

    std::uint64_t stateRevision() const {
        return revision;
    }

    // Selection changes affect inspection and highlighting, never integration.
    std::uint64_t selectionRevision() const { return selectionRevisionValue; }

    void toggleFineSteps() {
        system.setFineSteps(!system.usesFineSteps());
        ++revision; // Cancel old live work and regenerate the forecast.
    }

    void toggleGravitySolver() {
        system.setApproximateGravity(!system.usesApproximateGravity());
        ++revision; // Discard work and forecasts using the other solver.
    }

    void faster() {
        const int next = std::min(16, speedQuarters * 2);
        if (next == speedQuarters) return;
        speedQuarters = next;
        ++revision;
    }

    void slower() {
        const int next = std::max(1, speedQuarters / 2);
        if (next == speedQuarters) return;
        speedQuarters = next;
        ++revision;
    }

    double asteroidMass() const { return launchMass; }
    double asteroidRadius() const { return launchRadius; }

    // Bounded controls cover small projectiles through star-mass experiments.
    // Reject nonfinite inputs before clamping to keep invalid physics out.
    void setLaunchProperties(double mass, double radius) {
        if (!std::isfinite(mass) || !std::isfinite(radius) || mass <= 0 || radius <= 0) return;
        mass = std::clamp(mass, 1.0, 1.0e30);
        radius = std::clamp(radius, 1.0, 1.0e9);
        if (mass == launchMass && radius == launchRadius) return;
        launchMass = mass;
        launchRadius = radius;
        if (launch) {
            launch->mass = mass;
            launch->radius = radius;
        }
        ++revision;
    }

    void reset() {
        ++revision;
        undoHistory.clear();
        launch.reset();
        system.setBodies(initialBodies, initialAccuracyLimited);
        accuracyBaseline = std::make_shared<const std::vector<Planet>>(system.getBodies());
        ++conservationInterval;
        timing = SimulationTiming{
        };
        stepsSinceTrailSample = 0;
        speedQuarters = 4;
        paused = false;
        following = false;
        selectBody(std::nullopt);
        elapsedSeconds = 0;
        restartTrails();
    }

    void addAsteroid(double x, double y, double vx = 0, double vy = 0) {
        const AsteroidLaunch draft{x, y, vx, vy, launchRadius, launchMass};
        if (!validateLaunch(draft)) return;
        rememberUndo();
        ++revision;
        draft.addTo(system);
        fileStatus.clear();
        accuracyBaseline = std::make_shared<const std::vector<Planet>>(system.getBodies());
        ++conservationInterval;
        trails.emplace_back();
        trails.back().add(system.getBodies().back());
    }

    void beginLaunch(double x, double y) {
        const AsteroidLaunch draft{x, y, 0, 0, launchRadius, launchMass};
        if (!validateLaunch(draft)) {
            if (launch) cancelLaunch();
            return;
        }
        launch = draft;
        fileStatus.clear();
        ++revision;
    }

    void aimLaunch(double dx, double dy) {
        if (!launch) return;

        // Screen Y points down; world Y points up. Speed is independent of zoom.
        auto draft = *launch;
        draft.vx = dx * AsteroidLaunch::speedPerPixel;
        draft.vy = -dy * AsteroidLaunch::speedPerPixel;
        if (!validateLaunch(draft)) {
            cancelLaunch();
            return;
        }
        launch = draft;
        ++revision;
    }

    void cancelLaunch() {
        if (!launch) return;
        launch.reset();
        ++revision;
    }

    void finishLaunch() {
        if (!launch) return;
        // Recheck at commit as well as before forecasting a draft. Rejection
        // must not consume undo history or change trails/conservation state.
        if (!validateLaunch(*launch)) {
            cancelLaunch();
            return;
        }

        rememberUndo();
        launch->addTo(system);
        fileStatus.clear();
        accuracyBaseline = std::make_shared<const std::vector<Planet>>(system.getBodies());
        ++conservationInterval;
        trails.emplace_back();
        trails.back().add(system.getBodies().back());
        cancelLaunch();
    }

    bool editSelectedBody(double mass, double radius, double vx, double vy, std::string& error) {
        if (!selected || *selected >= system.getBodies().size()) {
            error = "Select a body before editing.";
            return false;
        }
        for (const auto& field : {std::pair<std::size_t, double>{5, mass}, {4, radius}, {2, vx}, {3, vy}}) {
            if (!InputLimits::valid(field.first, field.second)) {
                error = InputLimits::error(field.first);
                return false;
            }
        }
        error.clear();
        const auto& body = system.getBodies()[*selected];
        if (mass == body.getMass() && radius == body.getRadius() &&
            vx == body.getXVelocity() && vy == body.getYVelocity()) return true;
        Planet replacement(body.getX(), body.getY(), vx, vy, radius, mass,
            body.getColor(), body.isBlackHole(), body.storedName());
        rememberUndo();
        system.replaceBody(*selected, std::move(replacement));
        accuracyBaseline = std::make_shared<const std::vector<Planet>>(system.getBodies());
        ++conservationInterval;
        ++revision;
        launch.reset();
        paused = true;
        fileStatus = "Body updated (paused). Ctrl+Z: undo.";
        return true;
    }

    bool canUndo() const { return !undoHistory.empty(); }

    bool undo() {
        if (launch) {
            cancelLaunch();
            fileStatus = "Launch cancelled.";
            return true;
        }
        if (undoHistory.empty()) return false;
        auto previous = std::move(undoHistory.back());
        undoHistory.pop_back();
        const bool fine = system.usesFineSteps();
        const bool approximate = system.usesApproximateGravity();
        system = std::move(previous.system);
        system.setFineSteps(fine);
        system.setApproximateGravity(approximate);
        timing = previous.timing;
        stepsSinceTrailSample = previous.stepsSinceTrailSample;
        elapsedSeconds = previous.elapsedSeconds;
        selectBody(previous.selected);
        following = previous.following;
        paused = true;
        ++revision;
        accuracyBaseline = std::make_shared<const std::vector<Planet>>(system.getBodies());
        ++conservationInterval;
        restartTrails();
        fileStatus = "Undone: restored the state before the last launch/edit (paused).";
        return true;
    }

    Advance captureAdvance() const { return Advance(*this); }

    // Replay events in physics order: a merge must clear/remap its trails
    // between the samples before and after contact. No old history is copied.
    // Reject stale, foreign, moved-from, and already consumed work at the
    // mutation boundary, even if a caller forgets its own cancellation checks.
    bool acceptAdvance(Advance&& completed) {
        if (!completed.isCurrentFor(*this)) return false;
        const bool hasMerges = std::any_of(completed.trailUpdates.begin(), completed.trailUpdates.end(),
            [](const auto& update) { return update.isMerge; });
        std::vector<std::size_t> survivors;
        if (hasMerges) {
            survivors.reserve(trails.size());
            for (std::size_t i = 0; i < trails.size(); ++i) survivors.push_back(i);
        }
        for (const auto& update : completed.trailUpdates) {
            if (update.isMerge) {
                // Replay onto the UI's latest selection, not the selection at
                // capture time: a user may have picked another body mid-batch.
                remapSelectedBody(update.survivor, update.removed);
                trails[survivors[update.survivor]] = OrbitTrail{};
                survivors.erase(survivors.begin() + update.removed);
            } else {
                for (std::size_t i = 0; i < update.points.size(); ++i) {
                    trails[hasMerges ? survivors[i] : i].addPoint(update.points[i]);
                }
            }
        }
        // Replay against stable slots, then transfer each surviving buffer's
        // ownership at most once. Erasure preserves survivor order without
        // copying stored samples on the UI thread.
        if (hasMerges) {
            for (std::size_t i = 0; i < survivors.size(); ++i) {
                if (i != survivors[i]) trails[i] = std::move(trails[survivors[i]]);
            }
            trails.resize(survivors.size());
        }
        system = std::move(completed.system);
        timing = completed.timing;
        stepsSinceTrailSample = completed.stepsSinceTrailSample;
        revision = completed.revision;
        accuracyBaseline = completed.accuracyBaseline;
        conservationInterval = completed.conservationInterval;
        elapsedSeconds = completed.elapsedSeconds;
        completed.owner = nullptr;
        return true;
    }

    void advance(std::int64_t microseconds, const SimulationCancellation& cancellation = {}) {


        // Discard paused wall time to prevent a catch-up jump on resume.
        if (paused || launch) {
            return;
        }

        advancePhysics(*this, microseconds, cancellation,
            [this](std::size_t survivor, std::size_t removed) {
                remapSelectedBody(survivor, removed);
                applyTrailMerge(survivor, removed);
            },
            [this](const std::vector<Planet>& bodies) {
                for (std::size_t i = 0; i < bodies.size(); ++i) {
                    trails[i].add(bodies[i]);
                }
            });
    }
};
