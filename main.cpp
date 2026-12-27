#include "application_controller.hpp"
#include "body_editor.hpp"
#include "renderer.hpp"
#include "runtime_assets.hpp"
#include "save_menu.hpp"
#include "setup_menu.hpp"
#include "user_data.hpp"
#include <iostream>
#include <string_view>

using namespace std;

namespace {
void followSelectedBody(const SimulationSession& session, Camera& camera) {
    if (session.preferences.following && session.selectedBody()) {
        const auto& body = session.getSystem().getBodies()[*session.selectedBody()];
        camera.x = body.getX();
        camera.y = body.getY();
    }
}

void updateView(sf::RenderWindow& window, const Camera& camera) {
    window.setView(sf::View(sf::FloatRect({0.f, 0.f}, {static_cast<float>(camera.viewport.x),
                                                       static_cast<float>(camera.viewport.y)})));
}
} // namespace

int main(int argc, char** argv) {
    bool portable = false, checkAssets = false, printSaveDirectory = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option(argv[i]);
        if (option == "--portable")
            portable = true;
        else if (option == "--check-assets")
            checkAssets = true;
        else if (option == "--save-directory")
            printSaveDirectory = true;
        else {
            cerr << "Usage: " << argv[0] << " [--portable] [--check-assets] [--save-directory]\n";
            return 1;
        }
    }
    std::filesystem::path saveRoot;
    try {
        if (!checkAssets || printSaveDirectory) {
            const auto executable = executableDirectory();
            saveRoot =
                saveDataDirectory(executable, portable,
                                  std::filesystem::is_regular_file(executable / "portable.txt"));
        }
        if (printSaveDirectory) {
            cout << (saveRoot / "saves").u8string() << '\n';
            return 0;
        }
    } catch (const std::exception& error) {
        cerr << "Could not locate saves: " << error.what() << '\n';
        return 1;
    }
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
    if (checkAssets)
        return 0;

    sf::RenderWindow window(sf::VideoMode({800, 600}), "Gravity Sim");
    window.setVerticalSyncEnabled(true);
    window.setKeyRepeatEnabled(false);

    if (!showSetupMenu(window, font, initialSystem))
        return 0;
    camera.resize(window.getSize());
    updateView(window, camera);
    SimulationSession session(initialSystem);

    Renderer renderer(font);
    Toolbar toolbar;
    AsyncSimulation physics;
    ApplicationController controller(session, camera, physics);

    sf::Clock frameClock;
    auto previousFrame = std::chrono::steady_clock::now();

    while (window.isOpen()) {

        // Handle controls against the last committed state before accepting
        // worker results. A pause/reset must win over an in-flight update.
        const auto currentFrame = std::chrono::steady_clock::now();
        const double frameMs =
            std::chrono::duration<double, std::milli>(currentFrame - previousFrame).count();
        previousFrame = currentFrame;
        auto elapsed = frameClock.restart().asMicroseconds();

        while (const auto event = window.pollEvent()) {
            const auto point = window.mapPixelToCoords(eventPixelPosition(*event));
            const bool shift = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) ||
                               sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RShift);
            const auto effects = controller.handleEvent(
                *event, point, window.getSize(), renderer.hudContains(point), shift,
                [&](sf::Vector2f mouse) {
                    return renderer.pickBody(mouse, session.getSystem().getBodies(), camera);
                });
            if (effects.closeWindow) {
                window.close();
                break;
            }
            if (effects.viewChanged)
                updateView(window, camera);
            if (effects.modal) {
                bool loaded = false;
                switch (*effects.modal) {
                case ApplicationCommand::Edit:
                    showBodyEditor(window, font, session);
                    break;
                case ApplicationCommand::Save:
                    loaded = showSaveMenu(window, font, session, true, saveRoot);
                    break;
                case ApplicationCommand::Load:
                    loaded = showSaveMenu(window, font, session, false, saveRoot);
                    break;
                default:
                    break;
                }
                if (!window.isOpen())
                    break;
                controller.finishModal(window.getSize(), loaded);
                updateView(window, camera);
                previousFrame = std::chrono::steady_clock::now();
            }
            // Input and dialog wall time must never become physics catch-up.
            if (effects.resetFrameTime) {
                frameClock.restart();
                elapsed = 0;
            }
        }
        if (!window.isOpen()) {
            break;
        }

        const double physicsMs = physics.advance(session, elapsed);

        window.clear();

        followSelectedBody(session, camera);
        renderer.draw(window, session, camera, frameMs, physicsMs, physics.busy());
        toolbar.draw(window, font, session, session.isPaused() && physics.busy());
        window.display();
    }

    return 0;
}
