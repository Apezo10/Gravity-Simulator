#pragma once
#include "simulation_session.hpp"
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

// Capture bodies and their conservation baseline together. Only the worker
// performs the quadratic pair scan; rendering polls a small completed result.
class AsyncAccuracy {
  public:
    struct Result {
        AccuracyStats accuracy, baseline;
        double collisionLoss = 0, elapsedSeconds = 0;
        std::uint64_t revision = 0;
    };

  private:
    struct Request {
        std::vector<Planet> bodies;
        std::shared_ptr<const std::vector<Planet>> baselineBodies;
        Result result;
        std::atomic<bool> cancelled{false};
        explicit Request(const SimulationSession& session)
            : bodies(session.getSystem().getBodies()),
              baselineBodies(session.getAccuracyBaselineBodies()) {
            result.collisionLoss = session.getSystem().getCollisionKineticLoss();
            result.elapsedSeconds = session.elapsedTime();
            result.revision = session.stateRevision();
        }
    };
    std::mutex mutex;
    std::condition_variable wake;
    bool stopping = false;
    std::shared_ptr<Request> current, pending;
    std::optional<Result> published, displayed;
    std::uint64_t interval = 0;
    std::chrono::steady_clock::time_point nextRefresh{};
    std::thread worker;

    void run() {
        std::shared_ptr<const std::vector<Planet>> cachedBaselineBodies;
        AccuracyStats cachedBaseline;
        for (;;) {
            std::shared_ptr<Request> request;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [&] { return stopping || pending; });
                if (stopping)
                    return;
                request = std::move(pending);
            }
            try {
                const SimulationCancellation cancellation{&request->cancelled};
                // Baselines are measured lazily on this worker, once per
                // snapshot. Hidden HUDs do no pair scans, and later samples
                // still compare against the exact start of their interval.
                if (cachedBaselineBodies != request->baselineBodies) {
                    const auto baseline = measureAccuracy(*request->baselineBodies, cancellation);
                    cancellation.check();
                    cachedBaselineBodies = request->baselineBodies;
                    cachedBaseline = baseline;
                }
                request->result.baseline = cachedBaseline;
                request->result.accuracy = measureAccuracy(request->bodies, cancellation);
                std::lock_guard<std::mutex> lock(mutex);
                if (current == request && !request->cancelled.load())
                    published = request->result;
            } catch (const SimulationCancelled&) {
                // Reset/load/launch/merge or hiding the HUD invalidates this scan.
            }
        }
    }

  public:
    AsyncAccuracy() : worker([this] { run(); }) {}
    ~AsyncAccuracy() {
        cancel();
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        wake.notify_one();
        worker.join();
    }
    AsyncAccuracy(const AsyncAccuracy&) = delete;
    AsyncAccuracy& operator=(const AsyncAccuracy&) = delete;

    void cancel() {
        std::shared_ptr<Request> oldCurrent, oldPending;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (current)
                current->cancelled.store(true);
            oldCurrent.swap(current);
            oldPending.swap(pending);
            published.reset();
        }
        displayed.reset();
        nextRefresh = {};
    }

    void update(const SimulationSession& session) {
        if (!session.preferences.showAccuracy || interval != session.accuracyInterval()) {
            cancel();
            interval = session.accuracyInterval();
        }
        if (!session.preferences.showAccuracy)
            return;
        std::shared_ptr<Request> finished;
        {
            std::unique_lock<std::mutex> lock(mutex, std::try_to_lock);
            if (!lock.owns_lock())
                return;
            if (published) {
                displayed = published;
                published.reset();
                finished.swap(current);
            }
            // Let expensive scans finish instead of restarting them every frame.
            if (current)
                return;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now < nextRefresh || (displayed && displayed->revision == session.stateRevision()))
            return;
        auto request = std::make_shared<Request>(session);
        {
            std::lock_guard<std::mutex> lock(mutex);
            current = request;
            pending = std::move(request);
        }
        nextRefresh = now + std::chrono::milliseconds(500);
        wake.notify_one();
    }

    const std::optional<Result>& result() const { return displayed; }
};
