#include "setup_menu.hpp"
#include "menu_cache.hpp"
#include "setup_dialog.hpp"

bool showSetupMenu(sf::RenderWindow& window, const sf::Font& font, PlanetSystem& system) {
    using namespace SetupDialogLayout;
    SetupDialogController controller(system);
    auto& presets = controller.presets;
    auto& draft = controller.draft;
    auto& custom = controller.custom;
    auto& reviewing = controller.reviewing;
    auto& selected = controller.selected;
    MenuCache cache;
    return runDialog(window, controller, [&] {
        cache.beginFrame();
        window.clear(sf::Color(12, 18, 29));
        cache.label(window, font, "GRAVITY SIM", {40.f, 25.f}, 32);
        if (!custom) {
            cache.label(window, font, "Choose a starting system", {40.f, 76.f}, 23);
            cache.label(window, font, "Click a scenario, or use Up / Down and Enter.",
                        {40.f, 110.f}, 16);
            for (std::size_t i = 0; i <= presets.size(); ++i)
                cache.button(window, font, presetRect(i),
                             i < presets.size() ? presets[i].name : "Custom system", selected == i);
            cache.label(window, font, "Solar presets use approximate circular orbits.",
                        {40.f, 520.f}, 16);
        } else {
            cache.label(window, font,
                        "Custom system  |  " + std::to_string(draft.bodies.size()) +
                            " bodies added",
                        {40.f, 76.f}, 23);
            cache.button(window, font, listRect, reviewing ? "Fields (L)" : "Body list (L)");
            if (reviewing) {
                cache.label(window, font,
                            "Up/Down: browse | Enter: edit | Delete: remove | Esc: fields",
                            {40, 110}, 16);
                const auto start = draft.selected / 5 * 5;
                if (draft.bodies.empty())
                    cache.label(window, font, "Add a primary body in Fields first.", {40, 160});
                for (std::size_t i = start; i < std::min(start + 5, draft.bodies.size()); ++i) {
                    const auto& body = draft.bodies[i];
                    cache.button(window, font, presetRect(i - start),
                                 std::to_string(i + 1) + ". " + body.getName() + " | " +
                                     ExperimentSetup::format(body.getMass()) + " kg",
                                 draft.selected == i);
                }
                cache.label(window, font, draft.error, {40, 437}, 15, sf::Color(255, 160, 145));
                cache.button(window, font, backRect, "Fields");
                cache.button(window, font, undoRect, "Remove selected");
                cache.button(window, font, orbitRect, "New orbit");
                cache.button(window, font, startRect, "Edit selected");
                cache.label(window, font,
                            "New orbit drafts an Earth-like body 1 AU from the selected primary.",
                            {40, 536}, 15);
                cache.label(window, font,
                            "Approximate two-body orbit; other bodies can perturb it.", {40, 562},
                            15);
                return;
            }
            cache.label(window, font, "Units: m / km / AU, m/s / km/s, kg. No suffix = SI.",
                        {40.f, 110.f}, 16);
            const char* names[] = {"X position (m)",   "Y position (m)", "X velocity (m/s)",
                                   "Y velocity (m/s)", "Radius (m)",     "Mass (kg)"};
            for (std::size_t i = 0; i < 6; ++i) {
                cache.label(window, font, names[i], {40.f, 148.f + static_cast<float>(i) * 47.f});
                const auto& value = draft.fields[i];
                const std::string visible =
                    value.size() > 30 ? "..." + value.substr(value.size() - 30) : value;
                cache.button(window, font, fieldRect(i),
                             visible + (draft.activeField == i ? " |" : ""),
                             draft.activeField == i);
            }
            cache.label(window, font, draft.error, {40.f, 437.f}, 15, sf::Color(255, 160, 145));
            cache.button(window, font, backRect, "Back");
            cache.button(window, font, undoRect, "Clear draft");
            cache.button(window, font, addRect, draft.editing ? "Apply edit" : "Add body");
            cache.button(window, font, startRect, "Start simulation");
            cache.label(window, font, "Enter: add body  |  Ctrl+Enter: start  |  Esc: back",
                        {40.f, 536.f}, 16);
            cache.label(window, font,
                        "O: circular velocity around body selected in list | L: body list",
                        {40.f, 562.f}, 15);
        }
    });
}
