#pragma once
#include "simulation_save.hpp"
#include "user_data.hpp"
#include <algorithm>
#include <stdexcept>

struct SaveSlot {
    std::string name;
    std::filesystem::path path;
};

// Named snapshots live under saves/; the old quick-save remains loadable.
class SaveSlots {
    std::filesystem::path root;

  public:
    explicit SaveSlots(std::filesystem::path directory = userDataDirectory())
        : root(std::move(directory)) {}
    std::filesystem::path directory() const { return root / "saves"; }

    static bool validName(const std::string& name) {
        if (name.empty() || name.size() > 32 || name.front() == ' ' || name.back() == ' ')
            return false;
        for (unsigned char c : name)
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == ' ' || c == '-' || c == '_'))
                return false;
        return true;
    }

    std::filesystem::path pathFor(const std::string& name) const {
        if (!validName(name))
            throw std::invalid_argument(
                "Use 1-32 letters, numbers, spaces, - or _; no outer spaces.");
        // Prefix also makes names such as CON safe on Windows.
        return root / "saves" / ("slot-" + name + ".json");
    }

    std::vector<SaveSlot> list(std::string& error, bool includeLegacy = true) const {
        std::vector<SaveSlot> slots;
        try {
            const auto directory = root / "saves";
            if (std::filesystem::exists(directory)) {
                for (const auto& entry : std::filesystem::directory_iterator(directory)) {
                    if (!entry.is_regular_file() || entry.path().extension() != ".json")
                        continue;
                    const auto stem = entry.path().stem().string();
                    if (stem.rfind("slot-", 0) != 0 || !validName(stem.substr(5)))
                        continue;
                    slots.push_back({stem.substr(5), entry.path()});
                }
            }
            std::sort(slots.begin(), slots.end(),
                      [](const auto& a, const auto& b) { return a.name < b.name; });
            if (includeLegacy && std::filesystem::is_regular_file(root / "simulation.json"))
                slots.push_back({"Legacy quick-save", root / "simulation.json"});
            error.clear();
        } catch (const std::exception& exception) {
            error = exception.what();
        }
        return slots;
    }

    enum class SaveResult { Saved, NeedsOverwrite, Failed };
    SaveResult save(const SimulationSession& session, const std::string& name, bool overwrite,
                    std::string& error) const {
        try {
            const auto path = pathFor(name);
            if (std::filesystem::exists(path) && !overwrite) {
                error.clear();
                return SaveResult::NeedsOverwrite;
            }
            std::filesystem::create_directories(path.parent_path());
            return saveSimulation(session, path, error) ? SaveResult::Saved : SaveResult::Failed;
        } catch (const std::exception& exception) {
            error = exception.what();
            return SaveResult::Failed;
        }
    }
};
