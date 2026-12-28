#include "simulation_save.hpp"
#include "input_limits.hpp"
#include "session_test_access.hpp"
#include <array>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}

void checkAccuracySnapshots(const std::filesystem::path& path) {
    PlanetSystem demanding;
    demanding.setBodies({Planet(0, 0, 0, 0, 0.001, 1), Planet(4, 0, 1, 0, 0.001, 1)});
    SimulationSession source(demanding);
    source.advance(20000);
    require(source.getSystem().accuracyLimitReached(),
            "Fixture did not reach the integration limit");
    std::string error;
    require(saveSimulation(source, path, error), "Warned snapshot could not be saved");
    const auto read = [&] {
        std::ifstream input(path, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(input)), {});
    };
    const auto warned = read();
    const auto replace = [](std::string contents, const std::string& from, const std::string& to) {
        const auto start = contents.find(from);
        require(start != std::string::npos, "Accuracy fixture did not match JSON output");
        contents.replace(start, from.size(), to);
        return contents;
    };
    const auto write = [&](const std::string& contents) {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output << contents;
    };
    for (bool fine : {false, true}) {
        SimulationSession loaded(demanding);
        if (loaded.getSystem().usesFineSteps() != fine)
            loaded.toggleFineSteps();
        require(loadSimulation(loaded, path, error) && loaded.getSystem().accuracyLimitReached() &&
                    loaded.getSystem().usesFineSteps() == fine && loaded.isPaused() &&
                    loaded.elapsedTime() == source.elapsedTime(),
                "Loading lost accuracy history or changed integration preference");
        SimulationSessionTestAccess::system(loaded).update(0.001);
        require(loaded.getSystem().accuracyLimitReached(),
                "Safe integration erased loaded warning");
        loaded.reset();
        require(loaded.getSystem().accuracyLimitReached() &&
                    loaded.getSystem().usesFineSteps() == fine,
                "Resetting a warned snapshot erased its history or integration preference");
        require(saveSimulation(loaded, path, error) && loadSimulation(loaded, path, error) &&
                    loaded.getSystem().accuracyLimitReached(),
                "Resaving erased loaded warning");
        write(warned);
    }

    SimulationSession target(demanding);
    target.toggleFineSteps();
    require(loadSimulation(target, path, error), "Could not load warning for rejection checks");
    const auto revision = target.stateRevision();
    const auto baseline = target.getAccuracyBaselineBodies();
    const auto x = target.getSystem().getBodies()[1].getX();
    for (const auto* value : {"null", "0", "1", "\"true\"", "[]", "{}", ""}) {
        write(*value ? replace(warned, "\"accuracy_limited\": true",
                               std::string("\"accuracy_limited\": ") + value)
                     : replace(warned, "\"accuracy_limited\": true,", ""));
        require(!loadSimulation(target, path, error) && !error.empty() &&
                    target.stateRevision() == revision &&
                    target.getSystem().accuracyLimitReached() &&
                    target.getSystem().usesFineSteps() &&
                    target.getAccuracyBaselineBodies() == baseline &&
                    target.getSystem().getBodies()[1].getX() == x &&
                    target.elapsedTime() == source.elapsedTime(),
                "Malformed diagnostic was accepted or changed the live session");
    }

    // Unwarned snapshots clear the previous scene's warning. Old snapshots
    // without the diagnostic remain loadable with the documented false default.
    for (bool legacy : {false, true}) {
        write(warned);
        require(loadSimulation(target, path, error), "Could not restore warned scene");
        auto contents =
            replace(warned, "\"accuracy_limited\": true", "\"accuracy_limited\": false");
        if (legacy) {
            contents = replace(contents, "\"version\": 2", "\"version\": 1");
            contents = replace(contents, "\"accuracy_limited\": false,", "");
        }
        write(contents);
        require(loadSimulation(target, path, error) && !target.getSystem().accuracyLimitReached() &&
                    target.getSystem().usesFineSteps(),
                "Unwarned or legacy load retained a stale warning");
        target.reset();
        require(!target.getSystem().accuracyLimitReached(),
                "Unwarned reset resurrected a stale warning");
    }
}

void checkBodyCountLimit(const std::filesystem::path& path) {
    PlanetSystem initial;
    initial.setBodies(std::vector<Planet>(InputLimits::maxBodies - 1, Planet(0, 0, 0, 0, 1, 1)));
    SimulationSession session(initial);
    session.setPaused(true);
    session.beginLaunch(1e12, 0);
    require(session.pendingLaunch().has_value(), "Last supported launch could not be aimed");
    session.finishLaunch();
    require(session.getSystem().getBodies().size() == InputLimits::maxBodies && session.canUndo(),
            "Last supported launch did not commit");
    session.selectBody(InputLimits::maxBodies - 1);
    const auto revision = session.stateRevision();
    const auto baseline = session.getAccuracyBaselineBodies();
    const auto assertUnchanged = [&] {
        require(session.getSystem().getBodies().size() == InputLimits::maxBodies &&
                    session.getTrails().size() == InputLimits::maxBodies &&
                    session.getTrails().back().count == 1 && session.stateRevision() == revision &&
                    session.getAccuracyBaselineBodies() == baseline && session.isPaused() &&
                    session.elapsedTime() == 0 &&
                    session.selectedBody() == InputLimits::maxBodies - 1 && session.canUndo() &&
                    !session.pendingLaunch() &&
                    session.fileStatus.find(InputLimits::bodyCountError()) != std::string::npos,
                "Rejected full-scene launch changed session state or omitted its limit message");
    };
    session.addAsteroid(2e12, 0);
    assertUnchanged();
    session.beginLaunch(2e12, 0);
    assertUnchanged();
    // Commit must recheck capacity even if a draft bypassed beginLaunch.
    SimulationSessionTestAccess::launch(session) = AsteroidLaunch{2e12, 0};
    session.finishLaunch();
    require(!session.pendingLaunch() &&
                session.getSystem().getBodies().size() == InputLimits::maxBodies &&
                session.getAccuracyBaselineBodies() == baseline,
            "Full-scene launch bypassed the commit guard");
    AsteroidLaunch draft{2e12, 0};
    require(draft.addTo(initial), "Last supported direct draft was rejected");
    require(!draft.addTo(initial) && initial.getBodies().size() == InputLimits::maxBodies,
            "Direct draft exceeded the body limit");
    std::string error;
    require(saveSimulation(session, path, error), "Full supported scene could not be saved");
    require(session.undo() &&
                session.getSystem().getBodies().size() == InputLimits::maxBodies - 1 &&
                !session.canUndo(),
            "Rejected launches consumed undo history");
    require(loadSimulation(session, path, error) &&
                session.getSystem().getBodies().size() == InputLimits::maxBodies,
            "Full supported scene could not be loaded");
    // Oversized saves must still be rejected without replacing the usable file.
    SimulationSessionTestAccess::system(session).addAsteroid(3e12, 0);
    require(!saveSimulation(session, path, error) && !error.empty(), "Oversized scene was saved");
    require(loadSimulation(session, path, error) &&
                session.getSystem().getBodies().size() == InputLimits::maxBodies,
            "Rejected oversized save replaced the existing snapshot");
    const auto loadedRevision = session.stateRevision();
    const auto loadedBaseline = session.getAccuracyBaselineBodies();
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output
            << R"({"version":2,"accuracy_limited":false,"elapsed_seconds":0,"speed_quarters":4, "launch_mass":1e12,"launch_radius":1000,"bodies":[)";
        for (std::size_t i = 0; i <= InputLimits::maxBodies; ++i) {
            if (i)
                output << ',';
            output
                << R"({"name":"","x":0,"y":0,"vx":0,"vy":0,"radius":1,"mass":1,"color":[1,2,3],"black_hole":false})";
        }
        output << "]}";
    }
    require(!loadSimulation(session, path, error) && !error.empty() &&
                session.stateRevision() == loadedRevision &&
                session.getAccuracyBaselineBodies() == loadedBaseline &&
                session.getSystem().getBodies().size() == InputLimits::maxBodies,
            "Oversized snapshot loaded or changed the live scene");
}

int main() {
    // CTest runs in the build directory; keep all fixtures isolated there.
    const auto directory = std::filesystem::current_path() / "simulation-save-fixtures";
    try {
        std::filesystem::create_directories(directory);
        const auto path = directory / "scene.json";
        checkBodyCountLimit(path);
        checkAccuracySnapshots(path);
        {
            PlanetSystem empty;
            SimulationSession launchSession(empty);
            const double outside =
                std::nextafter(InputLimits::maxPosition, std::numeric_limits<double>::infinity());
            launchSession.beginLaunch(outside, 0);
            launchSession.finishLaunch();
            launchSession.beginLaunch(0, 0);
            launchSession.aimLaunch(1e9, 0);
            launchSession.finishLaunch();
            launchSession.addAsteroid(0, outside);
            require(launchSession.getSystem().getBodies().empty(),
                    "Rejected launch added an unsavable body");
            launchSession.beginLaunch(InputLimits::maxPosition, -InputLimits::maxPosition);
            launchSession.aimLaunch(InputLimits::maxVelocity / AsteroidLaunch::speedPerPixel,
                                    InputLimits::maxVelocity / AsteroidLaunch::speedPerPixel);
            launchSession.finishLaunch();
            std::string error;
            require(saveSimulation(launchSession, path, error),
                    "Launch validation left scene unsavable");
            SimulationSession restored(empty);
            require(loadSimulation(restored, path, error) &&
                        restored.getSystem().getBodies().size() == 1 &&
                        restored.getSystem().getBodies()[0].getX() == InputLimits::maxPosition &&
                        restored.getSystem().getBodies()[0].getYVelocity() ==
                            -InputLimits::maxVelocity,
                    "Boundary launch did not round trip after rejected attempts");
        }
        PlanetSystem initial;
        initial.setBodies({Planet(-1.2345678901234567e11, 2e12, 3.141592653589793, -4000, 1234,
                                  1e25, BodyColor(1, 128, 255), true, "Black hole \"A\"\n\\"),
                           Planet(5e12, -6e12, 7, 8, 10, 11, BodyColor(), false, ""),
                           Planet(9e12, 0, 0, 0, 10, 12, BodyColor(), false, "Asteroid 1")});
        SimulationSession source(initial);
        SimulationSessionTestAccess::elapsed(source) = 123456.789;
        source.faster();
        source.setLaunchProperties(5.972e24, 6.371e6);
        source.beginLaunch(1, 2); // Pending launches are not committed bodies.
        std::string error;
        require(saveSimulation(source, path, error), "Save failed");

        PlanetSystem empty;
        SimulationSession loaded(empty);
        loaded.selectBody(99);
        loaded.preferences.following = true;
        loaded.beginLaunch(3, 4);
        const auto revision = loaded.stateRevision();
        require(loadSimulation(loaded, path, error), "Load failed");
        require(loaded.isPaused() && !loaded.pendingLaunch() && !loaded.selectedBody() &&
                    !loaded.preferences.following && loaded.stateRevision() > revision,
                "Load left stale session state");
        require(loaded.elapsedTime() == source.elapsedTime() && loaded.speed() == source.speed() &&
                    loaded.asteroidMass() == source.asteroidMass() &&
                    loaded.asteroidRadius() == source.asteroidRadius(),
                "Session settings did not round trip");
        require(loaded.getSystem().getBodies().size() == 3 && loaded.getTrails().size() == 3,
                "Body or trail count did not round trip");
        for (std::size_t i = 0; i < 3; ++i) {
            const auto& a = source.getSystem().getBodies()[i];
            const auto& b = loaded.getSystem().getBodies()[i];
            require(a.getX() == b.getX() && a.getY() == b.getY() &&
                        a.getXVelocity() == b.getXVelocity() &&
                        a.getYVelocity() == b.getYVelocity() && a.getMass() == b.getMass() &&
                        a.getRadius() == b.getRadius() && a.storedName() == b.storedName() &&
                        a.isBlackHole() == b.isBlackHole() && a.getColor().r == b.getColor().r &&
                        a.getColor().g == b.getColor().g && a.getColor().b == b.getColor().b,
                    "Body properties lost precision or metadata");
            require(loaded.getTrails()[i].count == 1, "Load did not seed trails");
        }
        loaded.addAsteroid(2e13, 0);
        require(loaded.getSystem().getBodies().back().storedName() == "Asteroid 2",
                "Loaded asteroid name reused");
        loaded.reset();
        require(loaded.getSystem().getBodies().size() == 3, "Reset did not use loaded scene");

        // Saving twice must replace an existing file, including on Windows.
        SimulationSessionTestAccess::elapsed(source) = 42;
        require(saveSimulation(source, path, error) && loadSimulation(loaded, path, error) &&
                    loaded.elapsedTime() == 42,
                "Existing save could not be replaced");
        std::ifstream saved(path, std::ios::binary);
        const std::string valid((std::istreambuf_iterator<char>(saved)), {});
        saved.close();

        // Bad physics must not replace a good save.
        SimulationSessionTestAccess::system(source).setBodies({Planet(0, 0, 0, 0, -1, 1)});
        require(!saveSimulation(source, path, error) && !error.empty(), "Invalid scene was saved");
        require(loadSimulation(loaded, path, error) && loaded.elapsedTime() == 42,
                "Failed save destroyed previous file");

        const auto assertRejected = [&](std::string contents) {
            const auto bad = directory / "bad.json";
            {
                std::ofstream output(bad);
                output << contents;
            }
            const auto before = loaded.stateRevision();
            loaded.beginLaunch(10, 20);
            const auto launchRevision = loaded.stateRevision();
            require(!loadSimulation(loaded, bad, error) && !error.empty(), "Invalid file accepted");
            require(loaded.stateRevision() == launchRevision && loaded.pendingLaunch() &&
                        loaded.elapsedTime() == 42 && loaded.getSystem().getBodies().size() == 3 &&
                        launchRevision > before,
                    "Failed load changed live scene");
        };
        assertRejected("{broken");
        assertRejected(valid + " trailing data");
        // Unknown metadata is allowed, but must not bypass parser resource limits.
        const auto withMetadata = [&](const std::string& metadata) {
            return std::string("{\"metadata\":") + metadata + "," + valid.substr(1);
        };
        for (bool objects : {false, true}) {
            const auto nested = [&](int levels) {
                std::string result = "0";
                for (int i = 0; i < levels; ++i)
                    result = objects ? "{\"child\":" + result + "}" : "[" + result + "]";
                return withMetadata(result);
            };
            const auto boundary = directory / "bad.json";
            {
                std::ofstream output(boundary, std::ios::binary | std::ios::trunc);
                output << nested(63); // Root plus 63 containers = 64 levels.
            }
            require(loadSimulation(loaded, boundary, error) && error.empty(),
                    "Supported JSON nesting boundary rejected");
            assertRejected(nested(64));
            require(error.find("nesting") != std::string::npos,
                    "Excessive nesting did not report its limit");
            assertRejected(nested(4096));
        }
        {
            auto contents = valid;
            contents.resize(16 * 1024 * 1024, ' ');
            const auto boundary = directory / "bad.json";
            {
                std::ofstream output(boundary, std::ios::binary | std::ios::trunc);
                output << contents;
            }
            require(loadSimulation(loaded, boundary, error) && error.empty(),
                    "Snapshot at the byte limit rejected");
            assertRejected(contents + ' ');
            require(error.find("16 MiB") != std::string::npos,
                    "Oversized file did not report its limit");
        }
        for (const auto& replacement :
             {std::pair<std::string, std::string>{"\"version\": 2", "\"version\": 99"},
              {"\"mass\": 1e+25", "\"mass\": -1"},
              {"\"elapsed_seconds\": 42.0", "\"elapsed_seconds\": -1"},
              {"\"speed_quarters\": 8", "\"speed_quarters\": 3"},
              {"\"black_hole\": true", "\"black_hole\": 1"},
              {"\"radius\": 1234.0", "\"radius\": 1e999"}}) {
            auto corrupted = valid;
            const auto position = corrupted.find(replacement.first);
            require(position != std::string::npos, "Corruption fixture did not match JSON output");
            corrupted.replace(position, replacement.first.size(), replacement.second);
            assertRejected(corrupted);
        }
        require(!loadSimulation(loaded, directory / "missing.json", error),
                "Missing file accepted");
        require(!saveSimulation(loaded, directory / "missing" / "scene.json", error),
                "Unwritable destination reported success");

        // Exercise every snapshot field at and immediately outside its bounds.
        const std::array<const char*, 6> keys = {"x", "y", "vx", "vy", "radius", "mass"};
        const std::array<double, 6> lower = {-InputLimits::maxPosition, -InputLimits::maxPosition,
                                             -InputLimits::maxVelocity, -InputLimits::maxVelocity,
                                             InputLimits::minRadius,    InputLimits::minMass};
        const std::array<double, 6> upper = {InputLimits::maxPosition, InputLimits::maxPosition,
                                             InputLimits::maxVelocity, InputLimits::maxVelocity,
                                             InputLimits::maxRadius,   InputLimits::maxMass};
        const auto makeBody = [](const std::array<double, 6>& values) {
            return Planet(values[0], values[1], values[2], values[3], values[4], values[5]);
        };
        const auto replaceField = [&](const char* key, double value) {
            auto contents = valid;
            const auto marker = std::string("\"") + key + "\": ";
            const auto start = contents.find(marker);
            require(start != std::string::npos, "Missing numeric fixture field");
            const auto valueStart = start + marker.size();
            const auto end = contents.find_first_of(",\r\n}", valueStart);
            std::ostringstream formatted;
            formatted << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
            contents.replace(valueStart, end - valueStart, formatted.str());
            return contents;
        };
        for (std::size_t field = 0; field < keys.size(); ++field) {
            for (const double outside :
                 {std::nextafter(lower[field], -std::numeric_limits<double>::infinity()),
                  std::nextafter(upper[field], std::numeric_limits<double>::infinity()), 1e308,
                  -1e308}) {
                assertRejected(replaceField(keys[field], outside));
                auto values = std::array<double, 6>{0, 0, 0, 0, 1, 1};
                values[field] = outside;
                SimulationSessionTestAccess::system(source).setBodies({makeBody(values)});
                require(!saveSimulation(source, path, error), "Out-of-range scene was saved");
                std::ifstream preserved(path, std::ios::binary);
                require(std::string((std::istreambuf_iterator<char>(preserved)), {}) == valid,
                        "Rejected save changed the previous snapshot");
            }
        }
        for (const auto& boundary : {lower, upper}) {
            SimulationSessionTestAccess::system(source).setBodies({makeBody(boundary)});
            require(saveSimulation(source, path, error) && loadSimulation(loaded, path, error),
                    "Inclusive snapshot limits did not round trip");
            const auto& body = loaded.getSystem().getBodies().front();
            require(body.getX() == boundary[0] && body.getY() == boundary[1] &&
                        body.getXVelocity() == boundary[2] && body.getYVelocity() == boundary[3] &&
                        body.getRadius() == boundary[4] && body.getMass() == boundary[5],
                    "Snapshot boundary values changed");
        }
        SimulationSession blank(empty);
        require(saveSimulation(blank, path, error) && loadSimulation(loaded, path, error) &&
                    loaded.getSystem().getBodies().empty() && loaded.getTrails().empty(),
                "Empty scene did not round trip");
        // Only remove known fixture files, never recursively delete a computed directory.
        std::filesystem::remove(path);
        std::filesystem::remove(directory / "bad.json");
        std::filesystem::remove(directory);
        std::cout
            << "Save/load round trips, replacement, validation and session restoration passed.\n";
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n';
        return 1;
    }
}
