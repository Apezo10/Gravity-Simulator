#include "simulation_session.hpp"
#include <functional>
#include <iostream>
#include <stdexcept>
#include <type_traits>

static_assert(std::is_same_v<decltype(std::declval<SimulationSession&>().getSystem()), const PlanetSystem&>);
static_assert(std::is_same_v<decltype(std::declval<SimulationSession&>().getTrails()), const std::vector<OrbitTrail>&>);
static_assert(std::is_same_v<decltype(std::declval<SimulationSession&>().pendingLaunch()), const std::optional<AsteroidLaunch>&>);
static_assert(!std::is_copy_assignable_v<SimulationSession>);
static_assert(!std::is_copy_constructible_v<SimulationSession::Advance>);

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

PlanetSystem initialSystem() {
    PlanetSystem system;
    system.setBodies({Planet(0, 0, 2, 0, 1, 1), Planet(1e12, 0, 0, 1, 1, 1)});
    return system;
}

void checkStaleCommits() {
    const auto initial = initialSystem();
    // Round trips expose checks that compare only the final control values:
    // pause/resume, speed up/down, select/deselect, and aim/cancel must all win.
    const std::function<void(SimulationSession&)> changes[] = {
        [](auto& s) { s.setPaused(true); s.setPaused(false); },
        [](auto& s) { s.faster(); s.slower(); },
        [](auto& s) { s.selectBody(1); s.selectBody(0); },
        [](auto& s) { s.toggleFineSteps(); s.toggleFineSteps(); },
        [](auto& s) { s.beginLaunch(2e12, 0); s.cancelLaunch(); },
        [](auto& s) { s.setLaunchProperties(1e13, 1000); },
        [](auto& s) { s.addAsteroid(2e12, 0); },
        [](auto& s) { s.addAsteroid(2e12, 0); require(s.undo(), "Undo fixture failed"); },
        [](auto& s) { std::string error; require(s.editSelectedBody(2, 1, 3, 0, error), "Edit fixture failed"); },
        [](auto& s) { s.reset(); },
        [&](auto& s) { s.restore(initial.getBodies(), 42, 4, 1e12, 1000); }
    };
    for (const auto& change : changes) {
        SimulationSession session(initial);
        session.selectBody(0);
        auto completed = session.captureAdvance();
        completed.advance(100000); // Includes a fresh trail sample.
        const auto capturedRevision = session.stateRevision();
        change(session);
        require(session.stateRevision() != capturedRevision, "Mutation did not invalidate captured work");
        const auto expected = session;
        require(!session.acceptAdvance(std::move(completed)), "Session accepted stale integration");
        require(session.stateRevision() == expected.stateRevision() &&
            session.elapsedTime() == expected.elapsedTime() && session.isPaused() == expected.isPaused() &&
            session.selectedBody() == expected.selectedBody() &&
            session.getAccuracyBaselineBodies() == expected.getAccuracyBaselineBodies() &&
            session.getSystem().getBodies().size() == expected.getSystem().getBodies().size() &&
            session.getTrails().size() == expected.getTrails().size(), "Rejected commit changed the scene");
        for (std::size_t i = 0; i < session.getTrails().size(); ++i) {
            require(session.getTrails()[i].count == expected.getTrails()[i].count &&
                session.getTrails()[i].next == expected.getTrails()[i].next &&
                session.getSystem().getBodies()[i].getX() == expected.getSystem().getBodies()[i].getX(),
                "Rejected commit changed bodies or appended stale trail samples");
        }
    }
}

void checkOwnershipAndNoOps() {
    SimulationSession session(initialSystem());
    session.selectBody(0);
    const auto revision = session.stateRevision();
    auto completed = session.captureAdvance();
    completed.advance(20000);
    session.selectBody(0);
    session.setPaused(false);
    session.setLaunchProperties(session.asteroidMass(), session.asteroidRadius());
    require(session.stateRevision() == revision, "No-op control invalidated useful work");
    session.following = true;
    session.showHelp = session.showPerformance = session.showAccuracy = true;
    session.previewSettings.enabled = false;
    session.previewSettings.selectedOnly = true;
    session.previewSettings.cycleHorizon();
    require(completed.isCurrentFor(session), "Preview preferences discarded useful live physics");
    session.fileStatus = "Keep this message";

    SimulationSession other = session; // Same state and revision, different owner.
    require(!other.acceptAdvance(std::move(completed)), "Foreign session accepted a batch");
    auto moved = std::move(completed);
    require(!session.acceptAdvance(std::move(completed)), "Moved-from batch was accepted");
    require(session.acceptAdvance(std::move(moved)) && session.elapsedTime() == 1800,
        "Current batch failed to commit");
    require(!session.acceptAdvance(std::move(moved)), "Consumed batch was accepted twice");
    require(session.following && session.showHelp && session.showPerformance && session.showAccuracy &&
        session.fileStatus == "Keep this message", "Commit overwrote presentation preferences");
    require(!session.previewSettings.enabled && session.previewSettings.selectedOnly && session.previewSettings.days() == 1,
        "Physics commit overwrote forecast preferences");

    auto empty = session.captureAdvance();
    require(session.acceptAdvance(std::move(empty)), "Empty current batch was rejected");
    require(!session.acceptAdvance(std::move(empty)), "Empty batch was accepted twice");

    auto fractional = session.captureAdvance();
    fractional.advance(100000);
    const auto beforeFraction = session.stateRevision();
    session.advance(1); // Mutates timing without moving bodies or invalidating meshes.
    require(session.stateRevision() == beforeFraction, "Fractional ticks invalidated geometry");
    require(!session.acceptAdvance(std::move(fractional)), "Batch overwrote newer fractional ticks");

    session.selectBody(99);
    require(!session.selectedBody() && !session.following, "Invalid selection left unsafe state");
    const auto clearedRevision = session.stateRevision();
    session.selectBody(99);
    require(session.stateRevision() == clearedRevision, "Repeated invalid selection changed the revision");

    while (session.speed() < 4) session.faster();
    const auto maximumRevision = session.stateRevision();
    session.faster();
    require(session.stateRevision() == maximumRevision, "Clamped speed invalidated useful work");
}

void checkPreviewPreferences() {
    SimulationSession session(initialSystem());
    require(session.previewSettings.enabled && !session.previewSettings.selectedOnly && session.previewSettings.days() == 90 &&
        !session.wantsPreview(), "Preview defaults changed or running scenes request forecasts");
    for (int expected : {1, 7, 30, 90}) {
        session.previewSettings.cycleHorizon();
        require(session.previewSettings.days() == expected, "Horizon control did not cycle through supported choices");
    }
    session.setPaused(true);
    require(session.wantsPreview(), "Paused all-body mode did not request a forecast");
    session.previewSettings.selectedOnly = true;
    require(!session.wantsPreview(), "Selected-only mode ran without a selected body");
    session.selectBody(1);
    require(session.wantsPreview(), "Selected-only mode ignored its body");
    session.selectBody(std::nullopt);
    session.beginLaunch(2e12, 0);
    require(session.wantsPreview(), "Aiming did not preview the draft in selected-only mode");
    session.previewSettings.enabled = false;
    require(!session.wantsPreview(), "Disabling forecasts did not suppress aiming work");
    session.previewSettings.cycleHorizon();
    session.reset();
    require(!session.previewSettings.enabled && session.previewSettings.selectedOnly && session.previewSettings.days() == 1,
        "Reset overwrote forecast preferences");
    session.restore(initialSystem().getBodies(), 0, 4, 1e12, 1000);
    require(!session.previewSettings.enabled && session.previewSettings.selectedOnly && session.previewSettings.days() == 1 &&
        !session.wantsPreview(), "Loading overwrote forecast preferences or restarted disabled previews");
}

int main() {
    try {
        checkStaleCommits();
        checkOwnershipAndNoOps();
        checkPreviewPreferences();
        std::cout << "Session mutation, commit ownership and stale-result checks passed.\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
