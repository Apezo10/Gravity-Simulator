#pragma once
#include <SFML/Window/Event.hpp>
#include <optional>

// User intentions shared by keyboard shortcuts and on-screen controls.
enum class ApplicationCommand {
    Select, Launch, Pause, Step, Edit, Save, Load, Reset, Fit, Preview, Horizon, Paths,
    Help, DecreaseMass, IncreaseMass, DecreaseRadius, IncreaseRadius,
    Accuracy, FineSteps, Performance, Faster, Slower, Follow, Escape, Undo, Grid, GravitySolver,
    NextBody, PreviousBody
};

inline std::optional<ApplicationCommand> keyboardCommand(const sf::Event::KeyPressed& key) {
    using Key = sf::Keyboard::Key;
    using Command = ApplicationCommand;
    if (key.control && key.code == Key::Z) return Command::Undo;
    switch (key.code) {
        case Key::Num1: return Command::Select;
        case Key::Num2: return Command::Launch;
        case Key::Space: return Command::Pause;
        case Key::N: return Command::Step;
        case Key::F2: return Command::Edit;
        case Key::F5: return Command::Save;
        case Key::F9: return Command::Load;
        case Key::R: return Command::Reset;
        case Key::Home: return Command::Fit;
        case Key::T: return Command::Preview;
        case Key::H: return Command::Horizon;
        case Key::B: return Command::Paths;
        case Key::F1: return Command::Help;
        case Key::Q: return Command::DecreaseMass;
        case Key::E: return Command::IncreaseMass;
        case Key::Z: return Command::DecreaseRadius;
        case Key::X: return Command::IncreaseRadius;
        case Key::F4: return Command::Accuracy;
        case Key::P: return Command::FineSteps;
        case Key::F3: return Command::Performance;
        case Key::G: return Command::Grid;
        case Key::O: return Command::GravitySolver;
        case Key::Up: return Command::Faster;
        case Key::Down: return Command::Slower;
        case Key::F: return Command::Follow;
        case Key::Tab: return key.shift ? Command::PreviousBody : Command::NextBody;
        case Key::Escape: return Command::Escape;
        default: return std::nullopt;
    }
}
