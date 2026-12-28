#include "simulation_save.hpp"
#include "input_limits.hpp"
#include <nlohmann/json.hpp>
#include <array>
#include <fstream>
#include <cmath>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
using nlohmann::json;
constexpr std::uintmax_t maxFileBytes = 16 * 1024 * 1024;
constexpr int maxNestingLevels = 64;

json readSnapshot(std::istream& input) {
    std::string contents;
    std::array<char, 8192> buffer;
    while (input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = static_cast<std::size_t>(input.gcount());
        // Check bytes actually read as well as the earlier file-size check: a
        // file can grow or be replaced between inspection and opening it.
        if (count > maxFileBytes - contents.size())
            throw std::runtime_error("Save exceeds 16 MiB.");
        contents.append(buffer.data(), count);
    }
    if (input.bad() || !input.eof())
        throw std::runtime_error("Could not read save file.");
    return json::parse(contents, [](int depth, json::parse_event_t event, json&) {
        // Throw rather than returning false, which only discards a value and
        // would still let the parser descend into arbitrarily nested input.
        if ((event == json::parse_event_t::object_start ||
             event == json::parse_event_t::array_start) && depth >= maxNestingLevels)
            throw std::runtime_error("Save exceeds 64 JSON nesting levels.");
        return true;
    });
}

double number(const json& object, const char* key, bool positive = false) {
    const auto& value = object.at(key);
    if (!value.is_number()) throw std::runtime_error("Expected a numeric field.");
    const double result = value.get<double>();
    if (!std::isfinite(result) || (positive && result <= 0))
        throw std::runtime_error("Body values must be finite; mass and radius must be positive.");
    return result;
}

struct Snapshot {
    std::vector<Planet> bodies;
    double elapsed, mass, radius;
    int quarters;
    bool accuracyLimited = false;
};

double bodyNumber(const json& body, const char* key, std::size_t field) {
    const double value = number(body, key);
    if (!InputLimits::valid(field, value))
        throw std::runtime_error(std::string("Invalid body field '") + key + "': " + InputLimits::error(field));
    return value;
}

Snapshot decode(const json& root) {
    const auto& version = root.at("version");
    if (!version.is_number_integer() || (version != 1 && version != 2))
        throw std::runtime_error("Unsupported save version.");
    Snapshot snapshot;
    // Version 1 did not record this diagnostic. Version 2 requires it so a
    // damaged snapshot cannot silently erase a known integration warning.
    if (version == 2 || root.contains("accuracy_limited")) {
        const auto& limited = root.at("accuracy_limited");
        if (!limited.is_boolean()) throw std::runtime_error("Invalid accuracy warning flag.");
        snapshot.accuracyLimited = limited.get<bool>();
    }
    snapshot.elapsed = number(root, "elapsed_seconds");
    const double speed = number(root, "speed_quarters");
    if (snapshot.elapsed < 0 || (speed != 1 && speed != 2 && speed != 4 && speed != 8 && speed != 16))
        throw std::runtime_error("Invalid simulation time or speed.");
    snapshot.quarters = static_cast<int>(speed);
    snapshot.mass = number(root, "launch_mass", true);
    snapshot.radius = number(root, "launch_radius", true);
    if (snapshot.mass < 1 || snapshot.mass > 1e30 || snapshot.radius < 1 || snapshot.radius > 1e9)
        throw std::runtime_error("Launch properties are outside supported bounds.");
    const auto& bodies = root.at("bodies");
    if (!bodies.is_array() || bodies.size() > InputLimits::maxBodies)
        throw std::runtime_error("Save must contain an array of at most " +
            std::to_string(InputLimits::maxBodies) + " bodies.");
    for (const auto& body : bodies) {
        const auto& color = body.at("color");
        if (!color.is_array() || color.size() != 3)
            throw std::runtime_error("Invalid body color.");
        for (const auto& channel : color)
            if (!channel.is_number_integer() || channel < 0 || channel > 255)
                throw std::runtime_error("Invalid body color channel.");
        if (!body.at("name").is_string() || body.at("name").get_ref<const std::string&>().size() > 1024 ||
            !body.at("black_hole").is_boolean())
            throw std::runtime_error("Invalid body name or black hole flag.");
        snapshot.bodies.emplace_back(bodyNumber(body, "x", 0), bodyNumber(body, "y", 1),
            bodyNumber(body, "vx", 2), bodyNumber(body, "vy", 3), bodyNumber(body, "radius", 4),
            bodyNumber(body, "mass", 5), BodyColor(color[0].get<int>(), color[1].get<int>(), color[2].get<int>()),
            body.at("black_hole").get<bool>(), body.at("name").get<std::string>());
    }
    return snapshot;
}
}

bool saveSimulation(const SimulationSession& session, const std::filesystem::path& path,
    std::string& error) {
    auto temporary = path;
    temporary += ".tmp";
    try {
        json root = {{"version", 2}, {"elapsed_seconds", session.elapsedTime()},
            {"accuracy_limited", session.getSystem().accuracyLimitReached()},
            {"speed_quarters", static_cast<int>(session.speed() * 4)},
            {"launch_mass", session.asteroidMass()}, {"launch_radius", session.asteroidRadius()},
            {"bodies", json::array()}};
        for (const auto& body : session.getSystem().getBodies()) {
            const auto color = body.getColor();
            root["bodies"].push_back({{"name", body.storedName()}, {"x", body.getX()}, {"y", body.getY()},
                {"vx", body.getXVelocity()}, {"vy", body.getYVelocity()}, {"mass", body.getMass()},
                {"radius", body.getRadius()}, {"color", {color.r, color.g, color.b}},
                {"black_hole", body.isBlackHole()}});
        }
        decode(root); // Never replace a usable save with a scene we cannot load.
        const auto contents = root.dump(2) + '\n';
        if (contents.size() > maxFileBytes) throw std::runtime_error("Save exceeds 16 MiB.");
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        output.close();
#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Could not replace save file.");
#else
        std::filesystem::rename(temporary, path);
#endif
        error.clear();
        return true;
    } catch (const std::exception& exception) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        error = exception.what();
        return false;
    }
}

bool loadSimulation(SimulationSession& session, const std::filesystem::path& path,
    std::string& error) {
    try {
        if (std::filesystem::file_size(path) > maxFileBytes)
            throw std::runtime_error("Save exceeds 16 MiB.");
        std::ifstream input(path, std::ios::binary);
        if (!input) throw std::runtime_error("Could not open save file.");
        const auto snapshot = decode(readSnapshot(input));
        session.restore(snapshot.bodies, snapshot.elapsed, snapshot.quarters, snapshot.mass, snapshot.radius,
            snapshot.accuracyLimited);
        error.clear();
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
}
