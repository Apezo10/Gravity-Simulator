#pragma once
#include "planet.hpp"
#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>
struct WorldPoint {
    double x{
    }, y{
    };
};
struct OrbitTrail {
    static constexpr std::size_t capacity = 1024;
    // Grow only as samples arrive. Once full, retain the same physical ring
    // indices and overwrite in place without further allocation.
    std::vector<WorldPoint> points;
    std::size_t next = 0, count = 0;

    OrbitTrail() = default;
    OrbitTrail(const OrbitTrail&) = default;
    OrbitTrail& operator=(const OrbitTrail&) = default;
    OrbitTrail(OrbitTrail&& other) noexcept
        : points(std::move(other.points)), next(std::exchange(other.next, 0)),
          count(std::exchange(other.count, 0)) {}
    OrbitTrail& operator=(OrbitTrail&& other) noexcept {
        if (this != &other) {
            points = std::move(other.points);
            next = std::exchange(other.next, 0);
            count = std::exchange(other.count, 0);
        }
        return *this;
    }

    void add(const Planet& body) {
        addPoint({body.getX(), body.getY()});
    }
    void addPoint(WorldPoint point) {
        if (count < capacity) {
            if (points.size() == points.capacity())
                points.reserve(std::min(capacity, std::max<std::size_t>(1, points.capacity() * 2)));
            points.push_back(point);
            ++count;
        } else points[next] = point;
        next = (next + 1) % capacity;
    }
};
