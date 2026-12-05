#include "async_accuracy.hpp"
#include <iostream>
#include <stdexcept>

using namespace std::chrono_literals;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void finish(AsyncAccuracy& worker, const SimulationSession& session) {
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (!worker.result() && std::chrono::steady_clock::now() < deadline) {
        worker.update(session);
        std::this_thread::sleep_for(1ms);
    }
    require(worker.result().has_value(), "Accuracy worker did not finish promptly");
}
int main() {
    try {
        PlanetSystem system;
        system.setBodies({Planet(0, 0, 0, 0, 1, 1e25),
            Planet(1e10, 0, 0, 250, 1, 1e12)});
        SimulationSession session(system);
        session.showAccuracy = true;
        AsyncAccuracy worker;
        worker.update(session);
        const auto expected = measureAccuracy(system.getBodies());
        const auto revision = session.stateRevision();
        session.elapsedSeconds = 42;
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

        // Bypass baseline measurement to create a deliberately expensive HUD
        // request. Replacing/hiding it must cancel the pair scan promptly.
        std::vector<Planet> many;
        for (int i = 0; i < 10000; ++i) many.emplace_back(i * 1e6, 0, 0, 0, 1, 1);
        session.reset();
        session.system.setBodies(std::move(many));
        worker.update(session);
        session.showAccuracy = false;
        worker.update(session);
        require(!worker.result(), "Hidden HUD retained results");
        session.reset();
        session.showAccuracy = true;
        finish(worker, session);
        require(worker.result()->accuracy.energy == expected.energy,
            "Cancelled large-scene result replaced current sample");

        PlanetSystem overlap;
        overlap.setBodies({Planet(0, 0, 0, 0, 2, 1), Planet(1, 0, 0, 0, 2, 1)});
        SimulationSession merging(overlap);
        const auto before = merging.accuracyInterval();
        merging.advance(20000);
        require(merging.accuracyInterval() != before, "Merge failed to invalidate accuracy");
        session.acceptAdvance(std::move(merging));
        require(session.accuracyInterval() != before, "Worker commit lost conservation interval");
        std::cout << "Asynchronous accuracy checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
