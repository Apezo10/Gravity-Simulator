#include "async_accuracy.hpp"
#include "session_test_access.hpp"
#include <iostream>
#include <stdexcept>

using namespace std::chrono_literals;
void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
void finish(AsyncAccuracy& worker, const SimulationSession& session) {
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (!worker.result() && std::chrono::steady_clock::now() < deadline) {
        worker.update(session);
        std::this_thread::sleep_for(1ms);
    }
    require(worker.result().has_value(), "Accuracy worker did not finish promptly");
}

void checkDeferredBaseline(SimulationSession& session) {
    // Leave the HUD hidden while physics moves away from the interval's start.
    // Enabling it later must measure the saved bodies, not the current scene.
    session.preferences.showAccuracy = false;
    session.setPaused(false);
    const auto frozen = session.getAccuracyBaselineBodies();
    const auto expected = measureAccuracy(*frozen);
    const auto initialX = frozen->front().getX();
    session.advance(40000);
    require(session.getAccuracyBaselineBodies() == frozen && frozen->front().getX() == initialX,
            "Physics changed the frozen baseline snapshot");
    require(session.getSystem().getBodies().front().getX() != initialX,
            "Deferred baseline check did not advance the scene");
    session.preferences.showAccuracy = true;
    AsyncAccuracy worker;
    finish(worker, session);
    const auto& actual = worker.result()->baseline;
    require(actual.energy == expected.energy && actual.energyScale == expected.energyScale &&
                actual.momentumX == expected.momentumX && actual.momentumY == expected.momentumY &&
                actual.momentumScale == expected.momentumScale &&
                actual.energyDefined == expected.energyDefined &&
                actual.momentumDefined == expected.momentumDefined,
            "Deferred baseline differs from the original interval state");

    // Refresh within the same interval exercises the worker's baseline cache.
    const auto sampledRevision = worker.result()->revision;
    session.advance(40000);
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (worker.result()->revision == sampledRevision &&
           std::chrono::steady_clock::now() < deadline) {
        worker.update(session);
        std::this_thread::sleep_for(1ms);
    }
    require(worker.result()->revision != sampledRevision &&
                worker.result()->baseline.energy == expected.energy,
            "Accuracy refresh replaced the interval baseline with a later sample");
}

int main() {
    try {
        PlanetSystem system;
        system.setBodies({Planet(0, 0, 0, 0, 1, 1e25), Planet(1e10, 0, 0, 250, 1, 1e12)});
        SimulationSession session(system);
        session.preferences.showAccuracy = true;
        AsyncAccuracy worker;
        worker.update(session);
        const auto expected = measureAccuracy(system.getBodies());
        const auto revision = session.stateRevision();
        SimulationSessionTestAccess::elapsed(session) = 42;
        finish(worker, session);
        require(worker.result()->accuracy.energy == expected.energy &&
                    worker.result()->accuracy.momentumY == expected.momentumY,
                "Asynchronous accuracy differs from direct calculation");
        require(worker.result()->revision == revision && worker.result()->elapsedSeconds == 0,
                "Result metadata came from a different snapshot");
        require(worker.result()->baseline.energy == expected.energy,
                "Result lost its matching baseline");

        const auto interval = session.accuracyInterval();
        session.reset();
        require(session.accuracyInterval() != interval, "Reset retained old interval");
        worker.update(session);
        require(!worker.result(), "Reset displayed stale accuracy");
        finish(worker, session);
        session.addAsteroid(1e12, 0);
        worker.update(session);
        require(!worker.result(), "Launch displayed stale accuracy");
        finish(worker, session);
        session.restore(system.getBodies(), 123, 4, 1e12, 1000);
        worker.update(session);
        require(!worker.result(), "Load displayed stale accuracy");
        finish(worker, session);
        require(worker.result()->elapsedSeconds == 123, "Load sample has wrong time");

        SimulationSession deferred(system);
        checkDeferredBaseline(deferred); // Initial setup/reset.
        deferred.addAsteroid(1e12, 0, 100, 0);
        checkDeferredBaseline(deferred);
        deferred.beginLaunch(-1e12, 0);
        deferred.aimLaunch(20, 10);
        deferred.finishLaunch();
        checkDeferredBaseline(deferred);
        deferred.restore(system.getBodies(), 123, 4, 1e12, 1000);
        checkDeferredBaseline(deferred);

        // Create a deliberately expensive current-state scan. Replacing/hiding
        // the HUD must cancel it promptly.
        std::vector<Planet> many;
        for (int i = 0; i < 10000; ++i)
            many.emplace_back(i * 1e6, 0, 0, 0, 1, 1);
        session.reset();
        SimulationSessionTestAccess::system(session).setBodies(std::move(many));
        worker.update(session);
        session.preferences.showAccuracy = false;
        worker.update(session);
        require(!worker.result(), "Hidden HUD retained results");
        session.reset();
        session.preferences.showAccuracy = true;
        finish(worker, session);
        require(worker.result()->accuracy.energy == expected.energy,
                "Cancelled large-scene result replaced current sample");

        // Cancel during a large baseline scan as well as a large current-state
        // scan. A replacement interval must never reuse that obsolete baseline.
        std::vector<Planet> baselineBodies;
        for (int i = 0; i < 10000; ++i)
            baselineBodies.emplace_back(i * 1e6, 0, 0, 0, 1, 1);
        session.restore(baselineBodies, 0, 4, 1e12, 1000);
        SimulationSessionTestAccess::system(session).setBodies(
            system.getBodies()); // Keep only the baseline scan expensive.
        worker.update(session);
        session.restore(system.getBodies(), 456, 4, 1e12, 1000);
        worker.update(session);
        require(!worker.result(), "Replaced baseline retained an obsolete sample");
        finish(worker, session);
        require(worker.result()->baseline.energy == expected.energy &&
                    worker.result()->elapsedSeconds == 456,
                "Cancelled baseline scan contaminated the replacement interval");

        PlanetSystem overlap;
        overlap.setBodies({Planet(0, 0, 0, 0, 2, 1), Planet(1, 0, 0, 0, 2, 1)});
        SimulationSession merging(overlap);
        const auto before = merging.accuracyInterval();
        auto completed = merging.captureAdvance();
        completed.advance(20000);
        merging.acceptAdvance(std::move(completed));
        require(merging.accuracyInterval() != before, "Merge failed to invalidate accuracy");
        const auto mergedBaseline = merging.getAccuracyBaselineBodies();
        const auto mergedEnergy = measureAccuracy(*mergedBaseline).energy;
        require(mergedBaseline->size() == 1, "Worker commit lost the frozen merge baseline");
        merging.preferences.showAccuracy = true;
        worker.cancel();
        finish(worker, merging);
        require(worker.result()->baseline.energy == mergedEnergy,
                "Merge baseline was not measured from the committed snapshot");
        std::cout << "Asynchronous accuracy checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
