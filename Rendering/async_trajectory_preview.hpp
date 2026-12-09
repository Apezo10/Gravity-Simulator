#pragma once
#include "trajectory_preview.hpp"
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

// One worker owns all forecast physics. The UI only submits snapshots and
// consumes published paths; it never waits for an integration step to finish.
class AsyncTrajectoryPreview {
    struct Request {
        PlanetSystem system;
        std::atomic<bool> cancelled{false};
        explicit Request(const PlanetSystem& source) : system(source) {}
    };
    struct Result {
        std::vector<std::vector<PredictedPoint>> paths;
        bool complete = false;
        bool accuracyLimited = false;
        std::string error;
    };

    std::mutex mutex;
    std::condition_variable wake;
    bool stopping = false;
    std::shared_ptr<Request> current, pending;
    std::unique_ptr<Result> published;
    bool complete = true;
    bool accuracyLimited = false;
    std::string failure;
    // Declared last so all worker state exists before the thread starts.
    std::thread worker;

    void publish(const std::shared_ptr<Request>& request, std::unique_ptr<Result> result) {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (current != request || request->cancelled.load()) return;
            published.swap(result);
        } // Release superseded path storage outside the shared lock.
    }

    void run() {
        TrajectoryPreview preview;
        for (;;) {
            std::shared_ptr<Request> request;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [&] { return stopping || pending; });
                if (stopping) return;
                request = std::move(pending);
            }
            try {
                const SimulationCancellation cancellation{&request->cancelled};
                cancellation.check();
                preview.begin(request->system, cancellation);
                std::size_t samples = 0;
                bool warned = false;
                while (!preview.isComplete()) {
                    cancellation.check();
                    preview.advance(std::chrono::milliseconds(8), TrajectoryPreview::steps, cancellation);
                    const auto nextSamples = preview.paths.empty() ? 0 : preview.paths.front().size();
                    const bool limited = preview.accuracyLimitReached();
                    if (nextSamples == samples && limited == warned && !preview.isComplete()) continue;
                    samples = nextSamples;
                    warned = limited;
                    auto result = std::make_unique<Result>();
                    result->paths.reserve(preview.paths.size());
                    for (const auto& path : preview.paths) {
                        cancellation.check();
                        result->paths.push_back(path);
                    }
                    result->complete = preview.isComplete();
                    result->accuracyLimited = limited;
                    cancellation.check();
                    publish(request, std::move(result));
                }
            } catch (const SimulationCancelled&) {
                // Discard partially integrated copies and take the newest request.
            } catch (const std::exception& error) {
                auto result = std::make_unique<Result>();
                result->paths.resize(request->system.getBodies().size());
                result->complete = true;
                result->error = error.what();
                publish(request, std::move(result));
            }
        }
    }

public:
    std::vector<std::vector<PredictedPoint>> paths;

    AsyncTrajectoryPreview() : worker([this] { run(); }) {}
    ~AsyncTrajectoryPreview() {
        cancel();
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        wake.notify_one();
        worker.join();
    }
    AsyncTrajectoryPreview(const AsyncTrajectoryPreview&) = delete;
    AsyncTrajectoryPreview& operator=(const AsyncTrajectoryPreview&) = delete;

    void cancel() {
        std::shared_ptr<Request> discarded;
        std::unique_ptr<Result> oldResult;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (current) current->cancelled.store(true);
            current.reset();
            discarded.swap(pending);
            oldResult.swap(published);
        }
        complete = true;
        accuracyLimited = false;
        failure.clear();
        paths.clear();
    }

    void begin(const PlanetSystem& system) {
        cancel();
        paths.resize(system.getBodies().size());
        complete = paths.empty();
        if (complete) return;
        auto request = std::make_shared<Request>(system);
        {
            std::lock_guard<std::mutex> lock(mutex);
            current = request;
            pending = std::move(request);
        }
        wake.notify_one();
    }

    // Report newly consumed paths so projected geometry can be invalidated
    // without comparing or hashing every sample on the UI thread.
    bool advance() {
        std::unique_ptr<Result> result;
        {
            std::unique_lock<std::mutex> lock(mutex, std::try_to_lock);
            if (!lock.owns_lock()) return false;
            result.swap(published);
        }
        if (!result) return false;
        paths = std::move(result->paths);
        complete = result->complete;
        accuracyLimited = result->accuracyLimited;
        failure = std::move(result->error);
        return true;
    }

    bool isComplete() const { return complete; }
    bool accuracyLimitReached() const { return accuracyLimited; }
    const std::string& error() const { return failure; }
    bool hasSamples() const {
        return !paths.empty() && !paths.front().empty();
    }
};
