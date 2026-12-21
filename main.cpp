#include "renderer.hpp"
#include "setup_menu.hpp"
#include "simulation_timing.hpp"
#include "save_menu.hpp"
#include "body_editor.hpp"
#include "toolbar.hpp"
#include "async_simulation.hpp"
#include <iostream>
#include <array>
#include "performance_stats.hpp"
#include "runtime_assets.hpp"
#include <string_view>

using namespace std;

namespace {

    void aimLaunch(SimulationSession& session, const Camera& camera, sf::Vector2f mouse) {
        if (!session.pendingLaunch()) return;

        const auto start = camera.toScreen(session.pendingLaunch()->x, session.pendingLaunch()->y);
        session.aimLaunch(mouse.x - start.x, mouse.y - start.y);
    }

    void followSelectedBody(const SimulationSession& session, Camera& camera) {


        if (session.following && session.selectedBody()) {
            const auto& body = session.getSystem().getBodies()[*session.selectedBody()];
            camera.x = body.getX();
            camera.y = body.getY();
        }

    }

    void handleKey(sf::Keyboard::Key key, SimulationSession& session,
        Camera& camera, sf::Clock& frameClock) {


        switch (key) {
            case sf::Keyboard::Key::T:
            session.previewSettings.enabled = !session.previewSettings.enabled;
            break;
            case sf::Keyboard::Key::H:
            session.previewSettings.cycleHorizon();
            break;
            case sf::Keyboard::Key::B:
            session.previewSettings.selectedOnly = !session.previewSettings.selectedOnly;
            break;
            case sf::Keyboard::Key::Num1:
            case sf::Keyboard::Key::Num2:
            session.cancelLaunch();
            session.mouseTool = key == sf::Keyboard::Key::Num1 ? MouseTool::Select : MouseTool::Launch;
            camera.dragging = false;
            frameClock.restart();
            break;
            case sf::Keyboard::Key::F1:
            session.showHelp = !session.showHelp;
            break;
            case sf::Keyboard::Key::Home:
            if (camera.fitBodies(session.getSystem().getBodies())) {
                session.following = false;
                session.cancelLaunch();
                frameClock.restart();
            }
            break;
            case sf::Keyboard::Key::Q:
            session.setLaunchProperties(session.asteroidMass() / 10, session.asteroidRadius());
            break;
            case sf::Keyboard::Key::E:
            session.setLaunchProperties(session.asteroidMass() * 10, session.asteroidRadius());
            break;
            case sf::Keyboard::Key::Z:
            session.setLaunchProperties(session.asteroidMass(), session.asteroidRadius() / 2);
            break;
            case sf::Keyboard::Key::X:
            session.setLaunchProperties(session.asteroidMass(), session.asteroidRadius() * 2);
            break;
            case sf::Keyboard::Key::F4:
            session.showAccuracy = !session.showAccuracy;
            break;
            case sf::Keyboard::Key::P:
            session.toggleFineSteps();
            break;
            case sf::Keyboard::Key::F3:
            session.showPerformance = !session.showPerformance;
            break;
            case sf::Keyboard::Key::Space:
            session.setPaused(!session.isPaused());
            break;
            case sf::Keyboard::Key::Up:
            session.faster();
            break;
            case sf::Keyboard::Key::Down:
            session.slower();
            break;
            case sf::Keyboard::Key::R:
            session.reset();
            camera.reset();
            frameClock.restart();
            break;
            case sf::Keyboard::Key::F:


            if (session.selectedBody()) {
                session.following = !session.following;
            }

            break;
            case sf::Keyboard::Key::Escape:
            if (session.pendingLaunch()) {
                session.cancelLaunch();
                frameClock.restart();
                break;
            }

            session.selectBody(std::nullopt);
            session.following = false;
            break;
            default:
            break;
        }

    }

    void handleEvent(const sf::Event& event, sf::RenderWindow& window,
        SimulationSession& session, Camera& camera,
        const Renderer& renderer, sf::Clock& frameClock) {


        if (const auto* resized = event.getIf<sf::Event::Resized>()) {
            if (resized->size.x > 0 && resized->size.y > 0) {
                camera.resize(resized->size);
                window.setView(sf::View(sf::FloatRect(
                    {0.f, 0.f},
                    {static_cast<float>(resized->size.x), static_cast<float>(resized->size.y)})));
                session.cancelLaunch();
                frameClock.restart();
            }
        }

        if (const auto* key = event.getIf<sf::Event::KeyPressed>()) {
            if (key->control && key->code == sf::Keyboard::Key::Z) {
                if (!session.undo()) session.fileStatus = "Nothing to undo.";
                frameClock.restart();
                return;
            }
            handleKey(key->code, session, camera, frameClock);
        }


        if (const auto* button = event.getIf<sf::Event::MouseButtonPressed>()) {


            if (button->button == sf::Mouse::Button::Left) {
                const auto mouse = window.mapPixelToCoords(button->position);


                if (session.mouseTool == MouseTool::Select || sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) ||
                    sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RShift)) {
                    session.selectBody(renderer.pickBody(mouse, session.getSystem().getBodies(), camera));


                    if (!session.selectedBody()) {
                        session.following = false;
                    }
                } else {
                    const auto world = camera.toWorld(mouse);
                    camera.dragging = false;
                    session.beginLaunch(world.x, world.y);
                }
            }


            if (button->button == sf::Mouse::Button::Right && !session.pendingLaunch()) {
                session.following = false;
                camera.dragging = true;
                camera.lastMouse = window.mapPixelToCoords(button->position);
            }
        }


        if (const auto* button = event.getIf<sf::Event::MouseButtonReleased>()) {

            if (button->button == sf::Mouse::Button::Left && session.pendingLaunch()) {
                aimLaunch(session, camera, window.mapPixelToCoords(button->position));
                session.finishLaunch();
                frameClock.restart();
            }


            if (button->button == sf::Mouse::Button::Right) {
                camera.dragging = false;
            }
        }


        // Prevent a stuck drag when the mouse is released outside the window.
        if (event.is<sf::Event::FocusLost>() || event.is<sf::Event::MouseLeft>())
        {
            camera.dragging = false;
            session.cancelLaunch();
            frameClock.restart();
        }


        if (const auto* mouse = event.getIf<sf::Event::MouseMoved>()) {

            aimLaunch(session, camera, window.mapPixelToCoords(mouse->position));


            if (camera.dragging) {
                camera.drag(window.mapPixelToCoords(mouse->position));
            }
        }


        if (const auto* wheel = event.getIf<sf::Event::MouseWheelScrolled>()) {


            if (wheel->wheel == sf::Mouse::Wheel::Vertical && !session.pendingLaunch())
            {
                camera.scroll(wheel->delta, window.mapPixelToCoords(wheel->position));
            }
        }


        if (event.is<sf::Event::Closed>()) {
            window.close();
        }

    }

}

int main(int argc, char** argv) {
    PlanetSystem initialSystem;
    Camera camera;


    // Load the font before constructing the renderer that uses it.
    sf::Font font;
    try {
        const auto fontPath = runtimeFontPath();
        if (!font.openFromFile(fontPath)) {
            cerr << "Could not load the font: " << fontPath << '\n';
            return 1;
        }
    } catch (const std::exception& error) {
        cerr << "Could not locate application assets: " << error.what() << '\n';
        return 1;
    }
    // Packaging smoke check: load the real asset without opening a window.
    if (argc == 2 && std::string_view(argv[1]) == "--check-assets") return 0;

    sf::RenderWindow window(sf::VideoMode({800, 600}), "Gravity Sim");
    window.setVerticalSyncEnabled(true);
    window.setKeyRepeatEnabled(false);

    if (!showSetupMenu(window, font, initialSystem)) return 0;
    camera.resize(window.getSize());
    window.setView(sf::View(sf::FloatRect({0.f, 0.f},
        {static_cast<float>(camera.viewport.x), static_cast<float>(camera.viewport.y)})));
    SimulationSession session(initialSystem);

    Renderer renderer(font);
    Toolbar toolbar;
    AsyncSimulation physics;

    sf::Clock frameClock;
    auto previousFrame = std::chrono::steady_clock::now();


    while (window.isOpen()) {

        // Handle controls against the last committed state before accepting
        // worker results. A pause/reset must win over an in-flight update.
        const auto currentFrame = std::chrono::steady_clock::now();
        const double frameMs = std::chrono::duration<double, std::milli>(currentFrame - previousFrame).count();
        previousFrame = currentFrame;
        auto elapsed = frameClock.restart().asMicroseconds();


        while (const auto event = window.pollEvent()) {
            // Route toolbar actions through the same keyboard paths as shortcuts.
            // Consume panel presses (including disabled buttons and padding) so
            // clicking controls never selects a body or creates a launch draft.
            sf::Keyboard::Key command = sf::Keyboard::Key::Unknown;
            if (const auto* mouse = event->getIf<sf::Event::MouseButtonPressed>()) {
                const auto point = window.mapPixelToCoords(mouse->position);
                const auto panel = toolbarBounds(window.getSize());
                if (panel && panel->contains(point)) {
                    if (mouse->button == sf::Mouse::Button::Left) {
                        if (const auto action = toolbarActionAt(window.getSize(), point, session, physics.busy())) {
                            switch (*action) {
                                case ToolbarAction::Select: command = sf::Keyboard::Key::Num1; break;
                                case ToolbarAction::Launch: command = sf::Keyboard::Key::Num2; break;
                                case ToolbarAction::Pause: command = sf::Keyboard::Key::Space; break;
                                case ToolbarAction::Step: command = sf::Keyboard::Key::N; break;
                                case ToolbarAction::Edit: command = sf::Keyboard::Key::F2; break;
                                case ToolbarAction::Save: command = sf::Keyboard::Key::F5; break;
                                case ToolbarAction::Load: command = sf::Keyboard::Key::F9; break;
                                case ToolbarAction::Reset: command = sf::Keyboard::Key::R; break;
                                case ToolbarAction::Fit: command = sf::Keyboard::Key::Home; break;
                                case ToolbarAction::Preview: command = sf::Keyboard::Key::T; break;
                                case ToolbarAction::Horizon: command = sf::Keyboard::Key::H; break;
                                case ToolbarAction::Paths: command = sf::Keyboard::Key::B; break;
                                case ToolbarAction::Count: break;
                            }
                        }
                    }
                    if (command == sf::Keyboard::Key::Unknown) continue;
                } else if (renderer.hudContains(point)) {
                    continue;
                }
            }
            if (const auto* mouse = event->getIf<sf::Event::MouseButtonReleased>()) {
                const auto point = window.mapPixelToCoords(mouse->position);
                const auto panel = toolbarBounds(window.getSize());
                if ((panel && panel->contains(point)) || renderer.hudContains(point)) {
                    camera.dragging = false;
                    if (session.pendingLaunch()) {
                        session.cancelLaunch();
                        physics.cancel();
                        frameClock.restart(); elapsed = 0;
                    }
                    continue;
                }
            }
            if (const auto* key = event->getIf<sf::Event::KeyPressed>()) command = key->code;
            if (command == sf::Keyboard::Key::N) {
                if (physics.stepOnce(session)) {
                    frameClock.restart();
                    elapsed = 0;
                }
                continue;
            }
            if (command == sf::Keyboard::Key::F2 || command == sf::Keyboard::Key::F5 || command == sf::Keyboard::Key::F9) {
                physics.cancel();
                if (session.pendingLaunch()) session.cancelLaunch();
                camera.dragging = false;
                bool loaded = false;
                if (command == sf::Keyboard::Key::F2) showBodyEditor(window, font, session);
                else loaded = showSaveMenu(window, font, session, command == sf::Keyboard::Key::F5);
                if (!window.isOpen()) break;
                camera.resize(window.getSize());
                window.setView(sf::View(sf::FloatRect({0.f, 0.f},
                    {static_cast<float>(camera.viewport.x), static_cast<float>(camera.viewport.y)})));
                if (loaded) {
                    camera.reset();
                    camera.fitBodies(session.getSystem().getBodies());
                }
                // Menu wall time must never become simulation catch-up time.
                frameClock.restart();
                previousFrame = std::chrono::steady_clock::now();
                elapsed = 0;
                continue;
            }
            // Only integration-affecting changes cancel work. Selection has
            // its own revision and is remapped when completed merges arrive.
            const auto revision = session.stateRevision();
            if (event->is<sf::Event::MouseButtonPressed>() && command != sf::Keyboard::Key::Unknown)
                handleKey(command, session, camera, frameClock);
            else handleEvent(*event, window, session, camera, renderer, frameClock);
            if (revision != session.stateRevision()) {
                physics.cancel();
                elapsed = 0;
            }
        }


        if (!window.isOpen()) {
            break;
        }

        const double physicsMs = physics.advance(session, elapsed);

        window.clear();

        followSelectedBody(session, camera);
        renderer.draw(window, session, camera, frameMs, physicsMs);
        toolbar.draw(window, font, session, session.isPaused() && physics.busy());
        window.display();
    }

    return 0;
}
