#pragma once
#include <SFML/Graphics/Rect.hpp>
#include <optional>

// Drawing and hit testing share exactly the same viewport-relative rectangle.
inline std::optional<sf::FloatRect> stepButtonBounds(sf::Vector2u viewport) {
    if (viewport.x < 200 || viewport.y < 100) return std::nullopt;
    return sf::FloatRect({float(viewport.x) - 190, float(viewport.y) - 42}, {184, 36});
}
