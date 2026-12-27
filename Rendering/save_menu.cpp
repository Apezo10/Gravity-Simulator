#include "save_menu.hpp"
#include "save_slots.hpp"
#include "menu_cache.hpp"

namespace {
constexpr std::size_t pageSize = 6;
const sf::FloatRect nameRect({40, 120}, {720, 44});
const sf::FloatRect backRect({40, 520}, {140, 44});
const sf::FloatRect previousRect({200, 520}, {110, 44});
const sf::FloatRect nextRect({330, 520}, {110, 44});
const sf::FloatRect actionRect({470, 520}, {290, 44});
sf::FloatRect rowRect(std::size_t row) {
    return {{40, 205.f + static_cast<float>(row) * 44}, {720, 36}};
}
void resize(sf::RenderWindow& window) {
    const auto size = window.getSize();
    if (!size.x || !size.y) return;
    sf::View view(sf::FloatRect({0, 0}, {800, 600}));
    const float scale = std::min(size.x / 800.f, size.y / 600.f);
    const sf::Vector2f fraction(800 * scale / size.x, 600 * scale / size.y);
    view.setViewport(sf::FloatRect({(1 - fraction.x) / 2, (1 - fraction.y) / 2}, fraction));
    window.setView(view);
}
}

bool showSaveMenu(sf::RenderWindow& window, const sf::Font& font,
    SimulationSession& session, bool saving, const std::filesystem::path& saveRoot) {
    SaveSlots storage(saveRoot);
    std::string error, name;
    auto slots = storage.list(error);
    std::size_t selected = 0;
    bool replaceName = true, confirming = false;
    MenuCache cache;
    resize(window);

    const auto choose = [&](std::size_t index) {
        selected = index;
        if (saving) name = slots[index].name;
        replaceName = true;
        confirming = false;
        error.clear();
    };
    // 0 = stay, 1 = saved, 2 = loaded.
    const auto activate = [&]() {
        if (saving) {
            const auto result = storage.save(session, name, confirming, error);
            if (result == SaveSlots::SaveResult::NeedsOverwrite) {
                confirming = true;
                return 0;
            }
            confirming = false;
            if (result != SaveSlots::SaveResult::Saved) return 0;
            session.fileStatus = "Saved: " + name;
            return 1;
        }
        if (slots.empty()) { error = "No saved experiments yet."; return 0; }
        if (!loadSimulation(session, slots[selected].path, error)) return 0;
        session.fileStatus = "Loaded: " + slots[selected].name + " (paused)";
        return 2;
    };

    while (window.isOpen()) {
        while (const auto event = window.pollEvent()) {
            if (event->is<sf::Event::Closed>()) { window.close(); return false; }
            if (event->is<sf::Event::Resized>()) resize(window);
            if (const auto* key = event->getIf<sf::Event::KeyPressed>()) {
                if (key->code == sf::Keyboard::Key::Escape) {
                    if (confirming) confirming = false;
                    else return false;
                }
                if (key->code == sf::Keyboard::Key::Enter) {
                    const int result = activate();
                    if (result) return result == 2;
                }
                if (!slots.empty()) {
                    if (key->code == sf::Keyboard::Key::Down) choose((selected + 1) % slots.size());
                    if (key->code == sf::Keyboard::Key::Up) choose((selected + slots.size() - 1) % slots.size());
                }
            }
            if (saving) {
                if (const auto* text = event->getIf<sf::Event::TextEntered>()) {
                    if (text->unicode == 8 || (text->unicode >= 32 && text->unicode < 127)) {
                        if (replaceName) name.clear();
                        replaceName = false;
                        confirming = false;
                        error.clear();
                        if (text->unicode == 8) { if (!name.empty()) name.pop_back(); }
                        else if (name.size() < 32) name += static_cast<char>(text->unicode);
                    }
                }
            }
            if (const auto* mouse = event->getIf<sf::Event::MouseButtonPressed>()) {
                if (mouse->button != sf::Mouse::Button::Left) continue;
                const auto point = window.mapPixelToCoords(mouse->position);
                if (backRect.contains(point)) return false;
                if (saving && nameRect.contains(point)) { replaceName = true; confirming = false; }
                const auto start = selected / pageSize * pageSize;
                if (previousRect.contains(point) && start >= pageSize) choose(start - pageSize);
                if (nextRect.contains(point) && start + pageSize < slots.size()) choose(start + pageSize);
                for (std::size_t i = start; i < std::min(start + pageSize, slots.size()); ++i)
                    if (rowRect(i - start).contains(point)) choose(i);
                if (actionRect.contains(point)) {
                    const int result = activate();
                    if (result) return result == 2;
                }
            }
        }

        cache.beginFrame();
        window.clear(sf::Color(12, 18, 29));
        cache.label(window, font, saving ? "Save experiment" : "Load experiment", {40, 25}, 32);
        cache.label(window, font, "Simulation is held while this menu is open.", {40, 72}, 17);
        auto location = storage.directory().u8string();
        if (location.size() > 100) location = location.substr(0, 47) + "..." + location.substr(location.size() - 50);
        cache.label(window, font, "Folder: " + location, {40, 96}, 12);
        if (saving) {
            cache.button(window, font, nameRect, name.empty() ? "Type an experiment name..." : name + " |", true);
            cache.label(window, font, "Name: letters, numbers, spaces, - or _ (32 characters max)", {40, 171}, 15);
        } else {
            cache.label(window, font, "Select a snapshot. Loading pauses the simulation.", {40, 125}, 19);
            cache.label(window, font, "Up / Down: select  |  Enter: load  |  Esc: cancel", {40, 165}, 16);
        }
        const auto start = selected / pageSize * pageSize;
        if (slots.empty()) cache.label(window, font, "No saved experiments yet.", {40, 220});
        for (std::size_t i = start; i < std::min(start + pageSize, slots.size()); ++i)
            cache.button(window, font, rowRect(i - start), slots[i].name, selected == i);
        std::string message = confirming ? "This name already exists. Confirm overwrite or press Esc." : error;
        // Keep filesystem/JSON errors within the fixed menu width.
        if (message.size() > 85) message = message.substr(0, 82) + "...";
        cache.label(window, font, message, {40, 478}, 15, sf::Color(255, 180, 130));
        cache.button(window, font, backRect, "Cancel");
        cache.button(window, font, previousRect, "Previous");
        cache.button(window, font, nextRect, "Next");
        cache.button(window, font, actionRect, saving ? (confirming ? "Confirm overwrite" : "Save") : "Load", true);
        cache.label(window, font, "Page " + std::to_string(selected / pageSize + 1) + " / " +
            std::to_string(std::max(std::size_t(1), (slots.size() + pageSize - 1) / pageSize)) +
            "  |  Esc: cancel  |  Enter: " + (saving ? "save" : "load"), {40, 577}, 14);
        window.display();
    }
    return false;
}
