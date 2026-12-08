#pragma once
#include "simulation_session.hpp"
#include <SFML/Graphics.hpp>

// Caller cancels physics before opening and discards menu wall time afterward.
// Cancel leaves the scene and pause state intact; Apply returns paused.
bool showBodyEditor(sf::RenderWindow& window, const sf::Font& font, SimulationSession& session);
