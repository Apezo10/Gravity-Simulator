#pragma once
#include "simulation_session.hpp"
#include <SFML/Graphics.hpp>
#include <filesystem>

// Holds the visible scene while browsing. Returns true only after a successful load.
bool showSaveMenu(sf::RenderWindow& window, const sf::Font& font, SimulationSession& session,
                  bool saving, const std::filesystem::path& saveRoot);
