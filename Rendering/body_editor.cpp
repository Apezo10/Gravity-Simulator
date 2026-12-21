#include "body_editor.hpp"
#include "body_edit.hpp"
#include "menu_cache.hpp"

namespace {
void resize(sf::RenderWindow& window) {
    const auto size = window.getSize();
    if (!size.x || !size.y) return;
    sf::View view(sf::FloatRect({0, 0}, {800, 600}));
    const float scale = std::min(size.x / 800.f, size.y / 600.f);
    const sf::Vector2f fraction(800 * scale / size.x, 600 * scale / size.y);
    view.setViewport(sf::FloatRect({(1 - fraction.x) / 2, (1 - fraction.y) / 2}, fraction));
    window.setView(view);
}
sf::FloatRect fieldRect(std::size_t field) {
    return {{310, 160.f + field * 60}, {450, 44}};
}
const sf::FloatRect cancelRect({40, 475}, {170, 44});
const sf::FloatRect applyRect({530, 475}, {230, 44});
}

bool showBodyEditor(sf::RenderWindow& window, const sf::Font& font, SimulationSession& session) {
    if (!session.selectedBody() || *session.selectedBody() >= session.getSystem().getBodies().size()) {
        session.fileStatus = "Use Select (1) to click a body, then choose Edit (F2).";
        return false;
    }
    const auto& selected = session.getSystem().getBodies()[*session.selectedBody()];
    const std::string name = selected.getName();
    BodyEdit draft(selected);
    MenuCache cache;
    resize(window);
    const auto apply = [&]() {
        const auto revision = session.stateRevision();
        if (!draft.apply(session)) return false;
        const bool changed = session.stateRevision() != revision;
        session.setPaused(true);
        if (!changed) session.fileStatus = "No body changes (paused).";
        return true;
    };
    while (window.isOpen()) {
        while (const auto event = window.pollEvent()) {
            if (event->is<sf::Event::Closed>()) { window.close(); return false; }
            if (event->is<sf::Event::Resized>()) resize(window);
            if (const auto* key = event->getIf<sf::Event::KeyPressed>()) {
                if (key->code == sf::Keyboard::Key::Escape) return false;
                if (key->code == sf::Keyboard::Key::Tab) {
                    draft.select(draft.activeField + (key->shift ? 3 : 1));
                }
                if (key->code == sf::Keyboard::Key::Enter && apply()) return true;
            }
            if (const auto* text = event->getIf<sf::Event::TextEntered>()) draft.type(text->unicode);
            if (const auto* mouse = event->getIf<sf::Event::MouseButtonPressed>()) {
                if (mouse->button != sf::Mouse::Button::Left) continue;
                const auto point = window.mapPixelToCoords(mouse->position);
                for (std::size_t i = 0; i < 4; ++i) if (fieldRect(i).contains(point)) draft.select(i);
                if (cancelRect.contains(point)) return false;
                if (applyRect.contains(point) && apply()) return true;
            }
        }
        cache.beginFrame();
        window.clear(sf::Color(12, 18, 29));
        cache.label(window, font, "EDIT BODY", {40, 25}, 32);
        cache.label(window, font, name.size() > 50 ? name.substr(0, 47) + "..." : name, {40, 78}, 22);
        cache.label(window, font, "SI units. Click or Tab to replace a field. Scientific notation is supported.", {40, 120}, 16);
        constexpr const char* names[] = {"Mass (kg)", "Radius (m)", "X velocity (m/s)", "Y velocity (m/s)"};
        for (std::size_t i = 0; i < 4; ++i) {
            cache.label(window, font, names[i], {40, 170.f + i * 60});
            const auto& value = draft.fields[i];
            cache.button(window, font, fieldRect(i),
                (value.size() > 29 ? "..." + value.substr(value.size() - 29) : value) +
                (i == draft.activeField ? " |" : ""), i == draft.activeField);
        }
        cache.label(window, font, draft.error, {40, 410}, 15, sf::Color(255, 160, 145));
        cache.button(window, font, cancelRect, "Cancel");
        cache.button(window, font, applyRect, "Apply and pause");
        cache.label(window, font, "Enter: apply  |  Tab / Shift+Tab: field  |  Esc: cancel", {40, 540}, 16);
        cache.label(window, font, "Cancel returns to the prior pause state. Ctrl+Z undoes an applied edit.", {40, 568}, 15);
        window.display();
    }
    return false;
}
