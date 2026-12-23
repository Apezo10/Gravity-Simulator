#include "gravity_tree.hpp"
#include "async_simulation.hpp"
#include "async_trajectory_preview.hpp"
#include <chrono>
#include <iostream>
#include <random>
#include <stdexcept>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

double bruteLimit(const std::vector<Planet>& bodies, double cap) {
    for (std::size_t i = 0; i < bodies.size(); ++i)
        for (std::size_t j = i + 1; j < bodies.size(); ++j) {
            const auto& a = bodies[i];
            const auto& b = bodies[j];
            const double d = std::hypot(b.getX() - a.getX(), b.getY() - a.getY());
            const double speed = std::hypot(b.getXVelocity() - a.getXVelocity(), b.getYVelocity() - a.getYVelocity());
            cap = std::min(cap, 0.05 * d / std::sqrt(G * (a.getMass() + b.getMass()) / d));
            if (speed > 0) cap = std::min(cap, 0.05 * d / speed);
        }
    return cap;
}

void checkEncounterBounds() {
    std::mt19937 random(42);
    std::uniform_real_distribution<double> coordinate(-1e10, 1e10), velocity(-1e6, 1e6), exponent(0, 30);
    for (int scene = 0; scene < 40; ++scene) {
        std::vector<Planet> bodies;
        for (int i = 0; i < 150; ++i)
            bodies.emplace_back(coordinate(random), scene % 3 ? coordinate(random) : 0,
                velocity(random), velocity(random), 0.001, std::pow(10., exponent(random)));
        // Extreme mass/speed contrasts exercise node bounds, not averages.
        bodies.emplace_back(1e15, 1e15, 1e8, -1e8, 1, 1e40);
        GravityTree tree;
        require(tree.build(bodies), "Finite scene rejected by spatial tree");
        for (double cap : {0.0001, 1.0, 1800.0, 1e30}) {
            const double expected = bruteLimit(bodies, cap);
            const double actual = tree.encounterLimit(bodies, G, cap);
            require(std::abs(actual - expected) <= expected * 2e-14,
                "Spatial pruning relaxed or tightened the exact encounter criterion");
        }
    }
    // Coincident bodies terminate without recursive geometric subdivision.
    std::vector<Planet> coincident(128, Planet(0, 0, 0, 0, 1, 1));
    GravityTree tree;
    require(tree.build(coincident) && tree.encounterLimit(coincident, G, 1800) == 0,
        "Coincident tree failed to terminate or lost zero encounter limit");
    require(tree.build({}) && tree.encounterLimit({}, G, 1800) == 1800, "Empty tree retained old nodes");
    require(!tree.build({Planet(0, 0, 0, 0, 1, -1)}), "Invalid tree mass accepted");
    require(!tree.build({Planet(-1e308, 0, 0, 0, 1, 1), Planet(1e308, 0, 0, 0, 1, 1)}),
        "Unrepresentable tree bounds did not request direct fallback");
}

std::vector<Planet> disk(int count) {
    std::vector<Planet> bodies{Planet(0, 0, 0, 0, 6.957e8, 1.9885e30)};
    for (int i = 1; i < count; ++i) {
        const double r = 1e11 + i * 9e11 / count, angle = i * 2.399963229728653;
        const double v = std::sqrt(G * bodies[0].getMass() / r);
        bodies.emplace_back(r * std::cos(angle), r * std::sin(angle), -v * std::sin(angle), v * std::cos(angle),
            1000, 1e12);
    }
    return bodies;
}

void checkForces() {
    std::mt19937 random(43);
    std::uniform_real_distribution<double> coordinate(-1e10, 1e10);
    for (int shape = 0; shape < 3; ++shape) {
        auto bodies = disk(512);
        if (shape != 0) {
            bodies.clear();
            for (int i = 0; i < 512; ++i)
                bodies.emplace_back(coordinate(random), shape == 1 ? coordinate(random) : 0,
                    0, 0, 0.001, 1e24 + i * 1e20);
        }
        GravityTree tree;
        require(tree.build(bodies), "Force tree build failed");
        double worst = 0;
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            double exactX = 0, exactY = 0, scale = 0;
            const auto add = [&](double x, double y, double mass, double& ax, double& ay) {
                const double dx = x - bodies[i].getX(), dy = y - bodies[i].getY();
                const double d = std::hypot(dx, dy);
                if (d == 0) return;
                const double acceleration = G / d / d * mass;
                ax += acceleration * (dx / d);
                ay += acceleration * (dy / d);
            };
            for (std::size_t j = 0; j < bodies.size(); ++j) if (j != i) {
                add(bodies[j].getX(), bodies[j].getY(), bodies[j].getMass(), exactX, exactY);
                const double d = std::hypot(bodies[j].getX() - bodies[i].getX(), bodies[j].getY() - bodies[i].getY());
                scale += G / d / d * bodies[j].getMass();
            }
            for (double theta : {0.0, BARNES_HUT_THETA}) {
                double ax = 0, ay = 0;
                tree.visitSources(bodies, i, theta,
                    [&](double x, double y, double mass) { add(x, y, mass, ax, ay); });
                const double error = std::hypot(ax - exactX, ay - exactY) / scale;
                if (theta == 0) require(error < 2e-14, "Fully opened tree added self-force or lost a source");
                else {
                    worst = std::max(worst, error);
                    require(error < 0.005, "Barnes-Hut force error exceeded 0.5% of summed acceleration magnitudes");
                }
            }
        }
        std::cout << "Force shape " << shape << ": worst normalized error=" << worst << '\n';
        if (shape != 0) require(worst > 1e-8, "Force test did not exercise distant approximation");
    }
    PlanetSystem direct, approximate;
    const auto bodies = disk(32);
    direct.setBodies(bodies);
    approximate.setBodies(bodies);
    approximate.setApproximateGravity(true);
    direct.update(1800);
    approximate.update(1800);
    for (std::size_t i = 0; i < bodies.size(); ++i)
        require(direct.getBodies()[i].getXVelocity() == approximate.getBodies()[i].getXVelocity(),
            "Small-scene direct fallback changed gravity");
}

void checkIntegrationAndWorkers() {
    PlanetSystem direct, approximate;
    direct.setBodies(disk(128));
    approximate = direct;
    approximate.setApproximateGravity(true);
    const double initialEnergy = measureAccuracy(direct.getBodies()).energy;
    for (int step = 0; step < 480; ++step) {
        require(direct.update(1800).empty() && approximate.update(1800).empty(), "Sparse orbit collided");
    }
    require(!approximate.accuracyLimitReached(), "Ordinary tree orbit reached substep limit");
    const double energyDrift = std::abs((measureAccuracy(approximate.getBodies()).energy - initialEnergy) / initialEnergy);
    require(energyDrift < 1e-5, "Ten-day tree integration exceeded its energy drift budget");
    for (std::size_t i = 0; i < direct.getBodies().size(); ++i)
        require(std::hypot(direct.getBodies()[i].getX() - approximate.getBodies()[i].getX(),
            direct.getBodies()[i].getY() - approximate.getBodies()[i].getY()) < 1e4,
            "Ten-day orbital trajectory diverged from direct solver");

    // Real near contacts must retain swept collision order in tree mode.
    auto chain = std::vector<Planet>{Planet(30, 0, 0, 0, 1, 1), Planet(10, 0, 0, 0, 1, 1),
        Planet(-10, 0, 100, 0, 1, 1)};
    for (int i = 0; i < 80; ++i) chain.emplace_back(1e15 + i * 1e10, 1e15, 0, 0, 1, 1);
    direct.setBodies(chain);
    approximate.setBodies(chain);
    require(direct.update(1) == approximate.update(1) && approximate.getBodies().size() == 81,
        "Tree mode changed swept collision chain order");
    auto demanding = chain;
    demanding[0] = Planet(0, 0, 0, 0, 0.001, 1);
    demanding[1] = Planet(4, 0, 1, 0, 0.001, 1);
    demanding[2] = Planet(1e14, 0, 0, 0, 1, 1);
    approximate.setBodies(demanding);
    approximate.update(1800);
    require(approximate.accuracyLimitReached(), "Tree pruning lost a close-encounter accuracy warning");
    approximate.setApproximateGravity(false);
    require(approximate.accuracyLimitReached(), "Solver switch erased an earlier accuracy warning");

    PlanetSystem initial;
    initial.setBodies(disk(128));
    initial.setApproximateGravity(true);
    SimulationSession actual(initial), expected(initial);
    require(actual.getSystem().usesApproximateGravity(), "Session lost initial solver preference");
    expected.setPaused(true);
    actual.setPaused(true);
    auto integration = expected.captureAdvance();
    integration.stepOnce();
    expected.acceptAdvance(std::move(integration));
    AsyncSimulation worker;
    require(worker.stepOnce(actual), "Tree worker step was rejected");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (worker.busy() && std::chrono::steady_clock::now() < deadline) {
        worker.advance(actual, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(!worker.busy() && actual.elapsedTime() == 1800 && actual.fileStatus.empty(), "Tree worker failed");
    for (std::size_t i = 0; i < initial.getBodies().size(); ++i)
        require(actual.getSystem().getBodies()[i].getX() == expected.getSystem().getBodies()[i].getX(),
            "Async tree integration differs from synchronous integration");
    TrajectoryPreview reference;
    reference.begin(initial, {}, 1, 127);
    while (!reference.isComplete()) reference.advance(std::chrono::seconds(1));
    AsyncTrajectoryPreview preview;
    preview.begin(initial, 1, 127);
    const auto previewDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!preview.isComplete() && std::chrono::steady_clock::now() < previewDeadline) {
        preview.advance();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(preview.isComplete() && preview.error().empty() && preview.paths[127].size() == 4,
        "Tree forecast did not complete");
    for (std::size_t i = 0; i < 4; ++i)
        require(preview.paths[127][i].x == reference.paths[127][i].x, "Forecast worker lost tree solver mode");
    std::cout << "Ten-day tree energy drift=" << energyDrift << '\n';
}

void checkCancellationAndModeChanges() {
    GravityTree tree;
    auto bodies = disk(512);
    std::atomic<bool> cancelled{true};
    bool interrupted = false;
    try { tree.build(bodies, {&cancelled}); }
    catch (const SimulationCancelled&) { interrupted = true; }
    require(interrupted, "Tree construction ignored cancellation");
    cancelled = false;
    require(tree.build(bodies), "Cancellation fixture failed to build");
    interrupted = false;
    try { tree.visitSources(bodies, 0, 0.0, [&](double, double, double) { cancelled = true; }, {&cancelled}); }
    catch (const SimulationCancelled&) { interrupted = true; }
    require(interrupted, "Force traversal ignored cancellation");
    interrupted = false;
    try { tree.encounterLimit(bodies, G, 1800, {&cancelled}); }
    catch (const SimulationCancelled&) { interrupted = true; }
    require(interrupted, "Encounter traversal ignored cancellation");

    PlanetSystem initial;
    initial.setBodies(bodies);
    SimulationSession session(initial);
    auto old = session.captureAdvance();
    old.stepOnce();
    session.toggleGravitySolver();
    require(!session.acceptAdvance(std::move(old)), "Solver change accepted obsolete physics");
    session.addAsteroid(2e12, 0);
    session.toggleGravitySolver();
    require(session.undo() && !session.getSystem().usesApproximateGravity(), "Undo overwrote solver preference");
    session.toggleGravitySolver();
    session.reset();
    require(session.getSystem().usesApproximateGravity(), "Reset overwrote solver preference");
    session.restore(bodies, 42, 4, 1e12, 1000);
    require(session.getSystem().usesApproximateGravity(), "Load overwrote solver preference");
    // Switching force laws must clear the cached accelerations too.
    auto cached = initial;
    cached.update(1800);
    auto reference = cached;
    reference.setBodies(reference.getBodies());
    cached.setApproximateGravity(true);
    reference.setApproximateGravity(true);
    cached.update(1800);
    reference.update(1800);
    require(cached.getBodies()[127].getXVelocity() == reference.getBodies()[127].getXVelocity(),
        "Solver switch reused old accelerations");
}

void checkMassiveDisk() {
    // Orbiters contribute about 2.6% of the central mass, so mutual gravity and
    // approximation error are measurable rather than rounded away as in a
    // lightweight asteroid benchmark. Compare ten simulated days in both modes.
    auto bodies = disk(512);
    for (std::size_t i = 1; i < bodies.size(); ++i) {
        const auto& b = bodies[i];
        bodies[i] = Planet(b.getX(), b.getY(), b.getXVelocity(), b.getYVelocity(), 1000, 1e26);
    }
    PlanetSystem exact, tree;
    exact.setBodies(bodies);
    tree.setBodies(bodies);
    tree.setApproximateGravity(true);
    const auto baseline = measureAccuracy(bodies);
    for (int step = 0; step < 480; ++step)
        require(exact.update(1800).empty() && tree.update(1800).empty(), "Massive disk unexpectedly merged");
    const auto measured = measureAccuracy(tree.getBodies());
    const double energyError = std::abs(measured.energy - baseline.energy) / baseline.energyScale;
    const auto momentum = measureMomentumDrift(measured, baseline);
    double pathError = 0;
    for (std::size_t i = 1; i < bodies.size(); ++i)
        pathError = std::max(pathError, std::hypot(exact.getBodies()[i].getX() - tree.getBodies()[i].getX(),
            exact.getBodies()[i].getY() - tree.getBodies()[i].getY()) / std::hypot(bodies[i].getX(), bodies[i].getY()));
    require(!tree.accuracyLimitReached() && energyError < 0.001 && momentum.relativeDefined &&
        momentum.relative < 0.001 && pathError < 0.001 && pathError > 1e-12,
        "Massive-disk conservation or trajectory error exceeded 0.1% budget");
    std::cout << "Massive disk: energy error=" << energyError << ", momentum drift=" << momentum.relative
        << ", trajectory error=" << pathError << '\n';
}

int main() {
    try {
        checkEncounterBounds();
        checkForces();
        checkIntegrationAndWorkers();
        checkMassiveDisk();
        checkCancellationAndModeChanges();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
