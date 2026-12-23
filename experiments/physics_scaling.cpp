#include "async_trajectory_preview.hpp"
#include "input_limits.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
using Clock = std::chrono::steady_clock;

struct Options {
    std::vector<std::size_t> counts{100, 1000, 3000};
    int steps = 12;
    int runs = 3;
    int days = 1;
    int timeoutSeconds = 120;
    bool approximate = false;
};

int positiveInteger(const std::string& text, int maximum) {
    if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos)
        throw std::runtime_error("Expected a positive integer: " + text);
    const auto value = std::stoull(text);
    if (value == 0 || value > static_cast<unsigned long long>(maximum))
        throw std::runtime_error("Value must be between 1 and " + std::to_string(maximum) + ": " + text);
    return static_cast<int>(value);
}

Options parseOptions(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (i + 1 == argc) throw std::runtime_error("Missing value for " + flag);
        const std::string value = argv[++i];
        if (flag == "--counts") {
            options.counts.clear();
            std::istringstream input(value);
            std::string count;
            if (value.empty() || value.back() == ',') throw std::runtime_error("Empty body count.");
            while (std::getline(input, count, ','))
                options.counts.push_back(positiveInteger(count, static_cast<int>(InputLimits::maxBodies)));
        } else if (flag == "--steps") options.steps = positiveInteger(value, 100000);
        else if (flag == "--runs") options.runs = positiveInteger(value, 30);
        else if (flag == "--days") options.days = positiveInteger(value, TrajectoryPreview::days);
        else if (flag == "--timeout-seconds") options.timeoutSeconds = positiveInteger(value, 3600);
        else if (flag == "--solver") {
            if (value != "exact" && value != "tree") throw std::runtime_error("Solver must be exact or tree.");
            options.approximate = value == "tree";
        } else throw std::runtime_error("Unknown option: " + flag);
    }
    return options;
}

PlanetSystem orbitalDisk(std::size_t count, bool approximate) {
    // Fixed solar-mass primary and low-mass orbiters. Golden-angle spacing and
    // fixed radial extent avoid random seeds and changing the system's size.
    std::vector<Planet> bodies;
    bodies.reserve(count);
    bodies.emplace_back(0, 0, 0, 0, 6.957e8, 1.9885e30);
    const double goldenAngle = std::acos(-1.0) * (3 - std::sqrt(5.0));
    for (std::size_t i = 1; i < count; ++i) {
        const double radius = 1e11 + 9e11 * static_cast<double>(i) / count;
        const double angle = i * goldenAngle;
        const double speed = std::sqrt(G * bodies.front().getMass() / radius);
        bodies.emplace_back(radius * std::cos(angle), radius * std::sin(angle),
            -speed * std::sin(angle), speed * std::cos(angle), 1000, 1e12);
    }
    PlanetSystem system;
    system.setApproximateGravity(approximate);
    system.setBodies(std::move(bodies));
    if (!system.update(0).empty()) throw std::runtime_error("Benchmark scene contains overlaps.");
    return system; // Start with a valid acceleration cache, as steady playback does.
}

double milliseconds(Clock::duration duration) {
    return std::chrono::duration<double, std::milli>(duration).count();
}

struct Sample {
    double totalMs = 0;
    double firstSampleMs = 0;
    std::size_t points = 0;
    long double checksum = 0;
};

Sample integrate(const PlanetSystem& initial, const Options& options) {
    auto system = initial; // Copy/setup is outside the integration timer.
    const auto start = Clock::now();
    const auto deadline = start + std::chrono::seconds(options.timeoutSeconds);
    for (int step = 0; step < options.steps; ++step) {
        if (Clock::now() >= deadline) throw std::runtime_error("Integration timed out.");
        if (!system.update(PHYSICS_STEP_SECONDS).empty())
            throw std::runtime_error("Benchmark integration unexpectedly merged bodies.");
    }
    Sample sample;
    sample.totalMs = milliseconds(Clock::now() - start);
    if (system.accuracyLimitReached()) throw std::runtime_error("Integration reached its accuracy limit.");
    for (const auto& body : system.getBodies())
        sample.checksum += static_cast<long double>(body.getX()) + body.getY() + body.getXVelocity() + body.getYVelocity();
    return sample;
}

Sample forecast(AsyncTrajectoryPreview& worker, const PlanetSystem& initial,
    const Options& options, bool selectedOnly) {
    Sample sample;
    bool receivedSample = false;
    const auto start = Clock::now();
    const auto deadline = start + std::chrono::seconds(options.timeoutSeconds);
    // Track an orbiter (or the primary for a one-body smoke run).
    worker.begin(initial, options.days, selectedOnly ? std::optional<std::size_t>(initial.getBodies().size() - 1)
        : std::nullopt);
    while (!worker.isComplete()) {
        worker.advance();
        const auto now = Clock::now();
        if (!receivedSample && worker.hasSamples()) {
            sample.firstSampleMs = milliseconds(now - start);
            receivedSample = true;
        }
        if (now >= deadline) {
            worker.cancel();
            throw std::runtime_error("Forecast timed out; reduce the body count/horizon or raise --timeout-seconds.");
        }
        if (!worker.isComplete()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    sample.totalMs = milliseconds(Clock::now() - start);
    if (!worker.error().empty()) throw std::runtime_error("Forecast failed: " + worker.error());
    if (worker.accuracyLimitReached()) throw std::runtime_error("Forecast reached its accuracy limit.");
    // Each path samples every 12 half-hour steps: four samples per forecast day.
    const std::size_t samplesPerPath = options.days * 4;
    for (std::size_t i = 0; i < worker.paths.size(); ++i) {
        const auto& path = worker.paths[i];
        const auto expected = !selectedOnly || i + 1 == worker.paths.size() ? samplesPerPath : 0;
        if (path.size() != expected) throw std::runtime_error("Forecast sample count changed.");
        sample.points += path.size();
        for (const auto& point : path) sample.checksum += static_cast<long double>(point.x) + point.y;
    }
    if (!receivedSample) throw std::runtime_error("Forecast completed without samples.");
    return sample;
}

double median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    const auto middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}

template <typename Measure>
void report(std::size_t count, const char* workload, int steps, int days, const Options& options, Measure measure) {
    const auto warmup = measure();
    std::vector<double> total, first;
    for (int run = 0; run < options.runs; ++run) {
        const auto sample = measure();
        if (!std::isfinite(sample.checksum) || sample.checksum != warmup.checksum || sample.points != warmup.points)
            throw std::runtime_error("Repeated benchmark runs produced different results.");
        total.push_back(sample.totalMs);
        first.push_back(sample.firstSampleMs);
    }
    std::cout << count << ',' << workload << ',' << steps << ',' << days << ',' << options.runs << ','
        << *std::min_element(total.begin(), total.end()) << ',' << median(total) << ','
        << *std::max_element(total.begin(), total.end()) << ',' << median(total) / steps << ',';
    if (days) std::cout << median(first);
    std::cout << ',' << warmup.points << ',' << std::setprecision(17) << warmup.checksum
        << std::setprecision(6) << ',' << (options.approximate ? "tree" : "exact") << std::endl;
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--help") {
        std::cout << "Usage: physics_scaling_benchmark [--counts 100,1000,3000] [--steps 12] [--runs 3]\n"
            "       [--days 1] [--timeout-seconds 120] [--solver exact|tree]\n"
            "CSV goes to stdout; compiler/build metadata and progress go to stderr.\n";
        return 0;
    }
    try {
        const auto options = parseOptions(argc, argv);
        std::cerr << "compiler=" << SIM_BENCHMARK_COMPILER << "; configuration=" << SIM_BENCHMARK_CONFIG
            << "; sanitizers=" << SIM_BENCHMARK_SANITIZERS << "; pointer_bits=" << sizeof(void*) * 8
            << "; scenario=orbital_disk; step_seconds=" << PHYSICS_STEP_SECONDS
            << "; warmup_runs=1; forecast_poll_ms=1; solver=" << (options.approximate ? "tree" : "exact")
            << "; opening_angle=" << BARNES_HUT_THETA << '\n';
        std::cout << "bodies,workload,steps,horizon_days,runs,min_ms,median_ms,max_ms,median_ms_per_step,"
            "median_first_sample_ms,recorded_points,checksum,solver\n";
        for (const auto count : options.counts) {
            std::cerr << "Benchmarking " << count << " bodies...\n";
            const auto initial = orbitalDisk(count, options.approximate);
            AsyncTrajectoryPreview worker;
            report(count, "integration", options.steps, 0, options, [&] { return integrate(initial, options); });
            const int forecastSteps = static_cast<int>(options.days * 86400 / PHYSICS_STEP_SECONDS);
            report(count, "forecast_all", forecastSteps, options.days, options,
                [&] { return forecast(worker, initial, options, false); });
            report(count, "forecast_selected", forecastSteps, options.days, options,
                [&] { return forecast(worker, initial, options, true); });
        }
    } catch (const std::exception& error) {
        std::cerr << "Benchmark failed: " << error.what() << '\n';
        return 1;
    }
}
