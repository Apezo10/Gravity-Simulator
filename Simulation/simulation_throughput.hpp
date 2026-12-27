#pragma once
#include <cmath>
#include <cstdint>

// Measure committed simulation time, including frames spent waiting for workers.
class SimulationThroughput {
    bool active = false;
    std::uint64_t interval = 0;
    double lastTime = 0, wallMs = 0, simulatedSeconds = 0;

  public:
    double daysPerSecond = 0;
    void observe(double frameMs, double elapsed, std::uint64_t conservationInterval, bool running) {
        if (!running || !active || interval != conservationInterval || elapsed < lastTime ||
            !std::isfinite(frameMs) || frameMs < 0 || !std::isfinite(elapsed)) {
            active = running;
            interval = conservationInterval;
            lastTime = elapsed;
            wallMs = simulatedSeconds = daysPerSecond = 0;
            return;
        }
        wallMs += frameMs;
        simulatedSeconds += elapsed - lastTime;
        lastTime = elapsed;
        if (wallMs >= 500) {
            daysPerSecond = simulatedSeconds / 86400.0 * 1000.0 / wallMs;
            wallMs = simulatedSeconds = 0;
        }
    }
};
