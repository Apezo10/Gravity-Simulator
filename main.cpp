#include "renderer.hpp"
#include "setup_menu.hpp"
#include "simulation_timing.hpp"
#include "save_menu.hpp"
#include "body_editor.hpp"
#include "step_control.hpp"
#include "async_simulation.hpp"
#include <iostream>
#include <array>
#include "performance_stats.hpp"
#include "runtime_assets.hpp"
#include <string_view>

using namespace std;

namespace {

    void aimLaunch(SimulationSession& session, const Camera& camera, sf::Vector2f mouse) {
        if (!session.launch) return;

        const auto start = camera.toScreen(session.launch->x, session.launch->y);
        session.aimLaunch(mouse.x - start.x, mouse.y - start.y);
    }

    void followSelectedBody(const SimulationSession& session, Camera& camera) {


        if (session.following && session.selected) {
            const auto& body = session.system.getBodies()[*session.selected];
            camera.x = body.getX();
            camera.y = body.getY();
        }

    }

    void handleKey(sf::Keyboard::Key key, SimulationSession& session,
        Camera& camera, sf::Clock& frameClock) {


        switch (key) {
            case sf::Keyboard::Key::F1:
            session.showHelp = !session.showHelp;
            break;
            case sf::Keyboard::Key::Home:
            if (camera.fitBodies(session.system.getBodies())) {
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
            session.paused = !session.paused;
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


            if (session.selected) {
                session.following = !session.following;
            }

            break;
            case sf::Keyboard::Key::Escape:
            if (session.launch) {
                session.cancelLaunch();
                frameClock.restart();
                break;
            }

            session.selected.reset();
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


                if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) ||
                    sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RShift)) {
                    session.selected = renderer.pickBody(mouse, session.system.getBodies(), camera);


                    if (!session.selected) {
                        session.following = false;
                    }
                } else {
                    const auto world = camera.toWorld(mouse);
                    camera.dragging = false;
                    session.beginLaunch(world.x, world.y);
                }
            }


            if (button->button == sf::Mouse::Button::Right && !session.launch) {
                session.following = false;
                camera.dragging = true;
                camera.lastMouse = window.mapPixelToCoords(button->position);
            }
        }


        if (const auto* button = event.getIf<sf::Event::MouseButtonReleased>()) {

            if (button->button == sf::Mouse::Button::Left && session.launch) {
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


            if (wheel->wheel == sf::Mouse::Wheel::Vertical && !session.launch)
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
            if (const auto* mouse = event->getIf<sf::Event::MouseButtonPressed>(); mouse &&
                mouse->button == sf::Mouse::Button::Left && session.paused && !session.launch) {
                const auto bounds = stepButtonBounds(window.getSize());
                if (bounds && bounds->contains(window.mapPixelToCoords(mouse->position))) {
                    if (physics.stepOnce(session)) { frameClock.restart(); elapsed = 0; }
                    continue; // A button press must never start an asteroid launch.
                }
            }
            if (const auto* key = event->getIf<sf::Event::KeyPressed>(); key && key->code == sf::Keyboard::Key::N) {
                if (physics.stepOnce(session)) {
                    frameClock.restart();
                    elapsed = 0;
                }
                continue;
            }
            if (const auto* key = event->getIf<sf::Event::KeyPressed>(); key &&
                (key->code == sf::Keyboard::Key::F2 || key->code == sf::Keyboard::Key::F5 || key->code == sf::Keyboard::Key::F9)) {
                physics.cancel();
                if (session.launch) session.cancelLaunch();
                camera.dragging = false;
                bool loaded = false;
                if (key->code == sf::Keyboard::Key::F2) showBodyEditor(window, font, session);
                else loaded = showSaveMenu(window, font, session, key->code == sf::Keyboard::Key::F5);
                if (!window.isOpen()) break;
                camera.resize(window.getSize());
                window.setView(sf::View(sf::FloatRect({0.f, 0.f},
                    {static_cast<float>(camera.viewport.x), static_cast<float>(camera.viewport.y)})));
                if (loaded) {
                    camera.reset();
                    camera.fitBodies(session.system.getBodies());
                }
                // Menu wall time must never become simulation catch-up time.
                frameClock.restart();
                previousFrame = std::chrono::steady_clock::now();
                elapsed = 0;
                continue;
            }
            const auto revision = session.stateRevision();
            const auto selected = session.selected;
            const auto speed = session.speed();
            const bool paused = session.paused;
            handleEvent(*event, window, session, camera, renderer, frameClock);
            if (revision != session.stateRevision() || selected != session.selected ||
                speed != session.speed() || paused != session.paused) {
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
        renderer.draw(window, session, camera, frameMs, physicsMs, session.paused && physics.busy());
        window.display();
    }

    return 0;
}
