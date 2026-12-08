#pragma once
#include "simulation_session.hpp"
#include <array>
#include <iomanip>
#include <limits>
#include <sstream>

// Numeric drafts never mutate the scene until all four fields are valid.
struct BodyEdit {
    std::array<std::string, 4> fields;
    std::size_t activeField = 0;
    bool replaceField = true;
    std::string error;

    explicit BodyEdit(const Planet& body) {
        const double values[] = {body.getMass(), body.getRadius(), body.getXVelocity(), body.getYVelocity()};
        for (std::size_t i = 0; i < fields.size(); ++i) {
            std::ostringstream text;
            text << std::setprecision(std::numeric_limits<double>::max_digits10) << values[i];
            fields[i] = text.str();
        }
    }

    void select(std::size_t field) { activeField = field % fields.size(); replaceField = true; }

    void type(char32_t character) {
        auto& field = fields[activeField];
        if (character == 8) {
            if (replaceField) field.clear();
            else if (!field.empty()) field.pop_back();
        } else if (character >= 32 && character < 127) {
            if (replaceField) field.clear();
            if (field.size() < 48) field += static_cast<char>(character);
        } else return;
        replaceField = false;
        error.clear();
    }

    bool apply(SimulationSession& session) {
        std::array<double, 4> values{};
        constexpr std::size_t limits[] = {5, 4, 2, 3};
        for (std::size_t i = 0; i < fields.size(); ++i) {
            std::istringstream input(fields[i]);
            if (!(input >> values[i]) || !InputLimits::valid(limits[i], values[i])) {
                select(i);
                error = InputLimits::error(limits[i]);
                return false;
            }
            input >> std::ws;
            if (!input.eof()) {
                select(i);
                error = "Use one number per field (scientific notation is supported).";
                return false;
            }
        }
        return session.editSelectedBody(values[0], values[1], values[2], values[3], error);
    }
};
