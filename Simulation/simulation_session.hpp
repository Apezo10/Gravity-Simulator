#pragma once
#include "accuracy_stats.hpp"
#include "input_limits.hpp"
#include "orbit_trail.hpp"
#include "planet_system.hpp"
#include "session_preferences.hpp"
#include "simulation_timing.hpp"
#include <deque>
#include <memory>
#include <optional>
#include <utility>

struct AsteroidLaunch {
    static constexpr double speedPerPixel = 300.0;
    double x, y;
    double vx = 0, vy = 0;
    double radius = 1000.0, mass = 1.0e12;

    std::optional<std::size_t> invalidField() const {
        const double values[] = {x, y, vx, vy, radius, mass};
        for (std::size_t field = 0; field < 6; ++field) {
            if (!InputLimits::valid(field, values[field]))
                return field;
        }
        return std::nullopt;
    }

    bool addTo(PlanetSystem& system) const {
        if (invalidField() || system.getBodies().size() >= InputLimits::maxBodies)
            return false;
        system.addAsteroid(x, y, vx, vy, radius, mass);
        return true;
    }
};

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

    bool validateLaunch(const AsteroidLaunch& draft);

    void rememberUndo();

    void restartTrails();

    void applyTrailMerge(std::size_t survivorIndex, std::size_t removedIndex);

    static void remapSelection(std::optional<std::size_t>& selected, std::size_t survivorIndex,
                               std::size_t removedIndex);

    void remapSelectedBody(std::size_t survivorIndex, std::size_t removedIndex);

    template <typename State, typename Merge, typename Sample>
    static void stepPhysics(State& state, const SimulationCancellation& cancellation, Merge merged,
                            Sample sampled) {
        cancellation.check();
        ++state.revision;
        const auto merges = state.system.update(PHYSICS_STEP_SECONDS, cancellation);
        for (const auto& [survivorIndex, removedIndex] : merges) {
            merged(survivorIndex, removedIndex);
        }
        if (!merges.empty()) {
            state.accuracyBaseline =
                std::make_shared<const std::vector<Planet>>(state.system.getBodies());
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
                               const SimulationCancellation& cancellation, Merge merged,
                               Sample sampled) {
        state.timing.advance(
            microseconds, [&](double) { stepPhysics(state, cancellation, merged, sampled); },
            state.speedQuarters);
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
              accuracyBaseline(source.accuracyBaseline),
              conservationInterval(source.conservationInterval),
              speedQuarters(source.speedQuarters), elapsedSeconds(source.elapsedSeconds) {}

      public:
        Advance(const Advance&) = delete;
        Advance& operator=(const Advance&) = delete;
        Advance& operator=(Advance&&) = delete;
        Advance(Advance&& other) noexcept
            : owner(std::exchange(other.owner, nullptr)), sourceRevision(other.sourceRevision),
              sourceTiming(other.sourceTiming), system(std::move(other.system)),
              timing(other.timing), stepsSinceTrailSample(other.stepsSinceTrailSample),
              revision(other.revision), accuracyBaseline(std::move(other.accuracyBaseline)),
              conservationInterval(other.conservationInterval), speedQuarters(other.speedQuarters),
              elapsedSeconds(other.elapsedSeconds), trailUpdates(std::move(other.trailUpdates)) {}

        bool isCurrentFor(const SimulationSession& session) const {
            // Fractional ticks can change without moving bodies. Check timing
            // directly so those changes don't invalidate render geometry caches.
            return owner == &session && sourceRevision == session.revision &&
                   sourceTiming == session.timing;
        }

        void stepOnce(const SimulationCancellation& cancellation = {}) {
            stepPhysics(
                *this, cancellation,
                [this](std::size_t survivor, std::size_t removed) {
                    trailUpdates.push_back({true, survivor, removed, {}});
                },
                [this](const std::vector<Planet>& bodies) {
                    TrailUpdate update;
                    update.points.reserve(bodies.size());
                    for (const auto& body : bodies)
                        update.points.push_back({body.getX(), body.getY()});
                    trailUpdates.push_back(std::move(update));
                });
        }

        void advance(std::int64_t microseconds, const SimulationCancellation& cancellation = {}) {
            advancePhysics(
                *this, microseconds, cancellation,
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
    SessionPreferences preferences;
    std::string fileStatus;

    const PlanetSystem& getSystem() const { return system; }
    const std::vector<OrbitTrail>& getTrails() const { return trails; }
    std::optional<std::size_t> selectedBody() const { return selected; }
    double elapsedTime() const { return elapsedSeconds; }
    bool isPaused() const { return paused; }
    const std::optional<AsteroidLaunch>& pendingLaunch() const { return launch; }

    bool wantsPreview() const;

    void setPaused(bool enabled);

    // Invalid picks clear selection; callers cannot retain an out-of-range index.
    void selectBody(std::optional<std::size_t> index);

    // Loaded bodies become the reset point; rebuild transient state and caches.
    void restore(const std::vector<Planet>& bodies, double elapsed, int quarters, double mass,
                 double radius, bool accuracyLimited = false);

    explicit SimulationSession(const PlanetSystem& initial)
        : initialBodies(initial.getBodies()),
          initialAccuracyLimited(initial.accuracyLimitReached()) {
        system.setApproximateGravity(initial.usesApproximateGravity());
        reset();
    }

    SimulationSession(const SimulationSession&) = default;
    // Replacing a live session must go through restore(), which invalidates work.
    SimulationSession& operator=(const SimulationSession&) = delete;

    double speed() const { return speedQuarters / 4.0; }
    std::uint64_t accuracyInterval() const { return conservationInterval; }
    const std::shared_ptr<const std::vector<Planet>>& getAccuracyBaselineBodies() const {
        return accuracyBaseline;
    }

    std::uint64_t stateRevision() const { return revision; }

    // Selection changes affect inspection and highlighting, never integration.
    std::uint64_t selectionRevision() const { return selectionRevisionValue; }

    void toggleFineSteps();

    void toggleGravitySolver();

    void faster();

    void slower();

    double asteroidMass() const { return launchMass; }
    double asteroidRadius() const { return launchRadius; }

    // Bounded controls cover small projectiles through star-mass experiments.
    // Reject nonfinite inputs before clamping to keep invalid physics out.
    void setLaunchProperties(double mass, double radius);

    void reset();

    void addAsteroid(double x, double y, double vx = 0, double vy = 0);

    void beginLaunch(double x, double y);

    void aimLaunch(double dx, double dy);

    void cancelLaunch();

    void finishLaunch();

    bool editSelectedBody(double mass, double radius, double vx, double vy, std::string& error);

    bool canUndo() const { return !undoHistory.empty(); }

    bool undo();

    Advance captureAdvance() const { return Advance(*this); }

    // Replay events in physics order: a merge must clear/remap its trails
    // between the samples before and after contact. No old history is copied.
    // Reject stale, foreign, moved-from, and already consumed work at the
    // mutation boundary, even if a caller forgets its own cancellation checks.
    bool acceptAdvance(Advance&& completed);

    void advance(std::int64_t microseconds, const SimulationCancellation& cancellation = {});
};
