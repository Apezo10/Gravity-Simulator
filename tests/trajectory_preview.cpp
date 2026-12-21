#include "trajectory_preview.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <cstdlib>
#include <new>

// Count allocations only while restarting an already-warmed forecast.
bool countAllocations = false;
std::size_t allocationCount = 0;
void* operator new(std::size_t size) {
    if (countAllocations) ++allocationCount;
    if (void* memory = std::malloc(size == 0 ? 1 : size)) return memory;
    throw std::bad_alloc();
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void finish(TrajectoryPreview& preview) {
    for (int frame = 0; frame < TrajectoryPreview::steps && !preview.isComplete(); ++frame) {
        preview.advance(std::chrono::seconds(1), 37);
    }

    require(preview.isComplete(), "Forecast did not finish");
}

void checkHorizonAndScope() {
    PlanetSystem inertial;
    inertial.setBodies({Planet(7, 0, 10, -5, 1, 1)});
    for (int days : {1, 7, 30, 90}) {
        TrajectoryPreview preview;
        preview.begin(inertial, {}, days);
        finish(preview);
        require(preview.paths[0].size() == static_cast<std::size_t>(days * 4) &&
            preview.sampleCount() == preview.paths[0].size(), "Horizon produced the wrong sample count");
        require(preview.paths[0].back().x == 7 + 10 * days * 86400.0 &&
            preview.paths[0].back().y == -5 * days * 86400.0, "Forecast overshot its requested horizon");
    }

    PlanetSystem chain;
    chain.setBodies({Planet(30, 0, 0, 0, 1, 1), Planet(10, 0, 0, 0, 1, 1),
        Planet(-10, 0, 100, 0, 1, 1), Planet(0, 1e12, 0, 0, 1, 1)});
    TrajectoryPreview all;
    all.begin(chain, {}, 7);
    finish(all);
    for (std::size_t tracked : {0u, 1u, 2u, 3u}) {
        TrajectoryPreview one;
        one.begin(chain, {}, 7, tracked);
        one.advance(std::chrono::seconds(1), 12);
        require(one.hasSamples(), "Selected path was hidden when the first body's path was empty");
        finish(one);
        require(one.paths.size() == chain.getBodies().size(), "Selected scope lost original body identity");
        for (std::size_t i = 0; i < one.paths.size(); ++i) {
            if (i != tracked) {
                require(one.paths[i].empty(), "Selected scope stored an unrelated body's path");
                continue;
            }
            require(one.paths[i].size() == all.paths[i].size(), "Selected path lost samples through merges");
            for (std::size_t j = 0; j < one.paths[i].size(); ++j)
                require(one.paths[i][j].x == all.paths[i][j].x && one.paths[i][j].y == all.paths[i][j].y,
                    "Selected scope changed the gravitational forecast or merge ancestry");
        }
    }
    for (int invalid : {-1, 0, 91}) {
        bool rejected = false;
        try { all.begin(chain, {}, invalid); }
        catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "Unsupported forecast horizon was accepted");
    }
    bool rejected = false;
    try { all.begin(chain, {}, 1, chain.getBodies().size()); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "Out-of-range selected path was accepted");
}

int main() {
    try {
        checkHorizonAndScope();
        PlanetSystem system;
        system.setBodies({Planet(0, 0, 10, -5, 1, 1)});

        TrajectoryPreview preview;
        preview.begin(system);
        require(!preview.isComplete() && preview.paths[0].empty(),
            "Starting a forecast should not simulate it");

        preview.advance(std::chrono::microseconds(0));
        require(preview.paths[0].empty(), "Zero time budget advanced the forecast");

        preview.advance(std::chrono::seconds(1), 12);
        require(!preview.isComplete() && preview.paths[0].size() == 1,
            "Forecast did not yield after its step limit");
        require(preview.paths[0][0].x == 10 * 12 * PHYSICS_STEP_SECONDS,
            "Incorrect incremental sample");

        finish(preview);

        const auto& end = preview.paths.at(0).back();
        const double duration = TrajectoryPreview::days * 86400.0;
        require(std::abs(end.x - 10 * duration) < 1, "Incorrect forecast X");
        require(std::abs(end.y + 5 * duration) < 1, "Incorrect forecast Y");
        require(system.getBodies()[0].getX() == 0, "Forecast moved the real body");
        require(system.getBodies()[0].getXVelocity() == 10, "Forecast changed real velocity");

        // Repeated aiming should replace old points while retaining their storage.
        const auto* storage = preview.paths[0].data();
        const auto pointCount = preview.paths[0].size();
        system.setBodies({Planet(0, 0, -20, 0, 1, 1)});
        preview.begin(system);
        preview.advance(std::chrono::seconds(1), 24);

        // Replacing unfinished work must discard its samples and simulated state.
        preview.begin(system);
        require(preview.paths[0].empty(), "Restart retained unfinished samples");
        finish(preview);

        require(preview.paths[0].data() == storage, "Forecast reallocated path storage");
        require(preview.paths[0].size() == pointCount, "Forecast appended to the old path");
        require(std::abs(preview.paths[0].back().x + 20 * duration) < 1,
            "Forecast retained the previous launch velocity");

        preview.advance();
        require(preview.paths[0].size() == pointCount, "Completed forecast kept advancing");

        // Chunk boundaries must not change gravity or the sampled trajectory.
        system.setBodies({Planet(0, 0, 0, 0, 1, 1e25),
            Planet(1e10, 0, 0, 250, 1, 1e12)});
        auto reference = system;
        preview.begin(system);
        finish(preview);

        for (int step = 1; step <= TrajectoryPreview::steps; ++step) {
            require(reference.update(PHYSICS_STEP_SECONDS).empty(), "Reference collided");

            if (step % 12 != 0) {
                continue;
            }

            for (std::size_t i = 0; i < reference.getBodies().size(); ++i) {
                const auto& body = reference.getBodies()[i];
                const auto& point = preview.paths[i].at(step / 12 - 1);
                require(point.x == body.getX() && point.y == body.getY(),
                    "Incremental forecast differs from uninterrupted physics");
            }
        }

        system.setBodies({Planet(0, 0, 0, 0, 10, 1), Planet(1, 0, 0, 0, 10, 1)});
        preview.begin(system);
        finish(preview);
        require(preview.paths[0].size() == pointCount && preview.paths[1].size() == pointCount,
            "Forecast did not continue after an initial overlap");
        require(preview.paths[0].back().x == preview.paths[1].back().x,
            "Merged progenitors did not follow the same survivor");
        require(system.getBodies().size() == 2, "Forecast merged real bodies");

        system.setBodies({Planet(-10, 0, 20, 0, 1, 1), Planet(10, 0, -20, 0, 1, 1)});
        preview.begin(system);
        finish(preview);
        require(preview.paths[0].size() == pointCount && preview.paths[1].size() == pointCount &&
            std::abs(preview.paths[0].back().x) < 1e-8 &&
            preview.paths[0].back().x == preview.paths[1].back().x,
            "Swept forecast did not continue along merged trajectory");
        require(system.getBodies().size() == 2 && system.getBodies()[0].getX() == -10,
            "Swept forecast changed the real system");

        system.setBodies({Planet(30, 0, 0, 0, 1, 1), Planet(10, 0, 0, 0, 1, 1),
            Planet(-10, 0, 100, 0, 1, 1), Planet(0, 1e12, 0, 0, 1, 1)});
        auto chainReference = system;
        preview.begin(system);
        finish(preview);
        for (int step = 1; step <= TrajectoryPreview::steps; ++step) {
            chainReference.update(PHYSICS_STEP_SECONDS);
            if (step % 12 != 0) continue;
            require(chainReference.getBodies().size() == 2, "Reference chain failed to merge");
            for (std::size_t original = 0; original < 4; ++original) {
                const auto& body = chainReference.getBodies()[original == 3 ? 1 : 0];
                const auto& point = preview.paths[original].at(step / 12 - 1);
                require(point.x == body.getX() && point.y == body.getY(),
                    "Chained merges changed original path identity");
            }
        }

        system.setBodies({});
        preview.begin(system);
        require(preview.isComplete() && preview.paths.empty(),
            "Empty systems should finish immediately without paths");

        // Dragging repeatedly restarts forecasts with the same body count.
        std::vector<Planet> population;
        for (int i = 0; i < 128; ++i)
            population.emplace_back(i * 1e9, 0, 0, 0, 1, 1);
        system.setBodies(population);
        preview.begin(system);
        allocationCount = 0;
        countAllocations = true;
        for (int refresh = 0; refresh < 20; ++refresh) preview.begin(system);
        countAllocations = false;
        require(allocationCount == 0, "Warmed aiming refresh allocated per-body storage");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
