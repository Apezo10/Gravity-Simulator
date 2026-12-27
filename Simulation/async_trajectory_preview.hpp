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
        int days;
        std::optional<std::size_t> trackedBody;
        std::atomic<bool> cancelled{false};
        Request(const PlanetSystem& source, int horizonDays, std::optional<std::size_t> tracked)
            : system(source), days(horizonDays), trackedBody(tracked) {}
    };
    struct Result {
        struct PathSamples {
            std::size_t index;
            std::vector<PredictedPoint> points;
        };
        std::vector<PathSamples> paths;
        bool complete = false;
        bool accuracyLimited = false;
        double progress = 0;
        std::string error;
    };

    std::mutex mutex;
    std::condition_variable wake;
    bool stopping = false;
    std::shared_ptr<Request> current, pending;
    // Each chunk contains only new samples. Keep every accepted chunk until
    // consumed, so a slow UI cannot lose points when the worker publishes again.
    std::vector<std::unique_ptr<Result>> published;
    bool complete = true;
    bool accuracyLimited = false;
    double progress = 0;
    std::string failure;
    // Declared last so all worker state exists before the thread starts.
    std::thread worker;

    void publish(const std::shared_ptr<Request>& request, std::unique_ptr<Result> result) {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (current != request || request->cancelled.load())
                return;
            published.push_back(std::move(result));
        }
    }

    void run() {
        TrajectoryPreview preview;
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
                cancellation.check();
                preview.begin(request->system, cancellation, request->days, request->trackedBody);
                std::size_t samples = 0;
                bool warned = false;
                double previousProgress = -1;
                while (!preview.isComplete()) {
                    cancellation.check();
                    preview.advance(std::chrono::milliseconds(8), TrajectoryPreview::steps,
                                    cancellation);
                    const auto nextSamples = preview.sampleCount();
                    const bool limited = preview.accuracyLimitReached();
                    const double nextProgress = preview.completionFraction();
                    if (nextProgress == previousProgress && limited == warned &&
                        !preview.isComplete())
                        continue;
                    previousProgress = nextProgress;
                    warned = limited;
                    auto result = std::make_unique<Result>();
                    result->paths.reserve(request->trackedBody ? 1 : preview.paths.size());
                    for (std::size_t i = 0; i < preview.paths.size(); ++i) {
                        cancellation.check();
                        const auto& path = preview.paths[i];
                        const auto first = std::min(samples, path.size());
                        if (first < path.size())
                            result->paths.push_back({i, {path.begin() + first, path.end()}});
                    }
                    result->complete = preview.isComplete();
                    result->accuracyLimited = limited;
                    result->progress = nextProgress;
                    cancellation.check();
                    publish(request, std::move(result));
                    samples = nextSamples;
                }
            } catch (const SimulationCancelled&) {
                // Discard partially integrated copies and take the newest request.
            } catch (const std::exception& error) {
                auto result = std::make_unique<Result>();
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
        std::vector<std::unique_ptr<Result>> oldResults;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (current)
                current->cancelled.store(true);
            current.reset();
            discarded.swap(pending);
            oldResults.swap(published);
        }
        complete = true;
        accuracyLimited = false;
        progress = 0;
        failure.clear();
        paths.clear();
    }

    void begin(const PlanetSystem& system, int horizonDays = TrajectoryPreview::days,
               std::optional<std::size_t> trackedBody = std::nullopt) {
        cancel();
        paths.resize(system.getBodies().size());
        complete = paths.empty();
        if (complete)
            progress = 1;
        if (complete)
            return;
        auto request = std::make_shared<Request>(system, horizonDays, trackedBody);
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
        std::vector<std::unique_ptr<Result>> results;
        {
            std::unique_lock<std::mutex> lock(mutex, std::try_to_lock);
            if (!lock.owns_lock())
                return false;
            results.swap(published);
        }
        if (results.empty())
            return false;
        bool geometryChanged = false;
        // Append outside the shared lock. Already-visible samples stay in place
        // and are never copied back through the worker mailbox.
        for (auto& result : results) {
            for (auto& chunk : result->paths) {
                geometryChanged = geometryChanged || !chunk.points.empty();
                auto& path = paths[chunk.index];
                path.insert(path.end(), chunk.points.begin(), chunk.points.end());
            }
            complete = result->complete;
            accuracyLimited = result->accuracyLimited;
            progress = result->progress;
            failure = std::move(result->error);
        }
        return geometryChanged;
    }

    bool isComplete() const { return complete; }
    double completionFraction() const { return progress; }
    bool accuracyLimitReached() const { return accuracyLimited; }
    const std::string& error() const { return failure; }
    bool hasSamples() const {
        for (const auto& path : paths)
            if (!path.empty())
                return true;
        return false;
    }
};
