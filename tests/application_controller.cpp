#include "application_controller.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>

using Command = ApplicationCommand;
using Key = sf::Keyboard::Key;
using Button = sf::Mouse::Button;

void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}

PlanetSystem initialSystem() {
    PlanetSystem system;
    system.setBodies({Planet(-1e11, 0, 0, -100, 1, 1e12), Planet(1e11, 0, 0, 100, 1, 1e12)});
    return system;
}

struct Fixture {
    SimulationSession session{initialSystem()};
    Camera camera;
    AsyncSimulation physics;
    ApplicationController controller{session, camera, physics};
    int picks = 0;
    std::optional<std::size_t> picked = 0;

    ControllerEffects event(const sf::Event& event, sf::Vector2f point = {400, 300},
                            bool hud = false, bool shift = false) {
        return controller.handleEvent(event, point, camera.viewport, hud, shift, [&](sf::Vector2f) {
            ++picks;
            return picked;
        });
    }

    ControllerEffects key(Key code, bool control = false, bool shift = false) {
        sf::Event::KeyPressed key{};
        key.code = code;
        key.control = control;
        key.shift = shift;
        return event(key);
    }

    sf::Vector2f center(ToolbarAction action) const {
        for (const auto& button : toolbarButtons(camera.viewport))
            if (button.action == action)
                return button.bounds.position + button.bounds.size / 2.f;
        throw std::runtime_error("Missing toolbar button");
    }

    ControllerEffects click(ToolbarAction action) {
        return event(sf::Event::MouseButtonPressed{Button::Left, {}}, center(action));
    }
};

void checkSharedCommands() {
    const std::array<Key, toolbarActionCount> shortcuts = {
        {Key::Num1, Key::Num2, Key::Space, Key::N, Key::F2, Key::F5, Key::F9, Key::R, Key::Home,
         Key::T, Key::H, Key::B}};
    for (unsigned i = 0; i < toolbarActionCount; ++i) {
        Fixture keyboard, toolbar;
        for (auto* fixture : {&keyboard, &toolbar}) {
            fixture->session.setPaused(true);
            fixture->session.selectBody(0);
            fixture->camera.x = 123;
            fixture->camera.dragging = true;
        }
        const auto fromKey = keyboard.key(shortcuts[i]);
        const auto fromButton = toolbar.click(static_cast<ToolbarAction>(i));
        const auto& a = keyboard.session;
        const auto& b = toolbar.session;
        require(
            fromKey.modal == fromButton.modal &&
                fromKey.resetFrameTime == fromButton.resetFrameTime &&
                a.isPaused() == b.isPaused() &&
                a.preferences.mouseTool == b.preferences.mouseTool &&
                a.stateRevision() == b.stateRevision() && a.selectedBody() == b.selectedBody() &&
                a.preferences.previewSettings.enabled == b.preferences.previewSettings.enabled &&
                a.preferences.previewSettings.days() == b.preferences.previewSettings.days() &&
                a.preferences.previewSettings.selectedOnly ==
                    b.preferences.previewSettings.selectedOnly &&
                keyboard.camera.x == toolbar.camera.x &&
                keyboard.camera.zoom == toolbar.camera.zoom &&
                keyboard.camera.dragging == toolbar.camera.dragging &&
                keyboard.physics.busy() == toolbar.physics.busy() && toolbar.picks == 0,
            "Keyboard and toolbar did not execute the same command");
    }
    Fixture fixture;
    fixture.key(Key::Num2);
    require(fixture.session.preferences.mouseTool == MouseTool::Launch,
            "Launch command lost its tool change");
    fixture.key(Key::Space);
    require(fixture.session.isPaused(), "Pause command did not pause");
    fixture.key(Key::T);
    require(!fixture.session.preferences.previewSettings.enabled,
            "Preview command did not toggle forecasting");
    require(fixture.key(Key::F5).modal == Command::Save &&
                fixture.key(Key::F9).modal == Command::Load,
            "Save/load requested the wrong dialog");
    fixture.key(Key::E);
    require(fixture.session.asteroidMass() == 1e13, "Mass shortcut lost its action");
    fixture.key(Key::Z);
    require(fixture.session.asteroidRadius() == 500, "Plain Z did not change launch radius");
    fixture.session.addAsteroid(2e11, 0);
    fixture.key(Key::Z, true);
    require(fixture.session.getSystem().getBodies().size() == 2 &&
                fixture.session.asteroidRadius() == 500,
            "Ctrl+Z also executed the plain Z binding");
    const auto revision = fixture.session.stateRevision();
    require(!fixture.key(Key::Unknown).resetFrameTime &&
                fixture.session.stateRevision() == revision,
            "Unbound key changed simulation timing or state");
    fixture.key(Key::Q);
    fixture.key(Key::X);
    require(fixture.session.asteroidMass() == 1e12 && fixture.session.asteroidRadius() == 1000,
            "Launch property shortcuts stopped reversing their counterparts");
    fixture.key(Key::Up);
    require(fixture.session.speed() == 2, "Speed-up shortcut did not change playback speed");
    fixture.key(Key::Down);
    require(fixture.session.speed() == 1, "Slow-down shortcut did not restore playback speed");
    fixture.key(Key::P);
    fixture.key(Key::F1);
    fixture.key(Key::F3);
    fixture.key(Key::F4);
    require(fixture.session.getSystem().usesFineSteps() && fixture.session.preferences.showHelp &&
                fixture.session.preferences.showPerformance &&
                fixture.session.preferences.showAccuracy,
            "Integration or HUD shortcuts lost their actions");
    fixture.session.selectBody(0);
    fixture.key(Key::F);
    require(fixture.session.preferences.following, "Follow shortcut did not enable following");
    fixture.key(Key::Escape);
    require(!fixture.session.selectedBody() && !fixture.session.preferences.following,
            "Escape did not clear selection and following");
    fixture.session.selectBody(0);
    fixture.session.beginLaunch(0, 0);
    fixture.key(Key::Escape);
    require(!fixture.session.pendingLaunch() && fixture.session.selectedBody() == 0,
            "Escape cancelled selection while discarding a launch draft");
}

void checkKeyboardSelection() {
    Fixture fixture;
    require(!fixture.key(Key::Tab).resetFrameTime && fixture.session.selectedBody() == 0,
            "Tab without a selection did not select the first body");
    fixture.key(Key::Tab);
    require(fixture.session.selectedBody() == 1, "Tab did not select the next body");
    fixture.key(Key::Tab);
    require(fixture.session.selectedBody() == 0, "Tab did not wrap to the first body");
    fixture.key(Key::Tab, false, true);
    require(fixture.session.selectedBody() == 1, "Shift+Tab did not wrap to the last body");
    fixture.key(Key::Tab, false, true);
    require(fixture.session.selectedBody() == 0, "Shift+Tab did not select the previous body");
    fixture.key(Key::Escape);
    fixture.key(Key::Tab, false, true);
    require(fixture.session.selectedBody() == 1,
            "Shift+Tab without a selection did not start at the last body");

    fixture.key(Key::F);
    fixture.physics.advance(fixture.session, 20000);
    const auto revision = fixture.session.stateRevision();
    const auto selectionRevision = fixture.session.selectionRevision();
    const auto effects = fixture.key(Key::Tab);
    require(fixture.session.selectedBody() == 0 && fixture.session.preferences.following &&
                fixture.physics.busy() && fixture.session.stateRevision() == revision &&
                fixture.session.selectionRevision() > selectionRevision && !effects.resetFrameTime,
            "Cycling failed to retain following or invalidated active physics");

    fixture.key(Key::Num2);
    fixture.session.beginLaunch(0, 0);
    const auto aimingRevision = fixture.session.stateRevision();
    fixture.key(Key::Tab);
    require(fixture.session.selectedBody() == 1 && fixture.session.pendingLaunch() &&
                fixture.session.stateRevision() == aimingRevision &&
                fixture.session.preferences.mouseTool == MouseTool::Launch && fixture.picks == 0,
            "Keyboard selection in launch mode changed or committed the aiming draft");

    for (const std::size_t count : {0u, 1u}) {
        fixture.session.restore(std::vector<Planet>(count, Planet(0, 0, 0, 0, 1, 1)),
                                0, 4, 1e12, 1000);
        for (bool backward : {false, true}) {
            fixture.key(Key::Tab, false, backward);
            require(count ? fixture.session.selectedBody() == 0
                          : !fixture.session.selectedBody(),
                    "Cycling an empty or single-body scene produced an invalid selection");
            const auto unchanged = fixture.session.selectionRevision();
            fixture.key(Key::Tab, false, backward);
            require(fixture.session.selectionRevision() == unchanged,
                    "Cycling without a different body invalidated the selection");
        }
    }
}

void checkPanelRouting() {
    Fixture fixture;
    fixture.key(Key::Num2);
    for (const auto point :
         {fixture.center(ToolbarAction::Step), fixture.center(ToolbarAction::Edit),
          sf::Vector2f(1, 599), sf::Vector2f(25, 25)}) {
        const auto revision = fixture.session.stateRevision();
        const auto effects =
            fixture.event(sf::Event::MouseButtonPressed{Button::Left, {}}, point, point.y == 25);
        require(!fixture.session.pendingLaunch() && fixture.session.stateRevision() == revision &&
                    !effects.modal && !effects.resetFrameTime && fixture.picks == 0,
                "Disabled controls, panel padding or HUD clicks reached the scene");
    }
    fixture.event(sf::Event::MouseButtonPressed{Button::Right, {}},
                  fixture.center(ToolbarAction::Launch));
    require(!fixture.camera.dragging, "Right click on the toolbar started panning");
    for (bool hud : {false, true}) {
        fixture.event(sf::Event::MouseButtonPressed{Button::Left, {}});
        require(fixture.session.pendingLaunch().has_value(), "Scene click did not begin a launch");
        const auto effects =
            fixture.event(sf::Event::MouseButtonReleased{Button::Left, {}},
                          hud ? sf::Vector2f(25, 25) : fixture.center(ToolbarAction::Launch), hud);
        require(!fixture.session.pendingLaunch() &&
                    fixture.session.getSystem().getBodies().size() == 2 &&
                    !fixture.session.canUndo() && effects.resetFrameTime,
                "Release over a panel committed a launch or failed to reset timing");
    }
    fixture.camera.viewport = {100, 80};
    fixture.key(Key::Num1);
    fixture.key(Key::Space);
    require(fixture.session.preferences.mouseTool == MouseTool::Select &&
                fixture.session.isPaused(),
            "Keyboard commands stopped working with a hidden toolbar");
}

void checkSceneRouting() {
    Fixture fixture;
    fixture.key(Key::Num2);
    fixture.event(sf::Event::MouseButtonPressed{Button::Left, {}}, {400, 300}, false, true);
    require(fixture.session.selectedBody() == 0 && !fixture.session.pendingLaunch() &&
                fixture.picks == 1,
            "Shift click in launch mode did not select");
    fixture.event(sf::Event::MouseButtonPressed{Button::Left, {}});
    fixture.event(sf::Event::MouseMoved{{420, 290}}, {420, 290});
    require(fixture.session.pendingLaunch() && fixture.session.pendingLaunch()->vx == 6000 &&
                fixture.session.pendingLaunch()->vy == 3000,
            "Aiming changed screen-to-velocity mapping");
    fixture.event(sf::Event::MouseButtonReleased{Button::Left, {}}, {420, 290});
    require(!fixture.session.pendingLaunch() &&
                fixture.session.getSystem().getBodies().size() == 3 &&
                fixture.session.getSystem().getBodies().back().getXVelocity() == 6000,
            "Scene release did not commit the aimed launch");
    fixture.event(sf::Event::MouseButtonPressed{Button::Right, {}}, {400, 300});
    fixture.event(sf::Event::MouseMoved{{410, 300}}, {410, 300});
    require(fixture.camera.dragging && fixture.camera.x == -10 * SCALE,
            "Right drag stopped panning");
    fixture.event(sf::Event::MouseButtonReleased{Button::Right, {}});
    require(!fixture.camera.dragging, "Right release left a stuck drag");
    sf::Event::MouseWheelScrolled wheel{};
    wheel.wheel = sf::Mouse::Wheel::Vertical;
    wheel.delta = 1;
    fixture.event(wheel);
    require(fixture.camera.zoom == 1.25, "Mouse wheel stopped zooming");
    for (const sf::Event event :
         {sf::Event(sf::Event::FocusLost{}), sf::Event(sf::Event::MouseLeft{})}) {
        fixture.session.beginLaunch(0, 0);
        fixture.camera.dragging = true;
        require(fixture.event(event).resetFrameTime && !fixture.camera.dragging &&
                    !fixture.session.pendingLaunch(),
                "Focus loss or mouse exit left a drag/launch active");
    }
    require(!fixture.event(sf::Event::Resized{{0, 0}}).viewChanged,
            "Zero-sized resize changed the view");
    require(fixture.event(sf::Event::Resized{{1024, 768}}).viewChanged &&
                fixture.camera.viewport == sf::Vector2u(1024, 768),
            "Resize did not update the view");
    require(fixture.event(sf::Event::Closed{}).closeWindow, "Close event was lost");
    require(eventPixelPosition(sf::Event::MouseMoved{{12, 34}}) == sf::Vector2i(12, 34),
            "Mouse event lost its pixel coordinates");
}

void checkWorkerAndModalRouting() {
    {
        Fixture solver;
        solver.physics.advance(solver.session, 20000);
        const auto revision = solver.session.stateRevision();
        const auto effects = solver.key(Key::O);
        require(solver.session.getSystem().usesApproximateGravity() && !solver.physics.busy() &&
                    effects.resetFrameTime && solver.session.stateRevision() > revision,
                "Solver shortcut failed to cancel obsolete integration or reset timing");
        solver.key(Key::O);
        require(!solver.session.getSystem().usesApproximateGravity(),
                "Solver shortcut failed to restore exact gravity");
    }
    Fixture fixture;
    fixture.physics.advance(fixture.session, 20000);
    require(fixture.physics.busy(), "Fixture did not start physics");
    const auto gridRevision = fixture.session.stateRevision();
    const auto gridEffects = fixture.key(Key::G);
    require(!fixture.session.preferences.showGrid &&
                fixture.session.stateRevision() == gridRevision && fixture.physics.busy() &&
                !gridEffects.resetFrameTime,
            "Grid toggle changed physics or cancelled useful work");
    fixture.key(Key::G);
    require(fixture.session.preferences.showGrid, "Grid shortcut did not restore the grid");
    fixture.key(Key::F1);
    fixture.event(sf::Event::MouseButtonPressed{Button::Left, {}});
    require(fixture.physics.busy() && fixture.session.selectedBody() == 0,
            "Help or selection cancelled useful physics work");
    fixture.key(Key::Space);
    require(!fixture.physics.busy() && fixture.session.isPaused(),
            "Pause did not cancel in-flight physics");
    require(fixture.key(Key::N).resetFrameTime && fixture.physics.busy(),
            "Step did not start physics");
    require(!fixture.key(Key::N).resetFrameTime, "Repeated step queued more work");
    require(!fixture.click(ToolbarAction::Step).resetFrameTime && fixture.physics.busy(),
            "Disabled step button changed pending work");
    fixture.key(Key::R);
    fixture.physics.advance(fixture.session, 0);
    require(!fixture.physics.busy() && fixture.session.elapsedTime() == 0,
            "Reset accepted an obsolete step");

    for (const auto key : {Key::F2, Key::F5, Key::F9}) {
        fixture.session.selectBody(0);
        fixture.physics.advance(fixture.session, 20000);
        require(fixture.physics.busy(), "Dialog fixture did not start physics");
        fixture.session.beginLaunch(0, 0);
        fixture.camera.dragging = true;
        const auto effects = fixture.key(key);
        require(effects.modal && effects.resetFrameTime && !fixture.physics.busy() &&
                    !fixture.session.pendingLaunch() && !fixture.camera.dragging,
                "Dialog entry failed to cancel interaction or reset timing");
        const auto time = fixture.session.elapsedTime();
        fixture.controller.finishModal({900, 700}, false);
        require(fixture.camera.viewport == sf::Vector2u(900, 700) &&
                    fixture.session.elapsedTime() == time && !fixture.session.isPaused(),
                "Cancelled dialog changed playback state or failed to resize");
    }
    fixture.session.selectBody(std::nullopt);
    require(!fixture.key(Key::F2).modal && !fixture.session.fileStatus.empty(),
            "Edit without a selection opened a dialog or omitted its guidance");
    fixture.session.restore(initialSystem().getBodies(), 42, 4, 1e12, 1000);
    fixture.camera.x = 9e19;
    fixture.controller.finishModal({800, 600}, true);
    require(fixture.camera.x == 0 && fixture.session.isPaused() &&
                fixture.session.elapsedTime() == 42,
            "Load completion failed to fit the camera or preserve the loaded state");

    // A manual step completes once, despite repeated keyboard/button input.
    fixture.key(Key::N);
    fixture.key(Key::N);
    fixture.click(ToolbarAction::Step);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (fixture.physics.busy() && std::chrono::steady_clock::now() < deadline) {
        fixture.physics.advance(fixture.session, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(!fixture.physics.busy() && fixture.session.elapsedTime() == 42 + PHYSICS_STEP_SECONDS &&
                fixture.session.isPaused(),
            "Routed step advanced more than once or resumed playback");
}

int main() {
    try {
        checkSharedCommands();
        checkKeyboardSelection();
        checkPanelRouting();
        checkSceneRouting();
        checkWorkerAndModalRouting();
        std::cout
            << "Shared commands, event routing, worker cancellation and dialog effects passed.\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
