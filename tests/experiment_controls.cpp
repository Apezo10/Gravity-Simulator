#include "async_simulation.hpp"
#include "body_edit.hpp"
#include <iostream>
#include <stdexcept>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
void finish(AsyncSimulation& worker, SimulationSession& session) {
    const auto deadline = Clock::now() + 3s;
    while (worker.busy() && Clock::now() < deadline) {
        worker.advance(session, 0);
        std::this_thread::sleep_for(1ms);
    }
    require(!worker.busy() && session.fileStatus.find("Physics failed:") != 0,
            "Step failed or did not finish");
}
PlanetSystem simpleSystem() {
    PlanetSystem system;
    system.setBodies({Planet(7, 8, 2, -3, 1000, 1e12, BodyColor(12, 34, 56), true, "Original")});
    return system;
}

void checkEditor() {
    const auto initial = simpleSystem();
    SimulationSession session(initial);
    session.selectBody(0);
    session.preferences.following = true;
    session.advance(20000);
    const Planet before = session.getSystem().getBodies()[0];
    const auto time = session.elapsedTime();
    const auto revision = session.stateRevision();
    BodyEdit unchanged(before);
    require(unchanged.apply(session) && session.stateRevision() == revision && !session.canUndo(),
            "Unchanged draft rounded values or created a spurious undo action");
    for (const auto* invalid : {"", "nan", "inf", "1e100", "0", "-1", "123junk"}) {
        BodyEdit draft(before);
        draft.fields[0] = invalid;
        require(!draft.apply(session) && !draft.error.empty() &&
                    session.stateRevision() == revision && !session.canUndo(),
                "Invalid body edit changed the scene or undo history");
    }
    for (const auto& field :
         {std::pair<std::size_t, const char*>{1, "1e-4"}, {2, "1e9"}, {3, "-1e9"}}) {
        BodyEdit draft(before);
        draft.fields[field.first] = field.second;
        require(!draft.apply(session) && draft.activeField == field.first,
                "Invalid radius/velocity was accepted or focused the wrong field");
    }
    BodyEdit draft(before);
    draft.select(0);
    draft.type('2');
    draft.type('e');
    draft.type('1');
    draft.type('2');
    draft.select(1);
    draft.type(8); // Replace-all backspace.
    for (const auto character : std::string("2500"))
        draft.type(character);
    draft.fields[2] = "123.45678901234567";
    draft.fields[3] = "-42";
    require(draft.apply(session), "Valid body edit failed");
    const auto& edited = session.getSystem().getBodies()[0];
    require(edited.getMass() == 2e12 && edited.getRadius() == 2500 &&
                edited.getXVelocity() == 123.45678901234567 && edited.getYVelocity() == -42,
            "Body editor did not apply all four values");
    require(edited.getX() == before.getX() && edited.getY() == before.getY() &&
                edited.storedName() == before.storedName() && edited.isBlackHole() &&
                edited.getColor().r == 12 && edited.getColor().g == 34 && edited.getColor().b == 56,
            "Body edit changed position or appearance metadata");
    require(session.isPaused() && session.elapsedTime() == time && session.preferences.following &&
                session.canUndo() &&
                measureAccuracy(*session.getAccuracyBaselineBodies()).energy ==
                    measureAccuracy(session.getSystem().getBodies()).energy,
            "Edit lost time, pause state, selection or the matching conservation baseline");
    require(session.undo() && session.isPaused() && session.elapsedTime() == time &&
                session.selectedBody() == 0 &&
                session.getSystem().getBodies()[0].getMass() == before.getMass() &&
                session.getSystem().getBodies()[0].getXVelocity() == before.getXVelocity() &&
                session.getTrails()[0].count == 1,
            "Undo did not restore the pre-edit experiment");
    session.addAsteroid(1e12, 0);
    session.toggleFineSteps();
    session.faster();
    session.preferences.showHelp = true;
    require(session.undo() && session.getSystem().usesFineSteps() && session.speed() == 2 &&
                session.preferences.showHelp,
            "Undo changed playback or help preferences");
    session.selectBody(99);
    BodyEdit stale(before);
    require(!stale.apply(session), "Editor accepted an invalid selection");
    BodyEdit precise(Planet(0, 0, 1.2345678901234567, -8.765432109876543, 123.45678901234567,
                            1.2345678901234567e25));
    session.selectBody(0);
    require(precise.apply(session) &&
                session.getSystem().getBodies()[0].getXVelocity() == 1.2345678901234567,
            "Editor draft did not preserve full double precision");

    // A body replacement must invalidate accelerations cached before the edit.
    PlanetSystem cached;
    cached.setBodies({Planet(0, 0, 0, 0, 1, 1e20), Planet(1e10, 0, 0, 100, 1, 1e20)});
    cached.update(1);
    auto replacement = cached.getBodies()[0];
    replacement = Planet(replacement.getX(), replacement.getY(), 50, -20, 1, 2e20);
    cached.replaceBody(0, replacement);
    auto reference = cached;
    reference.setBodies(reference.getBodies());
    cached.update(1);
    reference.update(1);
    require(cached.getBodies()[1].getXVelocity() == reference.getBodies()[1].getXVelocity() &&
                cached.getBodies()[0].getX() == reference.getBodies()[0].getX(),
            "Edit reused stale gravitational accelerations");
}

void checkUndo() {
    const auto initial = simpleSystem();
    SimulationSession session(initial);
    session.selectBody(0);
    session.preferences.following = true;
    session.advance(40000);
    const auto time = session.elapsedTime();
    const auto x = session.getSystem().getBodies()[0].getX();
    session.beginLaunch(1e12, 0);
    session.finishLaunch();
    session.selectBody(1);
    std::string error;
    require(session.editSelectedBody(5e12, 2000, 100, 0, error), "Edit after launch failed");
    require(session.undo() && session.getSystem().getBodies().size() == 2 &&
                session.getSystem().getBodies()[1].getMass() == 1e12,
            "Undo edit lost the earlier launch");
    require(session.undo() && session.getSystem().getBodies().size() == 1 &&
                session.elapsedTime() == time && session.getSystem().getBodies()[0].getX() == x &&
                session.selectedBody() == 0 && session.preferences.following,
            "Undo launch did not rewind the complete pre-action state");
    require(!session.undo(), "Empty history changed the scene");
    session.addAsteroid(1e12, 0);
    session.beginLaunch(2e12, 0);
    require(session.undo() && !session.pendingLaunch() &&
                session.getSystem().getBodies().size() == 2 && session.canUndo(),
            "Undo of an aiming draft consumed a committed action");
    session.reset();
    require(!session.canUndo(), "Reset retained undo history from another experiment");
    for (int i = 0; i < 9; ++i)
        session.addAsteroid(1e12 + i * 1e10, 0);
    for (int i = 0; i < 8; ++i)
        require(session.undo(), "Bounded undo history lost a recent action");
    require(session.getSystem().getBodies().size() == 2 && !session.canUndo(),
            "Undo exceeded its eight-action limit");
    session.addAsteroid(2e12, 0);
    session.restore(initial.getBodies(), 123, 4, 1e12, 1000);
    require(!session.canUndo() && !session.undo(), "Load retained an obsolete undo action");

    PlanetSystem overlap;
    overlap.setBodies({Planet(0, 0, 0, 0, 1, 1)});
    SimulationSession merging(overlap);
    merging.addAsteroid(0, 0);
    AsyncSimulation worker;
    worker.advance(merging, 20000);
    finish(worker, merging);
    require(merging.getSystem().getBodies().size() == 1, "Undo collision fixture did not merge");
    require(merging.undo() && merging.getSystem().getBodies().size() == 1 &&
                merging.getSystem().getBodies()[0].getMass() == 1 && merging.elapsedTime() == 0,
            "Undo could not restore a launch after its body had merged");
}

void checkSteps() {
    const auto initial = simpleSystem();
    AsyncSimulation worker;
    for (int speed : {-2, 0, 2}) {
        SimulationSession session(initial);
        for (int i = 0; i < speed; ++i)
            session.faster();
        for (int i = 0; i > speed; --i)
            session.slower();
        session.setPaused(true);
        const auto playbackSpeed = session.speed();
        for (int i = 1; i <= 4; ++i) {
            require(worker.stepOnce(session) && !worker.stepOnce(session),
                    "Step was rejected or queued twice");
            finish(worker, session);
            require(session.isPaused() && session.speed() == playbackSpeed &&
                        session.elapsedTime() == i * 1800 &&
                        session.getSystem().getBodies()[0].getX() == 7 + i * 3600,
                    "Manual step changed playback speed, pause state or simulated duration");
        }
        require(session.getTrails()[0].count == 2,
                "Manual steps changed the four-step trail sampling schedule");
        session.beginLaunch(1e12, 0);
        require(!worker.stepOnce(session), "Manual step ran during aiming");
        session.cancelLaunch();
        session.setPaused(false);
        require(!worker.stepOnce(session), "Manual step ran during playback");
    }
    SimulationSession fractional(initial);
    fractional.advance(10000); // 0.6 of a playback tick.
    fractional.setPaused(true);
    require(worker.stepOnce(fractional), "Fractional-tick step was rejected");
    finish(worker, fractional);
    fractional.setPaused(false);
    worker.advance(fractional, 6000);
    finish(worker, fractional);
    require(fractional.elapsedTime() == 1800, "Step consumed or rounded a partial playback tick");
    worker.advance(fractional, 1000);
    finish(worker, fractional);
    require(fractional.elapsedTime() == 3600, "Step discarded the original partial playback tick");

    for (int action = 0; action < 6; ++action) {
        SimulationSession changed(initial);
        changed.addAsteroid(1e12, 0);
        changed.selectBody(0);
        changed.setPaused(true);
        require(worker.stepOnce(changed), "Stale-result step was rejected");
        if (action == 0)
            changed.reset();
        if (action == 1)
            changed.restore(initial.getBodies(), 99, 4, 1e12, 1000);
        if (action == 2)
            changed.beginLaunch(2e12, 0);
        if (action == 3) {
            std::string error;
            require(changed.editSelectedBody(2e12, 1000, 2, -3, error), "Edit failed");
        }
        if (action == 4)
            changed.undo();
        if (action == 5)
            changed.setPaused(false);
        const auto revision = changed.stateRevision();
        const auto time = changed.elapsedTime();
        worker.advance(changed, 0);
        require(!worker.busy() && changed.elapsedTime() == time &&
                    changed.stateRevision() == revision,
                "Obsolete manual step overwrote a control change");
    }

    // A costly single step uses the same cancellable worker as playback.
    std::vector<Planet> heavyBodies{Planet(-1e6, 0, 0, -4000, 1, 1e24),
                                    Planet(1e6, 0, 0, 4000, 1, 1e24)};
    for (int i = 0; i < 1024; ++i)
        heavyBodies.emplace_back(1e15 + i * 1e10, 1e15, 0, 0, 1, 1);
    PlanetSystem heavy;
    heavy.setBodies(std::move(heavyBodies));
    SimulationSession pausedHeavy(heavy);
    pausedHeavy.setPaused(true);
    const auto start = Clock::now();
    require(worker.stepOnce(pausedHeavy), "Heavy step request was rejected");
    for (int i = 0; i < 100; ++i)
        worker.advance(pausedHeavy, 0);
    require(worker.busy() && Clock::now() - start < 500ms && pausedHeavy.elapsedTime() == 0,
            "Manual stepping integrated on the UI thread or committed partial work");
    worker.cancel();
    require(!worker.busy() && pausedHeavy.elapsedTime() == 0 &&
                pausedHeavy.getTrails()[0].count == 1,
            "Cancelling a manual step changed the visible experiment");
}

int main() {
    try {
        checkEditor();
        checkUndo();
        checkSteps();
        std::cout << "Body editing, validation, undo, fixed stepping and stale-result rejection "
                     "passed.\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
