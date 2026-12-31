#pragma once
#include "dialog_host.hpp"
#include "save_slots.hpp"
#include "text_input.hpp"
#include <stdexcept>

namespace SaveDialogLayout {
constexpr std::size_t pageSize = 6;
inline const sf::FloatRect nameRect({40, 120}, {720, 44});
inline const sf::FloatRect backRect({40, 520}, {140, 44});
inline const sf::FloatRect previousRect({200, 520}, {110, 44});
inline const sf::FloatRect nextRect({330, 520}, {110, 44});
inline const sf::FloatRect actionRect({470, 520}, {290, 44});
inline sf::FloatRect rowRect(std::size_t row) {
    return {{40, 205.f + static_cast<float>(row) * 44}, {720, 36}};
}
} // namespace SaveDialogLayout

class SaveDialogController {
  public:
    SimulationSession& session;
    const bool saving;
    SaveSlots storage;
    std::string error, name;
    std::vector<SaveSlot> slots;
    std::size_t selected = 0;
    bool replaceName = true, confirming = false;
    SaveDialogController(SimulationSession& source, bool isSaving,
                         const std::filesystem::path& root)
        : session(source), saving(isSaving), storage(root), slots(storage.list(error, !isSaving)) {}
    void choose(std::size_t index) {
        selected = index;
        if (saving)
            name = slots[index].name;
        replaceName = true;
        confirming = false;
        error.clear();
    }
    // 0 = stay, 1 = saved, 2 = loaded.
    int activate() {
        if (saving) {
            const auto result = storage.save(session, name, confirming, error);
            if (result == SaveSlots::SaveResult::NeedsOverwrite) {
                confirming = true;
                return 0;
            }
            confirming = false;
            if (result != SaveSlots::SaveResult::Saved)
                return 0;
            session.fileStatus = "Saved: " + name;
            return 1;
        }
        if (slots.empty()) {
            error = "No saved experiments yet.";
            return 0;
        }
        if (!loadSimulation(session, slots[selected].path, error))
            return 0;
        session.fileStatus = "Loaded: " + slots[selected].name + " (paused)";
        return 2;
    }

    std::optional<bool> handle(const sf::Event& input, sf::Vector2f point = {}) {
        using namespace SaveDialogLayout;
        const auto* event = &input;
        if (const auto* key = event->getIf<sf::Event::KeyPressed>()) {
            if (key->code == sf::Keyboard::Key::Escape) {
                if (confirming)
                    confirming = false;
                else
                    return false;
            }
            if (key->code == sf::Keyboard::Key::Enter) {
                const int result = activate();
                if (result)
                    return result == 2;
            }
            if (!slots.empty()) {
                const auto start = selected / pageSize * pageSize;
                if (key->code == sf::Keyboard::Key::PageUp && start >= pageSize)
                    choose(start - pageSize);
                if (key->code == sf::Keyboard::Key::PageDown && start + pageSize < slots.size())
                    choose(start + pageSize);
                if (key->code == sf::Keyboard::Key::Down)
                    choose((selected + 1) % slots.size());
                if (key->code == sf::Keyboard::Key::Up)
                    choose((selected + slots.size() - 1) % slots.size());
            }
        }
        if (saving) {
            if (const auto* text = event->getIf<sf::Event::TextEntered>()) {
                if (editAsciiText(name, replaceName, text->unicode, 32)) {
                    confirming = false;
                    error.clear();
                }
            }
        }
        if (const auto* mouse = event->getIf<sf::Event::MouseButtonPressed>()) {
            if (mouse->button != sf::Mouse::Button::Left)
                return std::nullopt;

            if (backRect.contains(point))
                return false;
            if (saving && nameRect.contains(point)) {
                replaceName = true;
                confirming = false;
            }
            const auto start = selected / pageSize * pageSize;
            if (previousRect.contains(point) && start >= pageSize)
                choose(start - pageSize);
            if (nextRect.contains(point) && start + pageSize < slots.size())
                choose(start + pageSize);
            for (std::size_t i = start; i < std::min(start + pageSize, slots.size()); ++i)
                if (rowRect(i - start).contains(point))
                    choose(i);
            if (actionRect.contains(point)) {
                const int result = activate();
                if (result)
                    return result == 2;
            }
        }
        return std::nullopt;
    }
};
