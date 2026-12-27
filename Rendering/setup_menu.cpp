#include "setup_menu.hpp"
#include "experiment_setup.hpp"
#include "menu_cache.hpp"
#include <algorithm>

namespace {
constexpr sf::Vector2f canvas{800.f, 600.f};

void resizeMenu(sf::RenderWindow& window) {
    const auto size = window.getSize();
    if (!size.x || !size.y) return;
    sf::View view(sf::FloatRect({0.f, 0.f}, canvas));
    const float scale = std::min(size.x / canvas.x, size.y / canvas.y);
    const sf::Vector2f fraction(canvas.x * scale / size.x, canvas.y * scale / size.y);
    view.setViewport(sf::FloatRect({(1.f - fraction.x) / 2, (1.f - fraction.y) / 2}, fraction));
    window.setView(view);
}

sf::FloatRect presetRect(std::size_t i) {
    return {{40.f, 145.f + static_cast<float>(i) * 57.f}, {720.f, 45.f}};
}
sf::FloatRect fieldRect(std::size_t i) {
    return {{310.f, 140.f + static_cast<float>(i) * 47.f}, {450.f, 37.f}};
}
const sf::FloatRect backRect({40.f, 475.f}, {135.f, 44.f});
const sf::FloatRect undoRect({190.f, 475.f}, {170.f, 44.f});
const sf::FloatRect addRect({375.f, 475.f}, {165.f, 44.f});
const sf::FloatRect startRect({555.f, 475.f}, {205.f, 44.f});
const sf::FloatRect listRect({570.f, 70.f}, {190.f, 35.f});
const sf::FloatRect orbitRect({375.f, 475.f}, {165.f, 44.f});
}

bool showSetupMenu(sf::RenderWindow& window, const sf::Font& font, PlanetSystem& system) {
    const auto& presets = stellarPresets();
    ExperimentSetup draft;
    MenuCache cache;
    bool custom = false;
    bool reviewing = false;
    std::size_t selected = 0;
    bool replaceField = true;
    resizeMenu(window);

    const auto choose = [&]() {
        if (selected == presets.size()) {
            custom = true;
            return false;
        }
        system.setBodies(presets[selected].bodies);
        return true;
    };

    while (window.isOpen()) {
        while (const auto event = window.pollEvent()) {
            if (event->is<sf::Event::Closed>()) {
                window.close();
                return false;
            }
            if (event->is<sf::Event::Resized>()) resizeMenu(window);
            if (const auto* key = event->getIf<sf::Event::KeyPressed>()) {
                if (custom) {
                    if (key->code == sf::Keyboard::Key::L) reviewing = !reviewing;
                    if (reviewing) {
                        if (key->code == sf::Keyboard::Key::Escape) reviewing = false;
                        if (!draft.bodies.empty()) {
                            if (key->code == sf::Keyboard::Key::Down)
                                draft.selected = (draft.selected + 1) % draft.bodies.size();
                            if (key->code == sf::Keyboard::Key::Up)
                                draft.selected = (draft.selected + draft.bodies.size() - 1) % draft.bodies.size();
                            if (key->code == sf::Keyboard::Key::Delete) draft.removeSelected();
                            if (key->code == sf::Keyboard::Key::Enter && draft.editSelected()) reviewing = false;
                        }
                        continue;
                    }
                    if (key->code == sf::Keyboard::Key::O) draft.orbitDraft();
                    if (key->code == sf::Keyboard::Key::Escape) custom = false;
                    if (key->code == sf::Keyboard::Key::Tab) {
                        draft.activeField = (draft.activeField + (key->shift ? 5 : 1)) % 6;
                        replaceField = true;
                    }
                    if (key->code == sf::Keyboard::Key::Enter) {
                        if (key->control) {
                            if (draft.finish(system)) return true;
                        } else {
                            draft.addBody();
                        }
                        replaceField = true;
                    }
                } else {
                    if (key->code == sf::Keyboard::Key::Down)
                        selected = (selected + 1) % (presets.size() + 1);
                    if (key->code == sf::Keyboard::Key::Up)
                        selected = (selected + presets.size()) % (presets.size() + 1);
                    if (key->code == sf::Keyboard::Key::Enter && choose()) return true;
                }
            }
            if (custom && !reviewing) {
                if (const auto* text = event->getIf<sf::Event::TextEntered>()) {
                    if (text->unicode == 'l' || text->unicode == 'L' || text->unicode == 'o' || text->unicode == 'O') continue;
                    auto& field = draft.fields[draft.activeField];
                    if (text->unicode == 8) {
                        if (replaceField) field.clear();
                        else if (!field.empty()) field.pop_back();
                        replaceField = false;
                        draft.error.clear();
                    } else if (text->unicode >= 32 && text->unicode < 127) {
                        if (replaceField) field.clear();
                        if (field.size() < 48) field += static_cast<char>(text->unicode);
                        replaceField = false;
                        draft.error.clear();
                    }
                }
            }
            if (const auto* mouse = event->getIf<sf::Event::MouseButtonPressed>()) {
                if (mouse->button != sf::Mouse::Button::Left) continue;
                const auto point = window.mapPixelToCoords(mouse->position);
                if (!custom) {
                    for (std::size_t i = 0; i <= presets.size(); ++i) {
                        if (presetRect(i).contains(point)) {
                            selected = i;
                            if (choose()) return true;
                            break;
                        }
                    }
                } else {
                    if (listRect.contains(point)) { reviewing = !reviewing; continue; }
                    if (reviewing) {
                        const auto start = draft.selected / 5 * 5;
                        for (std::size_t i = start; i < std::min(start + 5, draft.bodies.size()); ++i)
                            if (presetRect(i - start).contains(point)) draft.selected = i;
                        if (backRect.contains(point)) reviewing = false;
                        if (undoRect.contains(point)) draft.removeSelected();
                        if (orbitRect.contains(point) && draft.orbitDraft(true)) reviewing = false;
                        if (startRect.contains(point) && draft.editSelected()) reviewing = false;
                        continue;
                    }
                    for (std::size_t i = 0; i < 6; ++i) {
                        if (fieldRect(i).contains(point)) {
                            draft.activeField = i;
                            replaceField = true;
                        }
                    }
                    if (backRect.contains(point)) custom = false;
                    if (undoRect.contains(point)) draft.clearDraft();
                    if (addRect.contains(point)) {
                        draft.addBody();
                        replaceField = true;
                    }
                    if (startRect.contains(point)) {
                        if (draft.finish(system)) return true;
                        replaceField = true;
                    }
                }
            }
        }

        cache.beginFrame();
        window.clear(sf::Color(12, 18, 29));
        cache.label(window, font, "GRAVITY SIM", {40.f, 25.f}, 32);
        if (!custom) {
            cache.label(window, font, "Choose a starting system", {40.f, 76.f}, 23);
            cache.label(window, font, "Click a scenario, or use Up / Down and Enter.", {40.f, 110.f}, 16);
            for (std::size_t i = 0; i <= presets.size(); ++i)
                cache.button(window, font, presetRect(i),
                       i < presets.size() ? presets[i].name : "Custom system", selected == i);
            cache.label(window, font, "Solar presets use approximate circular orbits.", {40.f, 520.f}, 16);
        } else {
            cache.label(window, font, "Custom system  |  " + std::to_string(draft.bodies.size()) + " bodies added",
                  {40.f, 76.f}, 23);
            cache.button(window, font, listRect, reviewing ? "Fields (L)" : "Body list (L)");
            if (reviewing) {
                cache.label(window, font, "Up/Down: browse | Enter: edit | Delete: remove | Esc: fields", {40, 110}, 16);
                const auto start = draft.selected / 5 * 5;
                if (draft.bodies.empty()) cache.label(window, font, "Add a primary body in Fields first.", {40, 160});
                for (std::size_t i = start; i < std::min(start + 5, draft.bodies.size()); ++i) {
                    const auto& body = draft.bodies[i];
                    cache.button(window, font, presetRect(i - start), std::to_string(i + 1) + ". " +
                        body.getName() + " | " + ExperimentSetup::format(body.getMass()) + " kg", draft.selected == i);
                }
                cache.label(window, font, draft.error, {40, 437}, 15, sf::Color(255, 160, 145));
                cache.button(window, font, backRect, "Fields");
                cache.button(window, font, undoRect, "Remove selected");
                cache.button(window, font, orbitRect, "New orbit");
                cache.button(window, font, startRect, "Edit selected");
                cache.label(window, font, "New orbit drafts an Earth-like body 1 AU from the selected primary.", {40, 536}, 15);
                cache.label(window, font, "Approximate two-body orbit; other bodies can perturb it.", {40, 562}, 15);
                window.display();
                continue;
            }
            cache.label(window, font, "Units: m / km / AU, m/s / km/s, kg. No suffix = SI.", {40.f, 110.f}, 16);
            const char* names[] = {"X position (m)", "Y position (m)", "X velocity (m/s)",
                                   "Y velocity (m/s)", "Radius (m)", "Mass (kg)"};
            for (std::size_t i = 0; i < 6; ++i) {
                cache.label(window, font, names[i], {40.f, 148.f + static_cast<float>(i) * 47.f});
                const auto& value = draft.fields[i];
                const std::string visible = value.size() > 30 ? "..." + value.substr(value.size() - 30) : value;
                cache.button(window, font, fieldRect(i), visible +
                       (draft.activeField == i ? " |" : ""), draft.activeField == i);
            }
            cache.label(window, font, draft.error, {40.f, 437.f}, 15, sf::Color(255, 160, 145));
            cache.button(window, font, backRect, "Back");
            cache.button(window, font, undoRect, "Clear draft");
            cache.button(window, font, addRect, draft.editing ? "Apply edit" : "Add body");
            cache.button(window, font, startRect, "Start simulation");
            cache.label(window, font, "Enter: add body  |  Ctrl+Enter: start  |  Esc: back", {40.f, 536.f}, 16);
            cache.label(window, font, "O: circular velocity around body selected in list | L: body list", {40.f, 562.f}, 15);
        }
        window.display();
    }
    return false;
}
