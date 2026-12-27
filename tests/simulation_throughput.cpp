#include "simulation_throughput.hpp"
#include <iostream>
#include <stdexcept>

void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
int main() {
    try {
        SimulationThroughput stats;
        stats.observe(0, 0, 1, true);
        // Half a simulated day across 500 ms: include frames with no worker result.
        stats.observe(250, 0, 1, true);
        stats.observe(250, 43200, 1, true);
        require(stats.daysPerSecond == 1, "Throughput omitted waiting frames");
        stats.observe(500, 43200, 1, true);
        require(stats.daysPerSecond == 0, "Stalled worker retained old throughput");
        stats.observe(500, 86400, 1, false);
        require(stats.daysPerSecond == 0, "Paused step was counted as playback");
        stats.observe(500, 86400, 1, true);
        stats.observe(500, 172800, 1, true);
        require(stats.daysPerSecond == 2, "Resume accumulated paused time");
        stats.observe(500, 172800, 2, true);
        require(stats.daysPerSecond == 0, "New experiment retained old throughput");
        stats.observe(500, 0, 2, true);
        require(stats.daysPerSecond == 0, "Time reversal produced negative throughput");
        std::cout << "Committed simulation throughput and interval resets passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
