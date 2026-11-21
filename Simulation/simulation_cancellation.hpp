#pragma once
#include <atomic>
#include <cstddef>

// Cancellation is for disposable forecast copies. An interrupted update may
// leave its private system partway through a step and must not be resumed.
struct SimulationCancelled {};

struct SimulationCancellation {
    const std::atomic<bool>* requested = nullptr;

    void check() const {
        if (requested && requested->load(std::memory_order_relaxed))
            throw SimulationCancelled{};
    }

    void checkEvery(std::size_t index) const {
        if ((index & 255) == 0) check();
    }
};
