#pragma once
#include <SFML/Graphics.hpp>
#include <algorithm>
#include <optional>

// Every dialog uses the same 800x600 canvas and letterboxing policy.
inline std::optional<sf::View> dialogView(sf::Vector2u size) {
    if (!size.x || !size.y)
        return std::nullopt;
    sf::View view(sf::FloatRect({0, 0}, {800, 600}));
    const float scale = std::min(size.x / 800.f, size.y / 600.f);
    const sf::Vector2f fraction(800 * scale / size.x, 600 * scale / size.y);
    view.setViewport(sf::FloatRect({(1 - fraction.x) / 2, (1 - fraction.y) / 2}, fraction));
    return view;
}

struct DialogWindowEvent {
    bool close = false;
    std::optional<sf::Vector2u> resized;
};

inline DialogWindowEvent dialogWindowEvent(const sf::Event& event) {
    DialogWindowEvent result;
    result.close = event.is<sf::Event::Closed>();
    if (const auto* resized = event.getIf<sf::Event::Resized>())
        result.resized = resized->size;
    return result;
}

// A disengaged result keeps the dialog open. A bool closes it with its result.
// The controller receives mapped mouse positions and never owns a window.
template <typename Controller, typename Draw>
bool runDialog(sf::RenderWindow& window, Controller& controller, Draw draw) {
    if (const auto view = dialogView(window.getSize()))
        window.setView(*view);
    while (window.isOpen()) {
        while (const auto event = window.pollEvent()) {
            const auto common = dialogWindowEvent(*event);
            if (common.close) {
                window.close();
                return false;
            }
            if (common.resized) {
                if (const auto view = dialogView(*common.resized))
                    window.setView(*view);
            }
            sf::Vector2f point;
            if (const auto* mouse = event->template getIf<sf::Event::MouseButtonPressed>())
                point = window.mapPixelToCoords(mouse->position);
            if (const auto result = controller.handle(*event, point))
                return *result;
        }
        draw();
        window.display();
    }
    return false;
}
