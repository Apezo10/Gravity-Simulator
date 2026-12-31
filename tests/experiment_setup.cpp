#include "experiment_setup.hpp"
#include <iostream>
#include <stdexcept>

void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}
int main() {
    try {
        ExperimentSetup draft;
        draft.fields = {"0 AU", "0 km", "2 km/s", "-3 km/s", "696340 km", "1.989e30 kg"};
        require(draft.addBody(), "Unit-aware primary rejected");
        require(draft.bodies[0].getXVelocity() == 2000, "Velocity conversion failed");
        require(draft.orbitDraft(true), "Orbit seed rejected");
        double vx, vy;
        require(draft.parse(2, vx) && draft.parse(3, vy), "Orbit velocity invalid");
        const double expected =
            std::sqrt(G * (1.989e30 + 5.972e24) / ExperimentSetup::astronomicalUnit);
        require(vx == 2000 && std::abs(vy + 3000 - expected) < 1e-9,
                "Orbit omitted primary motion or mass");
        require(draft.addBody() && draft.bodies.size() == 2, "Orbit commit failed");
        require(draft.editSelected(), "Body edit failed");
        draft.fields[4] = "7000 km";
        require(draft.addBody() && draft.bodies.size() == 2 && draft.bodies[1].getRadius() == 7e6,
                "Edit duplicated or corrupted a body");
        draft.fields = {"0", "0", "0", "0", "1", "1"};
        draft.selected = 0;
        const auto previous = draft.fields;
        require(!draft.orbitDraft() && draft.fields == previous, "Overlapping orbit changed draft");
        for (const auto* invalid : {"1 km/s", "1 AU extra", "nan", "1e999", "1e20 AU"}) {
            draft.fields[0] = invalid;
            const auto count = draft.bodies.size();
            require(!draft.addBody() && draft.bodies.size() == count,
                    "Invalid units partially committed");
        }
        draft.clearDraft();
        draft.selected = 1;
        draft.removeSelected();
        require(draft.bodies.size() == 1 && draft.selected == 0, "Removal left invalid selection");
        PlanetSystem system;
        require(draft.editSelected(), "Could not start edit");
        draft.fields.fill("");
        require(!draft.editSelected() && !draft.finish(system) && system.getBodies().empty(),
                "Empty edit silently discarded");
        draft.clearDraft();
        require(draft.finish(system) && system.getBodies().size() == 1, "Setup publication failed");
        draft.bodies.resize(InputLimits::maxBodies, draft.bodies.front());
        require(!draft.orbitDraft(true) && !draft.hasDraft() &&
                    draft.error == InputLimits::bodyCountError(),
                "Orbit helper created an unusable draft at capacity");
        std::cout << "Unit conversion, circular orbits, edits and removal passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
