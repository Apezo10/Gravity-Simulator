#include "async_trajectory_preview.hpp"
#include <iostream>
#include <stdexcept>

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool finish(AsyncTrajectoryPreview& preview) {
    bool received = false;
    const auto deadline = Clock::now() + 3s;
    while (!preview.isComplete() && Clock::now() < deadline) {
        const double previousProgress = preview.completionFraction();
        std::vector<std::size_t> sizes;
        for (const auto& path : preview.paths)
            sizes.push_back(path.size());
        received = preview.advance() || received;
        require(preview.completionFraction() >= previousProgress &&
                    preview.completionFraction() <= 1,
                "Forecast progress regressed or exceeded 100 percent");
        for (std::size_t i = 0; i < sizes.size(); ++i)
            require(preview.paths[i].size() >= sizes[i],
                    "Incremental publication replaced already-visible samples");
        std::this_thread::sleep_for(1ms);
    }
    require(preview.isComplete(), "Worker did not finish or cancel obsolete work promptly");
    require(preview.error().empty(), "Forecast worker reported an error");
    require(preview.completionFraction() == 1, "Completed forecast did not report 100 percent");
    return received;
}

void compare(const PlanetSystem& source, int days = TrajectoryPreview::days,
             std::optional<std::size_t> tracked = std::nullopt, bool deferPolling = false) {
    TrajectoryPreview reference;
    reference.begin(source, {}, days, tracked);
    while (!reference.isComplete())
        reference.advance(1s);
    AsyncTrajectoryPreview actual;
    actual.begin(source, days, tracked);
    if (deferPolling)
        std::this_thread::sleep_for(50ms);
    require(finish(actual), "New forecast samples did not signal geometry invalidation");
    require(!actual.advance(), "Unchanged forecast signaled new geometry");
    require(actual.hasSamples() == reference.hasSamples(),
            "Selected path samples were not reported");
    require(actual.paths.size() == reference.paths.size(),
            "Forecast lost original body identities");
    for (std::size_t i = 0; i < reference.paths.size(); ++i) {
        require(actual.paths[i].size() == reference.paths[i].size(), "Forecast lost samples");
        for (std::size_t j = 0; j < reference.paths[i].size(); ++j)
            require(actual.paths[i][j].x == reference.paths[i][j].x &&
                        actual.paths[i][j].y == reference.paths[i][j].y,
                    "Background forecast differs from synchronous physics");
    }
}

int main() {
    try {
        PlanetSystem orbit;
        orbit.setBodies({Planet(0, 0, 0, 0, 1, 1e25), Planet(1e10, 0, 0, 250, 1, 1e12)});
        compare(orbit);
        for (int days : {1, 7, 30, 90})
            compare(orbit, days, 1);
        require(orbit.getBodies()[1].getX() == 1e10 && orbit.getBodies()[1].getY() == 0,
                "Forecast changed live bodies");

        PlanetSystem chain;
        chain.setBodies({Planet(30, 0, 0, 0, 1, 1), Planet(10, 0, 0, 0, 1, 1),
                         Planet(-10, 0, 100, 0, 1, 1), Planet(0, 1e12, 0, 0, 1, 1)});
        compare(chain);
        compare(chain, 7, 2);

        // Give the worker time to queue multiple chunks without UI polling.
        // All samples must arrive once, in order, even when publications pile up.
        PlanetSystem chunked;
        std::vector<Planet> sparse;
        for (int i = 0; i < 32; ++i)
            sparse.emplace_back(i * 1e10, (i % 3) * 1e10, i, -i, 1, 1e12);
        chunked.setBodies(std::move(sparse));
        compare(chunked, 90, std::nullopt, true);
        compare(chunked, 30, 31, true);

        AsyncTrajectoryPreview queued;
        queued.begin(chunked);
        std::this_thread::sleep_for(20ms);
        queued.begin(chain, 1, 2);
        finish(queued);
        require(queued.paths[0].empty() && queued.paths[1].empty() && queued.paths[2].size() == 4 &&
                    queued.paths[3].empty(),
                "Replacement retained queued samples or the previous horizon/scope");

        queued.begin(chain, 0);
        const auto invalidDeadline = Clock::now() + 3s;
        while (!queued.isComplete() && Clock::now() < invalidDeadline) {
            queued.advance();
            std::this_thread::sleep_for(1ms);
        }
        require(queued.isComplete() && !queued.error().empty(),
                "Invalid worker options hung or silently succeeded");

        PlanetSystem demanding;
        demanding.setBodies({Planet(0, 0, 0, 0, 0.001, 1), Planet(4, 0, 1, 0, 0.001, 1)});
        AsyncTrajectoryPreview diagnostics;
        diagnostics.begin(demanding);
        finish(diagnostics);
        require(diagnostics.accuracyLimitReached() && !demanding.accuracyLimitReached(),
                "Forecast warning was lost or contaminated live diagnostics");
        demanding.setFineSteps(true);
        diagnostics.begin(demanding);
        require(!diagnostics.accuracyLimitReached(), "Replacement retained obsolete warning");
        finish(diagnostics);
        require(!diagnostics.accuracyLimitReached(), "Forecast ignored fine integration setting");
        diagnostics.cancel();
        require(diagnostics.completionFraction() == 0, "Cancellation retained forecast progress");
        require(!diagnostics.accuracyLimitReached(), "Cancelled forecast retained warning");

        // Cancellation must be observed inside a pair scan, not only between
        // complete physics updates. Set the flag from the very first visit.
        std::vector<Planet> overlapping(1024, Planet(0, 0, 0, 0, 1, 1));
        std::atomic<bool> cancelled{false};
        CollisionCandidates candidates;
        std::size_t visits = 0;
        bool interrupted = false;
        try {
            candidates.visit(overlapping, 0,
                             [&](std::size_t, std::size_t) {
                                 ++visits;
                                 cancelled.store(true);
                             },
                             {&cancelled});
        } catch (const SimulationCancelled&) {
            interrupted = true;
        }
        require(interrupted && visits <= 256, "Collision scan ignored cancellation");
        interrupted = false;
        try {
            chain.update(1800, {&cancelled});
        } catch (const SimulationCancelled&) {
            interrupted = true;
        }
        require(interrupted && chain.getBodies().size() == 4,
                "Pre-cancelled update mutated bodies");

        PlanetSystem large;
        std::vector<Planet> population;
        for (int i = 0; i < 10000; ++i)
            population.emplace_back((i % 100) * 1e9, (i / 100) * 1e9, 0, 0, 1, 1);
        large.setBodies(std::move(population));
        AsyncTrajectoryPreview preview;
        const auto start = Clock::now();
        preview.begin(large);
        for (int i = 0; i < 100; ++i)
            preview.advance();
        require(Clock::now() - start < 500ms, "UI waited for large-scene physics");
        // Allow the worker to enter a costly update before replacing it.
        std::this_thread::sleep_for(20ms);
        PlanetSystem replacement;
        replacement.setBodies({Planet(7, 0, -20, 0, 1, 1)});
        preview.begin(replacement);
        finish(preview);
        require(preview.paths.size() == 1 &&
                    preview.paths[0].back().x == 7 - 20 * TrajectoryPreview::days * 86400.0,
                "Obsolete result replaced the newest forecast");

        // Rapid requests, including a completed-but-unconsumed result, may
        // replace pending jobs without creating a queue of obsolete work.
        for (int i = 0; i < 50; ++i)
            preview.begin(i % 2 ? large : replacement);
        preview.begin(replacement);
        finish(preview);
        preview.cancel();
        std::this_thread::sleep_for(10ms);
        preview.advance();
        require(preview.isComplete() && preview.paths.empty(), "Cancelled forecast reappeared");
        preview.begin(large);
        PlanetSystem empty;
        preview.begin(empty);
        preview.advance();
        require(preview.isComplete() && preview.paths.empty(),
                "Empty scene retained an old forecast");

        const auto shutdownStart = Clock::now();
        {
            AsyncTrajectoryPreview closing;
            closing.begin(large);
            std::this_thread::sleep_for(20ms);
        }
        require(Clock::now() - shutdownStart < 1s, "Shutdown waited for a complete forecast");
        std::cout << "Background equivalence, cancellation, replacement, UI polling and shutdown "
                     "passed.\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
