#include "async_simulation.hpp"
#include <iostream>
#include <stdexcept>

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void finish(AsyncSimulation& worker, SimulationSession& session) {
    const auto deadline = Clock::now() + 3s;
    while (worker.busy() && Clock::now() < deadline) {
        worker.advance(session, 0);
        std::this_thread::sleep_for(1ms);
    }
    require(!worker.busy(), "Live physics did not finish or cancel promptly");
    require(session.fileStatus.find("Physics failed:") != 0, "Worker failed");
}

void equal(const SimulationSession& actual, const SimulationSession& expected) {
    require(actual.elapsedSeconds == expected.elapsedSeconds &&
        actual.stateRevision() == expected.stateRevision() && actual.selected == expected.selected,
        "Worker changed elapsed time, revisions or merge selection");
    const auto& a = actual.system.getBodies();
    const auto& b = expected.system.getBodies();
    require(a.size() == b.size() && actual.trails.size() == expected.trails.size(),
        "Worker lost bodies or trails");
    for (std::size_t i = 0; i < a.size(); ++i) {
        require(a[i].getX() == b[i].getX() && a[i].getY() == b[i].getY() &&
            a[i].getXVelocity() == b[i].getXVelocity() &&
            a[i].getYVelocity() == b[i].getYVelocity() && a[i].getMass() == b[i].getMass(),
            "Worker integration differs from synchronous integration");
        const auto& at = actual.trails[i];
        const auto& bt = expected.trails[i];
        require(at.count == bt.count && at.next == bt.next, "Trail timing changed");
        for (std::size_t j = 0; j < at.count; ++j)
            require(at.points[j].x == bt.points[j].x && at.points[j].y == bt.points[j].y,
                "Trail samples changed");
    }
    require(measureAccuracy(*actual.getAccuracyBaselineBodies()).energy ==
            measureAccuracy(*expected.getAccuracyBaselineBodies()).energy &&
        actual.system.getCollisionKineticLoss() == expected.system.getCollisionKineticLoss(),
        "Worker lost conservation diagnostics");
}

int main() {
    try {
        PlanetSystem orbit;
        orbit.setBodies({Planet(0, 0, 0, 0, 1, 1e25), Planet(1e10, 0, 0, 250, 1, 1e12)});
        for (int exponent = -2; exponent <= 2; ++exponent) {
            SimulationSession actual(orbit), reference(orbit);
            for (int i = 0; i < exponent; ++i) { actual.faster(); reference.faster(); }
            for (int i = 0; i > exponent; --i) { actual.slower(); reference.slower(); }
            AsyncSimulation worker;
            for (auto elapsed : {10000, 10000, 16667, 50000, 250000, 30000000}) {
                reference.advance(elapsed);
                worker.advance(actual, elapsed);
                finish(worker, actual);
                equal(actual, reference);
            }
        }

        // Preserve full, wrapped histories in place, including the partial
        // sample interval and ring wrap during a maximum-speed catch-up batch.
        PlanetSystem inertial;
        inertial.setBodies({Planet(7, 0, 2, 0, 1, 1)});
        SimulationSession history(inertial);
        for (std::size_t i = 0; i < OrbitTrail::capacity * 2 - 2; ++i) {
            history.trails[0].addPoint({-static_cast<double>(i), 123});
        }
        history.advance(50000); // Three steps toward the next trail sample.
        history.faster();
        history.faster();
        auto historyReference = history;
        auto* const historyStorage = history.trails.data();
        AsyncSimulation historyWorker;
        historyReference.advance(250000);
        historyWorker.advance(history, 250000);
        finish(historyWorker, history);
        equal(history, historyReference);
        require(history.trails.data() == historyStorage,
            "Worker replaced existing trail storage instead of appending samples");
        historyReference.advance(1); // No physics step or trail event is due.
        historyWorker.advance(history, 1);
        finish(historyWorker, history);
        equal(history, historyReference);
        require(history.trails.data() == historyStorage, "Empty batch replaced trail storage");

        // Both collisions occur between trail samples, with samples before,
        // between and after them. The spectator's history must remain intact
        // while the survivor is cleared twice and selection follows each merge.
        PlanetSystem staged;
        staged.setBodies({Planet(0, 0, 0, 0, 1, 1), Planet(8000, 0, -1, 0, 1, 1),
            Planet(24000, 0, -1, 0, 1, 1), Planet(1e12, 0, 0, 0, 1, 1)});
        SimulationSession stagedActual(staged);
        stagedActual.selected = 2;
        for (auto& trail : stagedActual.trails) {
            trail.addPoint({-12345, 6789});
            trail.addPoint({-54321, 9876});
        }
        stagedActual.faster();
        stagedActual.faster();
        auto stagedReference = stagedActual;
        stagedReference.advance(250000);
        historyWorker.advance(stagedActual, 250000);
        finish(historyWorker, stagedActual);
        equal(stagedActual, stagedReference);
        require(stagedActual.system.getBodies().size() == 2 && stagedActual.selected == 0 &&
            stagedActual.trails[0].count == 10 && stagedActual.trails[1].count == 18,
            "Staged merges did not preserve sample/event order and spectator history");

        // Compact many removals between two unaffected bodies. Different trail
        // contents catch an incorrect mapping or overwriting a later survivor.
        std::vector<Planet> denseBodies{Planet(-1e12, 0, 0, 0, 1, 1)};
        for (int i = 0; i < 64; ++i) denseBodies.emplace_back(0, 0, 0, 0, 1, 1);
        denseBodies.emplace_back(1e12, 0, 0, 0, 1, 1);
        PlanetSystem denseSystem;
        denseSystem.setBodies(std::move(denseBodies));
        SimulationSession dense(denseSystem);
        dense.selected = dense.trails.size() - 1;
        for (std::size_t i = 0; i < dense.trails.size(); ++i) {
            dense.trails[i].addPoint({static_cast<double>(i), -123});
        }
        auto denseReference = dense;
        denseReference.advance(100000);
        historyWorker.advance(dense, 100000);
        finish(historyWorker, dense);
        equal(dense, denseReference);
        require(dense.trails.size() == 3 && dense.selected == 2 &&
            dense.trails[0].points[1].x == 0 && dense.trails[2].points[1].x == 65,
            "Dense merge compaction lost unaffected trails or selection");

        PlanetSystem chain;
        chain.setBodies({Planet(0, 0, 0, 0, 1, 1), Planet(0, 0, 0, 0, 1, 1),
            Planet(1e12, 0, 0, 0, 1, 1)});
        SimulationSession merged(chain), reference(chain);
        merged.selected = reference.selected = 1;
        AsyncSimulation worker;
        worker.advance(merged, 100000);
        // Non-physics UI state must survive a result based on an earlier snapshot.
        merged.following = true;
        merged.showAccuracy = true;
        merged.showPerformance = true;
        merged.fileStatus = "Saved simulation.json";
        reference.advance(100000);
        finish(worker, merged);
        equal(merged, reference);
        require(merged.following && merged.showAccuracy && merged.showPerformance &&
            merged.fileStatus == "Saved simulation.json", "Worker overwrote UI preferences");

        PlanetSystem simple;
        simple.setBodies({Planet(7, 0, 2, 0, 1, 1)});
        SimulationSession paused(simple);
        worker.advance(paused, 10000);
        finish(worker, paused);
        paused.paused = true;
        worker.advance(paused, 30000000);
        paused.paused = false;
        worker.advance(paused, 10000);
        finish(worker, paused);
        require(paused.elapsedSeconds == 1800, "Pause lost partial tick or caught up paused time");

        PlanetSystem demanding;
        demanding.setBodies({Planet(0, 0, 0, 0, 0.001, 1), Planet(4, 0, 1, 0, 0.001, 1)});
        SimulationSession accuracy(demanding);
        worker.advance(accuracy, 20000);
        finish(worker, accuracy);
        require(accuracy.system.accuracyLimitReached(), "Live worker lost accuracy warning");
        const auto oldRevision = accuracy.stateRevision();
        accuracy.toggleFineSteps();
        require(accuracy.stateRevision() > oldRevision && accuracy.system.accuracyLimitReached(),
            "Precision toggle failed to invalidate old work or erased warning");
        accuracy.reset();
        require(accuracy.system.usesFineSteps() && !accuracy.system.accuracyLimitReached(),
            "Restart lost precision setting or retained warning");
        worker.advance(accuracy, 20000);
        finish(worker, accuracy);
        require(!accuracy.system.accuracyLimitReached(), "Fine live integration still exceeded criterion");
        accuracy.restore(demanding.getBodies(), 0, 4, 1e12, 1000);
        require(accuracy.system.usesFineSteps() && !accuracy.system.accuracyLimitReached(),
            "Load lost precision preference or retained warning");

        // A tight orbit forces many subdivisions; distant spectators make each
        // pair scan expensive. Polling, cancellation and teardown must stay fast.
        std::vector<Planet> bodies{Planet(-1e6, 0, 0, -4000, 1, 1e24),
            Planet(1e6, 0, 0, 4000, 1, 1e24)};
        for (int i = 0; i < 1024; ++i)
            bodies.emplace_back(1e15 + i * 1e10, 1e15, 0, 0, 1, 1);
        PlanetSystem heavy;
        heavy.setBodies(std::move(bodies));
        SimulationSession live(heavy);
        live.trails[0].addPoint({-123, 456});
        const auto cancelledTrail = live.trails[0];
        const auto start = Clock::now();
        worker.advance(live, 250000);
        for (int i = 0; i < 100; ++i) worker.advance(live, 0);
        require(Clock::now() - start < 500ms, "UI polling waited for live integration");
        std::this_thread::sleep_for(20ms);
        live.paused = true;
        worker.advance(live, 30000000);
        require(!worker.busy() && live.elapsedSeconds == 0 && live.system.getBodies().size() == 1026,
            "Pause committed a partial or obsolete integration");
        require(live.trails[0].count == cancelledTrail.count && live.trails[0].next == cancelledTrail.next &&
            live.trails[0].points[1].x == -123 && live.trails[0].points[1].y == 456,
            "Cancelled batch changed visible trail history");

        // Replacing a cancelled heavy scene must not wait for the old batch.
        live.restore(simple.getBodies(), 42, 4, 1e12, 1000);
        live.paused = false;
        worker.advance(live, 20000);
        finish(worker, live);
        require(live.elapsedSeconds == 1842 && live.system.getBodies()[0].getX() == 3607,
            "Old scene overwrote a loaded replacement");

        // Also reject completed-but-unconsumed results for reset, load, launch,
        // speed and selection changes, not just cancellation during integration.
        for (int action = 0; action < 6; ++action) {
            SimulationSession changed(simple);
            worker.advance(changed, 100000); // Includes a new trail sample.
            std::this_thread::sleep_for(10ms);
            if (action == 0) changed.reset();
            if (action == 1) changed.restore(simple.getBodies(), 99, 4, 1e12, 1000);
            if (action == 2) changed.beginLaunch(1e12, 0);
            if (action == 3) changed.faster();
            if (action == 4) changed.selected = 0;
            if (action == 5) changed.toggleFineSteps();
            const auto trailCount = changed.trails[0].count;
            const auto trailNext = changed.trails[0].next;
            worker.advance(changed, 0);
            require(!worker.busy() && changed.elapsedSeconds == (action == 1 ? 99 : 0),
                "Obsolete completed result survived a control change");
            require(changed.trails[0].count == trailCount && changed.trails[0].next == trailNext,
                "Obsolete completed result appended stale trail samples");
        }

        // Rapid replacements stay bounded; only the newest request may commit.
        for (int i = 0; i < 30; ++i) {
            worker.cancel();
            live.reset();
            worker.advance(live, 20000);
        }
        finish(worker, live);
        require(live.elapsedSeconds == 1800, "Replacements built up a stale backlog");

        SimulationSession closingSession(heavy);
        const auto closingStart = Clock::now();
        {
            AsyncSimulation closing;
            closing.advance(closingSession, 250000);
            std::this_thread::sleep_for(20ms);
        }
        require(Clock::now() - closingStart < 1s, "Shutdown waited for an entire physics batch");

        std::atomic<bool> cancelled{true};
        bool interrupted = false;
        try { measureAccuracy(heavy.getBodies(), {&cancelled}); }
        catch (const SimulationCancelled&) { interrupted = true; }
        require(interrupted, "Conservation calculation ignored cancellation");
        std::cout << "Live worker equivalence, controls, cancellation, UI polling and shutdown passed.\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
