#pragma once
#include "application_command.hpp"
#include "menu_cache.hpp"
#include "simulation_session.hpp"
#include <array>
#include <optional>

enum class ToolbarAction {
    Select,
    Launch,
    Pause,
    Step,
    Edit,
    Save,
    Load,
    Reset,
    Fit,
    Preview,
    Horizon,
    Paths,
    Count
};
inline constexpr unsigned toolbarActionCount = static_cast<unsigned>(ToolbarAction::Count);

inline std::optional<ApplicationCommand> toolbarCommand(ToolbarAction action) {
    using Command = ApplicationCommand;
    switch (action) {
    case ToolbarAction::Select:
        return Command::Select;
    case ToolbarAction::Launch:
        return Command::Launch;
    case ToolbarAction::Pause:
        return Command::Pause;
    case ToolbarAction::Step:
        return Command::Step;
    case ToolbarAction::Edit:
        return Command::Edit;
    case ToolbarAction::Save:
        return Command::Save;
    case ToolbarAction::Load:
        return Command::Load;
    case ToolbarAction::Reset:
        return Command::Reset;
    case ToolbarAction::Fit:
        return Command::Fit;
    case ToolbarAction::Preview:
        return Command::Preview;
    case ToolbarAction::Horizon:
        return Command::Horizon;
    case ToolbarAction::Paths:
        return Command::Paths;
    case ToolbarAction::Count:
        return std::nullopt;
    }
    return std::nullopt;
}

struct ToolbarButton {
    ToolbarAction action;
    sf::FloatRect bounds;
};

// One layout serves rendering and input, including wrapped narrow windows.
inline std::vector<ToolbarButton> toolbarButtons(sf::Vector2u viewport) {
    constexpr unsigned width = 124, height = 38, gap = 6, margin = 8;
    if (viewport.x < width + 2 * margin)
        return {};
    const unsigned columns =
        std::min(toolbarActionCount, (viewport.x - 2 * margin + gap) / (width + gap));
    const unsigned rows = (toolbarActionCount + columns - 1) / columns;
    const unsigned panelHeight = rows * (height + gap) + 2 * margin;
    if (viewport.y < panelHeight + 40)
        return {};
    std::vector<ToolbarButton> buttons;
    for (unsigned i = 0; i < toolbarActionCount; ++i) {
        buttons.push_back({static_cast<ToolbarAction>(i),
                           sf::FloatRect({float(margin + (i % columns) * (width + gap)),
                                          float(viewport.y - panelHeight + margin +
                                                (i / columns) * (height + gap))},
                                         {float(width), float(height)})});
    }
    return buttons;
}

inline std::optional<sf::FloatRect> toolbarBounds(sf::Vector2u viewport) {
    const auto buttons = toolbarButtons(viewport);
    if (buttons.empty())
        return std::nullopt;
    const float top = buttons.front().bounds.position.y - 8;
    return sf::FloatRect({0, top}, {float(viewport.x), float(viewport.y) - top});
}

inline bool toolbarEnabled(ToolbarAction action, const SimulationSession& session, bool stepping) {
    if (action == ToolbarAction::Step)
        return session.isPaused() && !session.pendingLaunch() && !stepping;
    if (action == ToolbarAction::Edit)
        return session.selectedBody().has_value();
    return true;
}

inline std::optional<ToolbarAction> toolbarActionAt(sf::Vector2u viewport, sf::Vector2f point,
                                                    const SimulationSession& session,
                                                    bool stepping) {
    for (const auto& button : toolbarButtons(viewport))
        if (button.bounds.contains(point) && toolbarEnabled(button.action, session, stepping))
            return button.action;
    return std::nullopt;
}

class Toolbar {
    MenuCache cache;

  public:
    void draw(sf::RenderTarget& window, const sf::Font& font, const SimulationSession& session,
              bool stepping) {
        const auto panel = toolbarBounds(window.getSize());
        if (!panel)
            return;
        sf::RectangleShape background(panel->size);
        background.setPosition(panel->position);
        background.setFillColor(sf::Color(12, 18, 29, 245));
        window.draw(background);
        cache.beginFrame();
        const std::array<std::string, toolbarActionCount> labels = {
            {"Select (1)", "Launch (2)", session.isPaused() ? "Resume (Space)" : "Pause (Space)",
             stepping ? "Stepping..." : "Step 30 min (N)", "Edit (F2)", "Save (F5)", "Load (F9)",
             "Reset (R)", "Fit (Home)",
             session.preferences.previewSettings.enabled ? "Preview On (T)" : "Preview Off (T)",
             std::to_string(session.preferences.previewSettings.days()) + " days (H)",
             session.preferences.previewSettings.selectedOnly ? "Paths: One (B)"
                                                              : "Paths: All (B)"}};
        for (const auto& button : toolbarButtons(window.getSize())) {
            const bool active = (button.action == ToolbarAction::Select &&
                                 session.preferences.mouseTool == MouseTool::Select) ||
                                (button.action == ToolbarAction::Launch &&
                                 session.preferences.mouseTool == MouseTool::Launch);
            cache.button(window, font, button.bounds, "", active);
            cache.label(window, font, labels[static_cast<unsigned>(button.action)],
                        button.bounds.position + sf::Vector2f(9, 10), 14,
                        toolbarEnabled(button.action, session, stepping)
                            ? sf::Color(225, 231, 242)
                            : sf::Color(125, 135, 150));
        }
    }
};
