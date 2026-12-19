#include "session_test_access.hpp"
#include "save_slots.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
int main() {
    const auto root = std::filesystem::current_path() / ("save-slots-fixtures-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        SaveSlots slots(root);
        std::string error;
        require(slots.list(error).empty() && error.empty(), "Missing directory should be empty");
        for (const auto* name : {"", "../escape", "a/b", "a\\b", "a:b", " leading", "trailing ", ".", "CON."})
            require(!SaveSlots::validName(name), "Invalid slot name accepted");
        require(!SaveSlots::validName(std::string(33, 'a')), "Overlong name accepted");
        require(SaveSlots::validName("CON") && SaveSlots::validName("Earth flyby-2_test"),
            "Valid portable name rejected");
        require(slots.pathFor("CON").filename() == "slot-CON.json", "Reserved name not prefixed");
        PlanetSystem system;
        system.setBodies({Planet(0, 0, 0, 0, 1, 1)});
        SimulationSession session(system);
        using Result = SaveSlots::SaveResult;
        require(slots.save(session, "../escape", false, error) == Result::Failed,
            "Save allowed path traversal");
        require(slots.save(session, "B", false, error) == Result::Saved, "First slot failed");
        SimulationSessionTestAccess::elapsed(session) = 50;
        require(slots.save(session, "A", false, error) == Result::Saved, "Second slot failed");
        auto entries = slots.list(error);
        require(entries.size() == 2 && entries[0].name == "A" && entries[1].name == "B",
            "Named slots not sorted or preserved independently");
        require(slots.save(session, "B", false, error) == Result::NeedsOverwrite,
            "Existing save overwritten without confirmation");
        SimulationSession loaded(system);
        require(loadSimulation(loaded, slots.pathFor("B"), error) && loaded.elapsedTime() == 0,
            "Unconfirmed overwrite modified snapshot");
        require(slots.save(session, "B", true, error) == Result::Saved, "Confirmed overwrite failed");
        require(loadSimulation(loaded, slots.pathFor("B"), error) && loaded.elapsedTime() == 50,
            "Confirmed overwrite did not replace snapshot");
        require(saveSimulation(session, root / "simulation.json", error), "Legacy fixture failed");
        std::ofstream(root / "saves" / "unrelated.json") << "{}";
        std::ofstream(root / "saves" / "slot-A.json.tmp") << "partial";
        entries = slots.list(error);
        require(entries.size() == 3 && entries.back().path == root / "simulation.json",
            "Legacy save missing or unrelated files listed");
        std::ofstream(slots.pathFor("broken")) << "invalid JSON";
        const auto revision = loaded.stateRevision();
        require(!loadSimulation(loaded, slots.pathFor("broken"), error) &&
            loaded.stateRevision() == revision && loaded.elapsedTime() == 50,
            "Failed slot load changed current session");
        const auto blocked = root / "blocked";
        std::filesystem::create_directories(blocked);
        std::ofstream(blocked / "saves") << "not a directory";
        require(SaveSlots(blocked).save(session, "A", false, error) == Result::Failed && !error.empty(),
            "Filesystem failure not reported");
        std::filesystem::remove_all(root);
        std::cout << "Named save slot checks passed\n";
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n';
        return 1;
    }
}
