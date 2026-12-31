#pragma once
#include "dialog_host.hpp"
#include "experiment_setup.hpp"
#include "setup.hpp"
#include "text_input.hpp"
#include <stdexcept>

namespace SetupDialogLayout {
inline sf::FloatRect presetRect(std::size_t i) {
    return {{40.f, 145.f + static_cast<float>(i) * 57.f}, {720.f, 45.f}};
}
inline sf::FloatRect fieldRect(std::size_t i) {
    return {{310.f, 140.f + static_cast<float>(i) * 47.f}, {450.f, 37.f}};
}
inline const sf::FloatRect backRect({40.f, 475.f}, {135.f, 44.f});
inline const sf::FloatRect undoRect({190.f, 475.f}, {170.f, 44.f});
inline const sf::FloatRect addRect({375.f, 475.f}, {165.f, 44.f});
inline const sf::FloatRect startRect({555.f, 475.f}, {205.f, 44.f});
inline const sf::FloatRect listRect({570.f, 70.f}, {190.f, 35.f});
inline const sf::FloatRect orbitRect({375.f, 475.f}, {165.f, 44.f});
} // namespace SetupDialogLayout

class SetupDialogController {
  public:
    PlanetSystem& system;
    const std::vector<StellarPreset>& presets = stellarPresets();
    ExperimentSetup draft;
    bool custom = false, reviewing = false, replaceField = true;
    std::size_t selected = 0;
    explicit SetupDialogController(PlanetSystem& source) : system(source) {}
    bool choose() {
        if (selected == presets.size()) {
            custom = true;
            return false;
        }
        system.setBodies(presets[selected].bodies);
        return true;
    }

    std::optional<bool> handle(const sf::Event& input, sf::Vector2f point = {}) {
        using namespace SetupDialogLayout;
        const auto* event = &input;
        if (const auto* key = event->getIf<sf::Event::KeyPressed>()) {
            if (custom) {
                if (key->code == sf::Keyboard::Key::L)
                    reviewing = !reviewing;
                if (reviewing) {
                    if (key->code == sf::Keyboard::Key::Escape)
                        reviewing = false;
                    if (!draft.bodies.empty()) {
                        if (key->code == sf::Keyboard::Key::Down)
                            draft.selected = (draft.selected + 1) % draft.bodies.size();
                        if (key->code == sf::Keyboard::Key::Up)
                            draft.selected =
                                (draft.selected + draft.bodies.size() - 1) % draft.bodies.size();
                        if (key->code == sf::Keyboard::Key::Delete)
                            draft.removeSelected();
                        if (key->code == sf::Keyboard::Key::Enter && draft.editSelected())
                            reviewing = false;
                    }
                    return std::nullopt;
                }
                if (key->code == sf::Keyboard::Key::O) {
                    draft.orbitDraft();
                    replaceField = true;
                }
                if (key->code == sf::Keyboard::Key::Escape)
                    custom = false;
                if (key->code == sf::Keyboard::Key::Tab) {
                    draft.activeField = (draft.activeField + (key->shift ? 5 : 1)) % 6;
                    replaceField = true;
                }
                if (key->code == sf::Keyboard::Key::Enter) {
                    if (key->control) {
                        if (draft.finish(system))
                            return true;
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
                if (key->code == sf::Keyboard::Key::Enter && choose())
                    return true;
            }
        }
        if (custom && !reviewing) {
            if (const auto* text = event->getIf<sf::Event::TextEntered>()) {
                if (text->unicode == 'l' || text->unicode == 'L' || text->unicode == 'o' ||
                    text->unicode == 'O')
                    return std::nullopt;
                auto& field = draft.fields[draft.activeField];
                if (editAsciiText(field, replaceField, text->unicode, 48))
                    draft.error.clear();
            }
        }
        if (const auto* mouse = event->getIf<sf::Event::MouseButtonPressed>()) {
            if (mouse->button != sf::Mouse::Button::Left)
                return std::nullopt;

            if (!custom) {
                for (std::size_t i = 0; i <= presets.size(); ++i) {
                    if (presetRect(i).contains(point)) {
                        selected = i;
                        if (choose())
                            return true;
                        break;
                    }
                }
            } else {
                if (listRect.contains(point)) {
                    reviewing = !reviewing;
                    return std::nullopt;
                }
                if (reviewing) {
                    const auto start = draft.selected / 5 * 5;
                    for (std::size_t i = start; i < std::min(start + 5, draft.bodies.size()); ++i)
                        if (presetRect(i - start).contains(point))
                            draft.selected = i;
                    if (backRect.contains(point))
                        reviewing = false;
                    if (undoRect.contains(point))
                        draft.removeSelected();
                    if (orbitRect.contains(point) && draft.orbitDraft(true))
                        reviewing = false;
                    if (startRect.contains(point) && draft.editSelected())
                        reviewing = false;
                    return std::nullopt;
                }
                for (std::size_t i = 0; i < 6; ++i) {
                    if (fieldRect(i).contains(point)) {
                        draft.activeField = i;
                        replaceField = true;
                    }
                }
                if (backRect.contains(point))
                    custom = false;
                if (undoRect.contains(point))
                    draft.clearDraft();
                if (addRect.contains(point)) {
                    draft.addBody();
                    replaceField = true;
                }
                if (startRect.contains(point)) {
                    if (draft.finish(system))
                        return true;
                    replaceField = true;
                }
            }
        }
        return std::nullopt;
    }
};
