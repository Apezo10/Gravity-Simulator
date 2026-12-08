#pragma once
#include "simulation_session.hpp"
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

// The UI owns the visible session. Only this worker integrates private copies.
// At most one current request and one replacement exist; overload drops wall
// time instead of building an unbounded queue of simulation work.
class AsyncSimulation {
    struct Request {
        SimulationSession::Advance integration;
        const std::uint64_t revision;
        const double speed;
        const std::optional<std::size_t> selected;
        const std::int64_t microseconds;
        const bool singleStep;
        std::atomic<bool> cancelled{false};
        double physicsMs = 0;
        std::string error;

        Request(const SimulationSession& source, std::int64_t elapsed, bool step = false)
            : integration(source.captureAdvance()), revision(source.stateRevision()), speed(source.speed()),
              selected(source.selected), microseconds(elapsed), singleStep(step) {}

        bool matches(const SimulationSession& visible) const {
            return visible.paused == singleStep && !visible.launch &&
                revision == visible.stateRevision() && speed == visible.speed() &&
                selected == visible.selected;
        }
    };

    std::mutex mutex;
    std::condition_variable wake;
    bool stopping = false;
    // current and pendingTicks are UI-thread-only. pending/published are locked.
    std::shared_ptr<Request> current, pending, published;
    std::int64_t pendingTicks = 0;
    std::thread worker;

    void run() {
        for (;;) {
            std::shared_ptr<Request> request;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [&] { return stopping || pending; });
                if (stopping) return;
                request = std::move(pending);
            }
            const auto start = std::chrono::steady_clock::now();
            try {
                const SimulationCancellation cancellation{&request->cancelled};
                cancellation.check();
                if (request->singleStep) request->integration.stepOnce(cancellation);
                else request->integration.advance(request->microseconds, cancellation);
                cancellation.check();
            } catch (const SimulationCancelled&) {
                continue; // Partial integrations are never visible or resumed.
            } catch (const std::exception& error) {
                request->error = error.what();
            }
            request->physicsMs = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (!request->cancelled.load()) published = request;
            }
        }
    }

public:
    AsyncSimulation() : worker([this] { run(); }) {}
    AsyncSimulation(const AsyncSimulation&) = delete;
    AsyncSimulation& operator=(const AsyncSimulation&) = delete;
    ~AsyncSimulation() {
        cancel();
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        wake.notify_one();
        worker.join();
    }

    // No integration or join on the caller thread, including on pause/reset.
    void cancel() {
        if (current) current->cancelled.store(true);
        current.reset();
        pendingTicks = 0;
        std::shared_ptr<Request> oldPending, oldPublished;
        {
            std::lock_guard<std::mutex> lock(mutex);
            oldPending.swap(pending);
            oldPublished.swap(published);
        }
    }

    bool busy() const { return current != nullptr; }

    // One request at a time; repeated presses never build a step backlog.
    bool stepOnce(const SimulationSession& session) {
        if (!session.paused || session.launch) return false;
        if (current && current->singleStep && current->matches(session)) return false;
        cancel();
        current = std::make_shared<Request>(session, 0, true);
        {
            std::lock_guard<std::mutex> lock(mutex);
            pending = current;
        }
        wake.notify_one();
        return true;
    }

    // Return worker CPU time only when a completed batch is consumed, so the
    // performance HUD does not mislabel UI polling time as physics work.
    double advance(SimulationSession& session, std::int64_t microseconds) {
        if (session.launch || (session.paused && (!current || !current->singleStep))) {
            cancel();
            return 0;
        }
        if (current && !current->matches(session)) {
            cancel();
            microseconds = 0;
        }
        if (!session.paused) pendingTicks = std::min<std::int64_t>(250000,
            pendingTicks + std::clamp<std::int64_t>(microseconds, 0, 250000));

        std::shared_ptr<Request> result;
        {
            std::unique_lock<std::mutex> lock(mutex, std::try_to_lock);
            if (lock.owns_lock()) result.swap(published);
        }
        double physicsMs = 0;
        if (result && result == current && result->matches(session)) {
            physicsMs = result->physicsMs;
            current.reset();
            if (!result->error.empty()) {
                session.paused = true;
                session.fileStatus = "Physics failed: " + result->error;
                pendingTicks = 0;
                return physicsMs;
            }
            session.acceptAdvance(std::move(result->integration));
        }
        if (!current && pendingTicks > 0 && !session.paused) {
            auto request = std::make_shared<Request>(session, pendingTicks);
            pendingTicks = 0;
            current = request;
            {
                std::lock_guard<std::mutex> lock(mutex);
                pending = std::move(request);
            }
            wake.notify_one();
        }
        return physicsMs;
    }
};
