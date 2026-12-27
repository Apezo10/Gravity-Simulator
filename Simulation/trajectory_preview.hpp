#pragma once

#include "planet_system.hpp"
#include "simulation_timing.hpp"
#include <chrono>
#include <optional>
#include <stdexcept>
#include <vector>

struct PredictedPoint {
    double x, y;
};

class TrajectoryPreview {
    PlanetSystem forecast;
    int completedSteps = 0;
    bool complete = true;
    int targetSteps = 0;
    std::optional<std::size_t> trackedBody;
    // Original path indices are stable identities throughout this forecast.
    // A merged body carries all of its progenitors' paths forward.
    struct OwnerChain {
        std::size_t first, last;
    };
    std::vector<OwnerChain> pathOwners;
    std::vector<std::size_t> nextOwner;

    static constexpr int sampleEvery = 12;

  public:
    static constexpr int days = 90;
    static constexpr int steps = days * 86400 / PHYSICS_STEP_SECONDS;

    std::vector<std::vector<PredictedPoint>> paths;

    void begin(const PlanetSystem& system, const SimulationCancellation& cancellation = {},
               int horizonDays = days, std::optional<std::size_t> tracked = std::nullopt) {
        cancellation.check();
        if (horizonDays < 1 || horizonDays > days)
            throw std::invalid_argument("Forecast horizon must be between 1 and 90 days.");
        if (tracked && *tracked >= system.getBodies().size())
            throw std::invalid_argument("Forecast body is outside the scene.");
        targetSteps = horizonDays * 86400 / PHYSICS_STEP_SECONDS;
        trackedBody = tracked;
        // Forecast a copy so positions, velocities, and collisions stay untouched.
        forecast = system;
        completedSteps = 0;
        complete = system.getBodies().empty();

        // Keep each path's storage between forecasts instead of reallocating it.
        paths.resize(system.getBodies().size());
        // Flat linked chains reuse storage on aiming refreshes and concatenate
        // in constant time on merges. paths.size() is the end sentinel.
        pathOwners.resize(paths.size());
        nextOwner.resize(paths.size());
        for (std::size_t i = 0; i < paths.size(); ++i) {
            cancellation.checkEvery(i);
            pathOwners[i] = {i, i};
            nextOwner[i] = paths.size();
        }

        for (std::size_t i = 0; i < paths.size(); ++i) {
            cancellation.check();
            auto& path = paths[i];
            path.clear();
            if (!trackedBody || *trackedBody == i)
                path.reserve(targetSteps / sampleEvery);
        }
    }

    bool isComplete() const { return complete; }

    bool accuracyLimitReached() const { return forecast.accuracyLimitReached(); }
    double completionFraction() const {
        return targetSteps > 0 ? static_cast<double>(completedSteps) / targetSteps : 1.0;
    }
    std::size_t sampleCount() const { return completedSteps / sampleEvery; }

    bool hasSamples() const {
        for (const auto& path : paths)
            if (!path.empty())
                return true;
        return false;
    }

    void advance(std::chrono::microseconds budget = std::chrono::milliseconds(2),
                 int maxSteps = steps, const SimulationCancellation& cancellation = {}) {
        const auto deadline = std::chrono::steady_clock::now() + budget;

        // Yield between physics steps so input and rendering can continue.
        // One individual physics step can still exceed the time budget.
        for (int i = 0; i < maxSteps && !complete; ++i) {
            if (std::chrono::steady_clock::now() >= deadline) {
                break;
            }

            // Replay merge events in order: each event uses the indices at
            // that point in the update, including multiple chained merges.
            for (const auto& [survivor, removed] :
                 forecast.update(PHYSICS_STEP_SECONDS, cancellation)) {
                auto& owners = pathOwners[survivor];
                nextOwner[owners.last] = pathOwners[removed].first;
                owners.last = pathOwners[removed].last;
                pathOwners.erase(pathOwners.begin() + removed);
            }

            ++completedSteps;
            complete = completedSteps == targetSteps;

            if (completedSteps % sampleEvery != 0) {
                continue;
            }

            const auto& bodies = forecast.getBodies();

            for (std::size_t i = 0; i < bodies.size(); ++i) {
                for (std::size_t owner = pathOwners[i].first; owner != paths.size();
                     owner = nextOwner[owner]) {
                    if (!trackedBody || owner == *trackedBody)
                        paths[owner].push_back({bodies[i].getX(), bodies[i].getY()});
                }
            }
        }
    }
};
