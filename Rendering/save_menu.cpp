#include "save_menu.hpp"
#include "menu_cache.hpp"
#include "save_dialog.hpp"

bool showSaveMenu(sf::RenderWindow& window, const sf::Font& font, SimulationSession& session,
                  bool saving, const std::filesystem::path& saveRoot) {
    using namespace SaveDialogLayout;
    SaveDialogController controller(session, saving, saveRoot);
    auto& storage = controller.storage;
    auto& error = controller.error;
    auto& name = controller.name;
    auto& slots = controller.slots;
    auto& selected = controller.selected;
    auto& confirming = controller.confirming;
    MenuCache cache;
    return runDialog(window, controller, [&] {
        cache.beginFrame();
        window.clear(sf::Color(12, 18, 29));
        cache.label(window, font, saving ? "Save experiment" : "Load experiment", {40, 25}, 32);
        cache.label(window, font, "Simulation is held while this menu is open.", {40, 72}, 17);
        auto location = storage.directory().u8string();
        if (location.size() > 100)
            location = location.substr(0, 47) + "..." + location.substr(location.size() - 50);
        cache.label(window, font, "Folder: " + location, {40, 96}, 12);
        if (saving) {
            cache.button(window, font, nameRect,
                         name.empty() ? "Type an experiment name..." : name + " |", true);
            cache.label(window, font, "Name: letters, numbers, spaces, - or _ (32 characters max)",
                        {40, 171}, 15);
        } else {
            cache.label(window, font, "Select a snapshot. Loading pauses the simulation.",
                        {40, 125}, 19);
            cache.label(window, font, "Up / Down: select  |  Enter: load  |  Esc: cancel",
                        {40, 165}, 16);
        }
        const auto start = selected / pageSize * pageSize;
        if (slots.empty())
            cache.label(window, font, "No saved experiments yet.", {40, 220});
        for (std::size_t i = start; i < std::min(start + pageSize, slots.size()); ++i)
            cache.button(window, font, rowRect(i - start), slots[i].name, selected == i);
        std::string message =
            confirming ? "This name already exists. Confirm overwrite or press Esc." : error;
        // Keep filesystem/JSON errors within the fixed menu width.
        if (message.size() > 85)
            message = message.substr(0, 82) + "...";
        cache.label(window, font, message, {40, 478}, 15, sf::Color(255, 180, 130));
        cache.button(window, font, backRect, "Cancel");
        cache.button(window, font, previousRect, "Previous");
        cache.button(window, font, nextRect, "Next");
        cache.button(window, font, actionRect,
                     saving ? (confirming ? "Confirm overwrite" : "Save") : "Load", true);
        cache.label(
            window, font,
            "Page " + std::to_string(selected / pageSize + 1) + " / " +
                std::to_string(std::max(std::size_t(1), (slots.size() + pageSize - 1) / pageSize)) +
                "  |  PgUp / PgDn  |  Esc: cancel  |  Enter: " + (saving ? "save" : "load"),
            {40, 577}, 14);
    });
}
