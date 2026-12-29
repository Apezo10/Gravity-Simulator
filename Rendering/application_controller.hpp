#pragma once
#include "application_command.hpp"
#include "async_simulation.hpp"
#include "camera.hpp"
#include "toolbar.hpp"
#include <functional>

struct ControllerEffects {
    bool resetFrameTime = false;
    bool closeWindow = false;
    bool viewChanged = false;
    std::optional<ApplicationCommand> modal;
};

// Own input policy independently of the window, rendering and modal UI loops.
// Effects tell the host when to reset timing, resize its view or open a dialog.
class ApplicationController {
    SimulationSession& session;
    Camera& camera;
    AsyncSimulation& physics;

    void invalidatePhysics(std::uint64_t previousRevision, ControllerEffects& effects) {
        if (previousRevision != session.stateRevision()) {
            physics.cancel();
            effects.resetFrameTime = true;
        }
    }

    void aim(sf::Vector2f point) {
        if (!session.pendingLaunch())
            return;
        const auto start = camera.toScreen(session.pendingLaunch()->x, session.pendingLaunch()->y);
        session.aimLaunch(point.x - start.x, point.y - start.y);
    }

  public:
    ApplicationController(SimulationSession& state, Camera& view, AsyncSimulation& worker)
        : session(state), camera(view), physics(worker) {}

    ControllerEffects execute(ApplicationCommand command) {
        using Command = ApplicationCommand;
        ControllerEffects effects;
        const auto revision = session.stateRevision();
        switch (command) {
        case Command::Select:
        case Command::Launch:
            session.cancelLaunch();
            session.preferences.mouseTool =
                command == Command::Select ? MouseTool::Select : MouseTool::Launch;
            camera.dragging = false;
            effects.resetFrameTime = true;
            break;
        case Command::Pause:
            session.setPaused(!session.isPaused());
            break;
        case Command::Step:
            effects.resetFrameTime = physics.stepOnce(session);
            break;
        case Command::Edit:
        case Command::Save:
        case Command::Load:
            if (command == Command::Edit && !session.selectedBody()) {
                session.fileStatus = "Use Select (1) to click a body, then choose Edit (F2).";
                break;
            }
            physics.cancel();
            session.cancelLaunch();
            camera.dragging = false;
            effects.modal = command;
            effects.resetFrameTime = true;
            break;
        case Command::Reset:
            session.reset();
            camera.reset();
            effects.resetFrameTime = true;
            break;
        case Command::Fit:
            if (camera.fitBodies(session.getSystem().getBodies())) {
                session.preferences.following = false;
                session.cancelLaunch();
                effects.resetFrameTime = true;
            }
            break;
        case Command::Preview:
            session.preferences.previewSettings.enabled =
                !session.preferences.previewSettings.enabled;
            break;
        case Command::Horizon:
            session.preferences.previewSettings.cycleHorizon();
            break;
        case Command::Paths:
            session.preferences.previewSettings.selectedOnly =
                !session.preferences.previewSettings.selectedOnly;
            break;
        case Command::Help:
            session.preferences.showHelp = !session.preferences.showHelp;
            break;
        case Command::Grid:
            session.preferences.showGrid = !session.preferences.showGrid;
            break;
        case Command::GravitySolver:
            session.toggleGravitySolver();
            break;
        case Command::DecreaseMass:
            session.setLaunchProperties(session.asteroidMass() / 10, session.asteroidRadius());
            break;
        case Command::IncreaseMass:
            session.setLaunchProperties(session.asteroidMass() * 10, session.asteroidRadius());
            break;
        case Command::DecreaseRadius:
            session.setLaunchProperties(session.asteroidMass(), session.asteroidRadius() / 2);
            break;
        case Command::IncreaseRadius:
            session.setLaunchProperties(session.asteroidMass(), session.asteroidRadius() * 2);
            break;
        case Command::Accuracy:
            session.preferences.showAccuracy = !session.preferences.showAccuracy;
            break;
        case Command::FineSteps:
            session.toggleFineSteps();
            break;
        case Command::Performance:
            session.preferences.showPerformance = !session.preferences.showPerformance;
            break;
        case Command::Faster:
            session.faster();
            break;
        case Command::Slower:
            session.slower();
            break;
        case Command::Follow:
            if (session.selectedBody())
                session.preferences.following = !session.preferences.following;
            break;
        case Command::NextBody:
        case Command::PreviousBody: {
            const auto count = session.getSystem().getBodies().size();
            if (count == 0)
                break;
            const auto selected = session.selectedBody();
            const bool forward = command == Command::NextBody;
            auto next = forward ? 0 : count - 1;
            if (selected)
                next = forward ? (*selected + 1) % count : (*selected + count - 1) % count;
            session.selectBody(next);
            break;
        }
        case Command::Escape:
            if (session.pendingLaunch()) {
                session.cancelLaunch();
                effects.resetFrameTime = true;
            } else
                session.selectBody(std::nullopt);
            break;
        case Command::Undo:
            if (!session.undo())
                session.fileStatus = "Nothing to undo.";
            effects.resetFrameTime = true;
            break;
        }
        invalidatePhysics(revision, effects);
        return effects;
    }

    // point is mapped to the host's view; picking and modifier sampling are
    // supplied by the host so tests need neither a window nor global input.
    ControllerEffects
    handleEvent(const sf::Event& event, sf::Vector2f point, sf::Vector2u viewport, bool overHud,
                bool shift,
                const std::function<std::optional<std::size_t>(sf::Vector2f)>& pickBody) {
        if (const auto* key = event.getIf<sf::Event::KeyPressed>()) {
            if (const auto command = keyboardCommand(*key))
                return execute(*command);
            return {};
        }
        std::optional<sf::FloatRect> panel;
        if (event.is<sf::Event::MouseButtonPressed>() || event.is<sf::Event::MouseButtonReleased>())
            panel = toolbarBounds(viewport);
        const bool overPanel = overHud || (panel && panel->contains(point));
        if (const auto* button = event.getIf<sf::Event::MouseButtonPressed>()) {
            if (panel && panel->contains(point)) {
                if (button->button == sf::Mouse::Button::Left) {
                    if (const auto action =
                            toolbarActionAt(viewport, point, session, physics.busy())) {
                        if (const auto command = toolbarCommand(*action))
                            return execute(*command);
                    }
                }
                return {}; // Disabled controls, padding and right clicks are consumed.
            }
            if (overHud)
                return {};
        }

        ControllerEffects effects;
        const auto revision = session.stateRevision();
        if (const auto* resized = event.getIf<sf::Event::Resized>()) {
            if (resized->size.x > 0 && resized->size.y > 0) {
                camera.resize(resized->size);
                session.cancelLaunch();
                effects.viewChanged = effects.resetFrameTime = true;
            }
        }
        if (const auto* button = event.getIf<sf::Event::MouseButtonPressed>()) {
            if (button->button == sf::Mouse::Button::Left) {
                if (session.preferences.mouseTool == MouseTool::Select || shift)
                    session.selectBody(pickBody(point));
                else {
                    const auto world = camera.toWorld(point);
                    camera.dragging = false;
                    session.beginLaunch(world.x, world.y);
                }
            }
            if (button->button == sf::Mouse::Button::Right && !session.pendingLaunch()) {
                session.preferences.following = false;
                camera.dragging = true;
                camera.lastMouse = point;
            }
        }
        if (const auto* button = event.getIf<sf::Event::MouseButtonReleased>()) {
            if (overPanel) {
                camera.dragging = false;
                session.cancelLaunch();
            } else {
                if (button->button == sf::Mouse::Button::Left && session.pendingLaunch()) {
                    aim(point);
                    session.finishLaunch();
                    effects.resetFrameTime = true;
                }
                if (button->button == sf::Mouse::Button::Right)
                    camera.dragging = false;
            }
        }
        if (event.is<sf::Event::FocusLost>() || event.is<sf::Event::MouseLeft>()) {
            camera.dragging = false;
            session.cancelLaunch();
            effects.resetFrameTime = true;
        }
        if (event.is<sf::Event::MouseMoved>()) {
            aim(point);
            if (camera.dragging)
                camera.drag(point);
        }
        if (const auto* wheel = event.getIf<sf::Event::MouseWheelScrolled>()) {
            if (wheel->wheel == sf::Mouse::Wheel::Vertical && !session.pendingLaunch())
                camera.scroll(wheel->delta, point);
        }
        effects.closeWindow = event.is<sf::Event::Closed>();
        invalidatePhysics(revision, effects);
        return effects;
    }

    void finishModal(sf::Vector2u viewport, bool loaded) {
        camera.resize(viewport);
        if (loaded) {
            camera.reset();
            camera.fitBodies(session.getSystem().getBodies());
        }
    }
};

inline sf::Vector2i eventPixelPosition(const sf::Event& event) {
    if (const auto* mouse = event.getIf<sf::Event::MouseButtonPressed>())
        return mouse->position;
    if (const auto* mouse = event.getIf<sf::Event::MouseButtonReleased>())
        return mouse->position;
    if (const auto* mouse = event.getIf<sf::Event::MouseMoved>())
        return mouse->position;
    if (const auto* mouse = event.getIf<sf::Event::MouseWheelScrolled>())
        return mouse->position;
    return {};
}
