#include "user_data.hpp"
#include "save_slots.hpp"
#include <iostream>
#include <stdexcept>

void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
int main() {
    try {
        const auto base = std::filesystem::temp_directory_path() / "Gravity Sim path checks";
        const auto home = base / "home", local = base / "local", xdg = base / "xdg";
        const auto actual = userDataDirectoryFor(home, local, xdg);
#ifdef _WIN32
        require(actual == local / "GravitySim", "LOCALAPPDATA was ignored");
        require(userDataDirectoryFor(home, "relative", {}) ==
                    home / "AppData" / "Local" / "GravitySim",
                "Invalid local data did not fall back to home");
#elif defined(__APPLE__)
        require(actual == home / "Library" / "Application Support" / "GravitySim",
                "macOS data root incorrect");
#else
        require(actual == xdg / "GravitySim", "XDG data root ignored");
        require(userDataDirectoryFor(home, {}, "relative") ==
                    home / ".local" / "share" / "GravitySim",
                "Relative XDG path accepted");
#endif
        bool rejected = false;
        try {
            userDataDirectoryFor({}, {}, {});
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        require(rejected, "Missing user directory silently used cwd");
        require(saveDataDirectory(base, true, false) == base &&
                    saveDataDirectory(base, false, true) == base,
                "Portable flag/marker ignored");
        require(SaveSlots(base).directory() == base / "saves",
                "Save directory differs from storage root");
        std::cout << "Stable user-data and portable save policy passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
