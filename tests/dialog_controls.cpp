#include "body_dialog.hpp"
#include "save_dialog.hpp"
#include "setup_dialog.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>

using Key = sf::Keyboard::Key;
void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
sf::Event key(Key code, bool shift = false, bool control = false) {
    sf::Event::KeyPressed event{};
    event.code = code;
    event.control = control;
    event.shift = shift;
    return event;
}
sf::Event click(sf::Mouse::Button button = sf::Mouse::Button::Left) {
    sf::Event::MouseButtonPressed event{};
    event.button = button;
    event.position = {0, 0};
    return event;
}
template <typename Controller> void type(Controller& controller, const std::string& value) {
    for (unsigned char character : value)
        controller.handle(sf::Event::TextEntered{character});
}

void checkLayout() {
    require(!dialogView({0, 600}) && !dialogView({800, 0}), "Zero-size dialog view accepted");
    for (const sf::Vector2u size : {sf::Vector2u{800, 600}, {1600, 600}, {800, 1200}, {320, 240}}) {
        const auto view = dialogView(size);
        require(view && view->getSize() == sf::Vector2f{800, 600}, "Logical dialog size changed");
        const auto viewport = view->getViewport();
        const auto width = viewport.size.x * size.x, height = viewport.size.y * size.y;
        require(std::abs(width / height - 4.f / 3) < 1e-5,
                "Dialog letterboxing distorted aspect ratio");
    }
    require(dialogWindowEvent(sf::Event::Closed{}).close, "Window close was not consumed");
    require(dialogWindowEvent(sf::Event::Resized{{1024, 768}}).resized == sf::Vector2u{1024, 768},
            "Resize dimensions lost");
}

void checkSetup() {
    PlanetSystem system;
    SetupDialogController controller(system);
    controller.selected = controller.presets.size();
    require(!controller.handle(key(Key::Enter)) && controller.custom, "Custom setup did not open");
    type(controller, "12");
    controller.handle(key(Key::O));
    type(controller, "3");
    require(controller.draft.fields[0] == "3", "Orbit retry appended to previous input");
    controller.handle(key(Key::Tab, true));
    require(controller.draft.activeField == 5, "Setup reverse tab failed");
    controller.draft.fields = {"0", "0", "0", "0", "696340 km", "1.989e30 kg"};
    controller.handle(key(Key::Enter));
    require(controller.draft.bodies.size() == 1 && system.getBodies().empty(),
            "Draft was not isolated");
    controller.handle(key(Key::L));
    require(controller.reviewing, "Body list did not open");
    controller.handle(click(), SetupDialogLayout::orbitRect.position + sf::Vector2f{5, 5});
    require(!controller.reviewing && controller.draft.hasDraft(),
            "New orbit did not open its draft");
    controller.handle(key(Key::Enter));
    controller.handle(key(Key::L));
    controller.handle(key(Key::Enter));
    require(controller.draft.editing == 1 && !controller.reviewing,
            "Selected-body edit did not open");
    controller.handle(click(), SetupDialogLayout::undoRect.position + sf::Vector2f{5, 5});
    require(!controller.draft.editing && !controller.draft.hasDraft(),
            "Clearing an edit modified the body");
    controller.handle(key(Key::L));
    controller.handle(key(Key::Delete));
    require(controller.draft.bodies.size() == 1, "Delete did not remove selected setup body");
    controller.handle(key(Key::Escape));
    const auto finish = controller.handle(key(Key::Enter, false, true));
    require(finish && *finish && system.getBodies().size() == 1,
            "Ctrl+Enter did not publish setup");
}

void checkBody(SimulationSession& session) {
    session.selectBody(0);
    const auto revision = session.stateRevision();
    BodyDialogController controller(session);
    type(controller, "invalid");
    require(!controller.handle(key(Key::Enter)) && !controller.draft.error.empty() &&
                session.stateRevision() == revision,
            "Invalid body edit closed or changed the scene");
    const auto cancelled = controller.handle(key(Key::Escape));
    require(cancelled && !*cancelled && !session.isPaused(), "Cancel changed pause state");
    BodyDialogController valid(session);
    type(valid, "2e24");
    valid.handle(key(Key::Tab, true));
    require(valid.draft.activeField == 3, "Body reverse tab failed");
    const auto applied =
        valid.handle(click(), BodyDialogLayout::applyRect.position + sf::Vector2f{5, 5});
    require(applied && *applied && session.isPaused() &&
                session.getSystem().getBodies()[0].getMass() == 2e24,
            "Apply did not commit and pause");
}

void checkSaves(SimulationSession& session, const std::filesystem::path& root) {
    SaveDialogController empty(session, false, root);
    require(!empty.handle(key(Key::Enter)) && !empty.error.empty(),
            "Empty load list closed silently");
    SaveDialogController save(session, true, root);
    type(save, "Orbit A");
    const auto saved = save.handle(key(Key::Enter));
    require(saved && !*saved, "Successful save did not close with saved result");
    SaveDialogController overwrite(session, true, root);
    overwrite.handle(key(Key::Down));
    require(!overwrite.handle(key(Key::Enter)) && overwrite.confirming,
            "Overwrite was not confirmed");
    require(!overwrite.handle(key(Key::Escape)) && !overwrite.confirming,
            "Escape closed overwrite dialog");
    overwrite.handle(key(Key::Enter));
    type(overwrite, "New");
    require(!overwrite.confirming && overwrite.name == "New", "Typing retained overwrite approval");
    std::string error;
    SaveSlots slots(root);
    for (int i = 0; i < 8; ++i)
        require(slots.save(session, "Page " + std::to_string(i), false, error) ==
                    SaveSlots::SaveResult::Saved,
                "Pagination fixture failed");
    std::filesystem::copy_file(slots.pathFor("Orbit A"), root / "simulation.json");
    SaveDialogController load(session, false, root);
    SaveDialogController named(session, true, root);
    require(load.slots.size() == 10 && named.slots.size() == 9 &&
                load.slots.back().path == root / "simulation.json",
            "Legacy quick-save should only appear when loading");
    load.handle(click(sf::Mouse::Button::Right),
                SaveDialogLayout::nextRect.position + sf::Vector2f{5, 5});
    require(load.selected == 0, "Right-click activated pagination");
    load.handle(click(), SaveDialogLayout::nextRect.position + sf::Vector2f{5, 5});
    require(load.selected == 6, "Next page did not select first row");
    load.handle(click(), SaveDialogLayout::previousRect.position + sf::Vector2f{5, 5});
    require(load.selected == 0, "Previous page did not return");
    load.handle(key(Key::PageDown));
    load.handle(key(Key::PageDown));
    require(load.selected == 6, "PageDown skipped past the last page");
    load.handle(key(Key::PageUp));
    load.handle(key(Key::PageUp));
    require(load.selected == 0, "PageUp skipped past the first page");
    const auto loaded = load.handle(key(Key::Enter));
    require(loaded && *loaded && session.isPaused(), "Load did not close and pause");
}

int main() {
    const auto root = std::filesystem::temp_directory_path() /
                      ("gravity-dialog-tests-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        checkLayout();
        checkSetup();
        PlanetSystem system;
        system.setBodies({Planet(0, 0, 0, 0, 1, 1)});
        SimulationSession session(system);
        checkBody(session);
        checkSaves(session, root);
        std::filesystem::remove_all(root);
        std::cout << "Shared dialog layout, setup, body edits and save/load controls passed\n";
    } catch (const std::exception& error) {
        std::filesystem::remove_all(root);
        std::cerr << error.what() << '\n';
        return 1;
    }
}
