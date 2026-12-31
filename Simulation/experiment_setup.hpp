#pragma once
#include "custom_setup.hpp"
#include <iomanip>
#include <limits>
#include <optional>

// GUI conveniences layered over the original SI-only setup model.
struct ExperimentSetup : CustomSetup {
    static constexpr double astronomicalUnit = 149597870700.0;
    std::optional<std::size_t> editing;
    std::size_t selected = 0;

    static std::string format(double value) {
        std::ostringstream out;
        out << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
        return out.str();
    }

    bool parse(std::size_t field, double& value) {
        std::istringstream input(fields[field]);
        std::string unit, extra;
        if (!(input >> value))
            return invalid(field);
        input >> unit;
        if (input >> extra)
            return invalid(field);
        double scale = 1;
        if (field < 2 || field == 4) {
            if (unit == "km")
                scale = 1000;
            else if (unit == "AU")
                scale = astronomicalUnit;
            else if (!unit.empty() && unit != "m")
                return invalid(field);
        } else if (field < 4) {
            if (unit == "km/s")
                scale = 1000;
            else if (!unit.empty() && unit != "m/s")
                return invalid(field);
        } else if (!unit.empty() && unit != "kg")
            return invalid(field);
        value *= scale;
        if (!InputLimits::valid(field, value))
            return invalid(field);
        return true;
    }

    bool invalid(std::size_t field) {
        activeField = field;
        error = std::string(InputLimits::error(field)) + " Check the number and unit.";
        return false;
    }

    bool addBody() {
        if (!editing && bodies.size() >= InputLimits::maxBodies) {
            error = InputLimits::bodyCountError();
            return false;
        }
        std::array<double, 6> values{};
        for (std::size_t i = 0; i < values.size(); ++i)
            if (!parse(i, values[i]))
                return false;
        if (editing) {
            const auto& old = bodies.at(*editing);
            bodies[*editing] =
                Planet(values[0], values[1], values[2], values[3], values[4], values[5],
                       old.getColor(), old.isBlackHole(), old.storedName());
            selected = *editing;
        } else {
            bodies.emplace_back(values[0], values[1], values[2], values[3], values[4], values[5]);
            selected = bodies.size() - 1;
        }
        clearDraft();
        return true;
    }

    void clearDraft() {
        fields.fill("");
        editing.reset();
        activeField = 0;
        error.clear();
    }

    bool editSelected() {
        if (selected >= bodies.size() || editing || hasDraft()) {
            error = "Add/apply the current draft or clear it before editing.";
            return false;
        }
        const auto& p = bodies[selected];
        fields = {format(p.getX()),         format(p.getY()),      format(p.getXVelocity()),
                  format(p.getYVelocity()), format(p.getRadius()), format(p.getMass())};
        editing = selected;
        return true;
    }

    void removeSelected() {
        if (selected >= bodies.size())
            return;
        if (editing) {
            error = "Apply or clear the edit before removing a body.";
            return;
        }
        bodies.erase(bodies.begin() + selected);
        if (selected && selected == bodies.size())
            --selected;
        error.clear();
    }

    bool orbitDraft(bool seed = false) {
        if (selected >= bodies.size()) {
            error = "Add and select a primary body first.";
            return false;
        }
        if (editing) {
            error = "Apply or clear the edit before creating an orbit.";
            return false;
        }
        if (bodies.size() >= InputLimits::maxBodies) {
            error = InputLimits::bodyCountError();
            return false;
        }
        if (seed && hasDraft()) {
            error = "Add or clear the current draft first.";
            return false;
        }
        const auto previous = fields;
        const auto& primary = bodies[selected];
        if (seed)
            fields = {format(primary.getX() + astronomicalUnit),
                      format(primary.getY()),
                      "0",
                      "0",
                      "6371 km",
                      "5.972e24 kg"};
        std::array<double, 6> v{};
        for (std::size_t i : {0u, 1u, 4u, 5u}) {
            if (!parse(i, v[i])) {
                if (seed)
                    fields = previous;
                return false;
            }
        }
        const double dx = v[0] - primary.getX(), dy = v[1] - primary.getY();
        const double distance = std::hypot(dx, dy);
        if (distance <= primary.getRadius() + v[4]) {
            if (seed)
                fields = previous;
            error = "Orbit must start outside the primary and draft radii.";
            return false;
        }
        const double speed = std::sqrt(G * (primary.getMass() + v[5]) / distance);
        v[2] = primary.getXVelocity() - speed * dy / distance;
        v[3] = primary.getYVelocity() + speed * dx / distance;
        if (!InputLimits::valid(2, v[2]) || !InputLimits::valid(3, v[3])) {
            if (seed)
                fields = previous;
            error = "Circular velocity exceeds the supported range.";
            return false;
        }
        fields[2] = format(v[2]);
        fields[3] = format(v[3]);
        error.clear();
        return true;
    }

    bool finish(PlanetSystem& system) {
        if (bodies.size() > InputLimits::maxBodies) {
            error = InputLimits::bodyCountError();
            return false;
        }
        if ((editing || hasDraft()) && !addBody())
            return false;
        if (bodies.empty()) {
            error = "Add at least one body to start.";
            return false;
        }
        system.setBodies(bodies);
        return true;
    }
};
