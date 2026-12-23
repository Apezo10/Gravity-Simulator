#pragma once
#include "planet.hpp"
#include "collision_candidates.hpp"
#include <cstddef>
#include <utility>
#include <vector>

inline constexpr double G = 6.67430e-11;
inline constexpr double BARNES_HUT_THETA = 0.3;

class PlanetSystem {
    std::vector<Planet> planets;
    CollisionCandidates collisionCandidates;
    int asteroidCount = 0;
    bool accelerationsReady = false;
    double collisionKineticLoss = 0;
    bool fineSteps = false;
    bool accuracyLimited = false;
    bool approximateGravity = false;

    void mergePair(std::size_t first, std::size_t second,
        std::vector<std::pair<std::size_t, std::size_t>>& merges);
    void mergeOverlaps(std::vector<std::pair<std::size_t, std::size_t>>& merges,
        const SimulationCancellation& cancellation);
    void advancePositions(double dt,
        std::vector<std::pair<std::size_t, std::size_t>>& merges,
        const SimulationCancellation& cancellation);
    void calculateAccelerations(const SimulationCancellation& cancellation);
    double encounterStepLimit(double cap, const SimulationCancellation& cancellation) const;
    void updateStep(double dt, std::vector<std::pair<std::size_t, std::size_t>>& merges,
        const SimulationCancellation& cancellation);

public:
    void replaceBody(std::size_t index, Planet body) {
        planets.at(index) = std::move(body);
        accelerationsReady = false;
    }
    void addAsteroid(double x, double y, double vx = 0, double vy = 0,
        double radius = 1000.0, double mass = 1.0e12);
    void setBodies(std::vector<Planet> bodies, bool initialAccuracyLimited = false) {
        planets = std::move(bodies);
        asteroidCount = 0;
        collisionKineticLoss = 0;
        accuracyLimited = initialAccuracyLimited;
        accelerationsReady = false;
    }

    std::vector<std::pair<std::size_t, std::size_t>> update(double dt,
        const SimulationCancellation& cancellation = {});
    const std::vector<Planet>& getBodies() const {
        return planets;
    }
    double getCollisionKineticLoss() const { return collisionKineticLoss; }
    bool usesFineSteps() const { return fineSteps; }
    void setFineSteps(bool enabled) { fineSteps = enabled; }
    bool usesApproximateGravity() const { return approximateGravity; }
    void setApproximateGravity(bool enabled) {
        if (approximateGravity == enabled) return;
        approximateGravity = enabled;
        accelerationsReady = false;
    }
    // Sticky for this experiment: later safe steps cannot undo earlier error.
    bool accuracyLimitReached() const { return accuracyLimited; }
};
