#include "body_editor.hpp"
#include "body_dialog.hpp"
#include "menu_cache.hpp"

bool showBodyEditor(sf::RenderWindow& window, const sf::Font& font, SimulationSession& session) {
    using namespace BodyDialogLayout;
    if (!session.selectedBody() ||
        *session.selectedBody() >= session.getSystem().getBodies().size()) {
        session.fileStatus = "Use Select (1) to click a body, then choose Edit (F2).";
        return false;
    }
    BodyDialogController controller(session);
    auto& name = controller.name;
    auto& draft = controller.draft;
    MenuCache cache;
    return runDialog(window, controller, [&] {
        cache.beginFrame();
        window.clear(sf::Color(12, 18, 29));
        cache.label(window, font, "EDIT BODY", {40, 25}, 32);
        cache.label(window, font, name.size() > 50 ? name.substr(0, 47) + "..." : name, {40, 78},
                    22);
        cache.label(window, font,
                    "SI units. Click or Tab to replace a field. Scientific notation is supported.",
                    {40, 120}, 16);
        constexpr const char* names[] = {"Mass (kg)", "Radius (m)", "X velocity (m/s)",
                                         "Y velocity (m/s)"};
        for (std::size_t i = 0; i < 4; ++i) {
            cache.label(window, font, names[i], {40, 170.f + i * 60});
            const auto& value = draft.fields[i];
            cache.button(window, font, fieldRect(i),
                         (value.size() > 29 ? "..." + value.substr(value.size() - 29) : value) +
                             (i == draft.activeField ? " |" : ""),
                         i == draft.activeField);
        }
        cache.label(window, font, draft.error, {40, 410}, 15, sf::Color(255, 160, 145));
        cache.button(window, font, cancelRect, "Cancel");
        cache.button(window, font, applyRect, "Apply and pause");
        cache.label(window, font, "Enter: apply  |  Tab / Shift+Tab: field  |  Esc: cancel",
                    {40, 540}, 16);
        cache.label(window, font,
                    "Cancel returns to the prior pause state. Ctrl+Z undoes an applied edit.",
                    {40, 568}, 15);
    });
}
