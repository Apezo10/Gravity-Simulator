#pragma once
#include "planet.hpp"
#include <array>
#include <cstddef>
struct WorldPoint {
    double x{
    }, y{
    };
};
struct OrbitTrail {
    static constexpr std::size_t capacity = 1024;
    std::array<WorldPoint, capacity> points{
    };
    std::size_t next = 0, count = 0;
    void add(const Planet& body) {
        addPoint({body.getX(), body.getY()});
    }
    void addPoint(WorldPoint point) {
        points[next] = point;
        next = (next + 1) % capacity;


        if (count < capacity) {
            ++count;
        }
    }
};
