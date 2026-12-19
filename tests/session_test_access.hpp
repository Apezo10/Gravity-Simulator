#pragma once
#include "simulation_session.hpp"

// Deliberately malformed states and synthetic histories belong only in test
// fixtures. Application code uses the session's checked mutation methods.
struct SimulationSessionTestAccess {
    static PlanetSystem& system(SimulationSession& session) { return session.system; }
    static std::vector<OrbitTrail>& trails(SimulationSession& session) { return session.trails; }
    static double& elapsed(SimulationSession& session) { return session.elapsedSeconds; }
    static std::optional<AsteroidLaunch>& launch(SimulationSession& session) { return session.launch; }
};
