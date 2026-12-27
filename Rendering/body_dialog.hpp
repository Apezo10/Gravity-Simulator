#pragma once
#include "body_edit.hpp"
#include "dialog_host.hpp"
#include <stdexcept>

namespace BodyDialogLayout {
inline sf::FloatRect fieldRect(std::size_t field) {
    return {{310, 160.f + field * 60}, {450, 44}};
}
inline const sf::FloatRect cancelRect({40, 475}, {170, 44});
inline const sf::FloatRect applyRect({530, 475}, {230, 44});
} // namespace BodyDialogLayout

class BodyDialogController {
  public:
    SimulationSession& session;
    std::string name;
    BodyEdit draft;
    static const Planet& selected(const SimulationSession& source) {
        if (!source.selectedBody())
            throw std::invalid_argument("Select a body before editing.");
        return source.getSystem().getBodies().at(*source.selectedBody());
    }
    explicit BodyDialogController(SimulationSession& source)
        : session(source), name(selected(source).getName()), draft(selected(source)) {}
    bool apply() {
        const auto revision = session.stateRevision();
        if (!draft.apply(session))
            return false;
        const bool changed = session.stateRevision() != revision;
        session.setPaused(true);
        if (!changed)
            session.fileStatus = "No body changes (paused).";
        return true;
    }

    std::optional<bool> handle(const sf::Event& input, sf::Vector2f point = {}) {
        using namespace BodyDialogLayout;
        const auto* event = &input;
        if (const auto* key = event->getIf<sf::Event::KeyPressed>()) {
            if (key->code == sf::Keyboard::Key::Escape)
                return false;
            if (key->code == sf::Keyboard::Key::Tab) {
                draft.select(draft.activeField + (key->shift ? 3 : 1));
            }
            if (key->code == sf::Keyboard::Key::Enter && apply())
                return true;
        }
        if (const auto* text = event->getIf<sf::Event::TextEntered>())
            draft.type(text->unicode);
        if (const auto* mouse = event->getIf<sf::Event::MouseButtonPressed>()) {
            if (mouse->button != sf::Mouse::Button::Left)
                return std::nullopt;

            for (std::size_t i = 0; i < 4; ++i)
                if (fieldRect(i).contains(point))
                    draft.select(i);
            if (cancelRect.contains(point))
                return false;
            if (applyRect.contains(point) && apply())
                return true;
        }
        return std::nullopt;
    }
};
