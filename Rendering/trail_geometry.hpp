#pragma once
#include "body_markers.hpp"
#include "camera.hpp"
#include "orbit_trail.hpp"
#include <SFML/Graphics/Vertex.hpp>
#include <array>
#include <limits>
#include <utility>
#include <vector>

// Reusable scratch space for one trail: memory does not grow with body count.
class TrailGeometry {
    struct Point { sf::Vector2f position; float alpha; };
    std::array<Point, OrbitTrail::capacity + 1> points;
    std::array<bool, OrbitTrail::capacity + 1> keep;
    std::vector<std::pair<std::size_t, std::size_t>> pending;
    std::vector<std::size_t> retained;
    std::vector<sf::Vertex> vertices;

    // Liang-Barsky clips the centerline against a radius-padded viewport, so
    // even a segment with both endpoints outside can contribute visible pixels.
    static bool clip(sf::Vector2f a, sf::Vector2f b, const Camera& camera,
        float padding, double& start, double& end) {
        const double dx = double(b.x) - a.x, dy = double(b.y) - a.y;
        const double p[] = {-dx, dx, -dy, dy};
        const double q[] = {double(a.x) + padding, camera.viewport.x + double(padding) - a.x,
            double(a.y) + padding, camera.viewport.y + double(padding) - a.y};
        start = 0; end = 1;
        for (int i = 0; i < 4; ++i) {
            if (p[i] == 0) { if (q[i] < 0) return false; }
            else if (p[i] < 0) start = std::max(start, q[i] / p[i]);
            else end = std::min(end, q[i] / p[i]);
            if (start > end) return false;
        }
        return true;
    }

    static sf::Vector2f interpolate(sf::Vector2f a, sf::Vector2f b, double t) {
        return {float(double(a.x) + (double(b.x) - a.x) * t),
            float(double(a.y) + (double(b.y) - a.y) * t)};
    }

    void simplify(std::size_t count, float tolerance) {
        keep.fill(false);
        keep[0] = keep[count - 1] = true;
        pending.clear();
        // Preserve end tangents and the live connection to the latest sample.
        // Otherwise the first join's normal could stretch across a long chord.
        if (count > 2) {
            keep[1] = keep[count - 2] = true;
            pending.emplace_back(1, count - 2);
        }
        std::size_t work = 0;
        while (!pending.empty()) {
            const auto [first, last] = pending.back();
            pending.pop_back();
            if (last <= first + 1) continue;
            // Bound adversarial Douglas-Peucker inputs. Retaining the remaining
            // samples costs more vertices but never sacrifices path accuracy.
            if (work + last - first > 16 * count) {
                for (auto i = first + 1; i < last; ++i) keep[i] = true;
                continue;
            }
            const auto a = points[first].position, b = points[last].position;
            const double dx = double(b.x) - a.x, dy = double(b.y) - a.y;
            const double squared = dx * dx + dy * dy;
            double worst = 1;
            std::size_t split = first;
            for (auto i = first + 1; i < last; ++i) {
                ++work;
                const auto point = points[i].position;
                const double t = squared > 0 ? std::clamp(
                    ((double(point.x) - a.x) * dx + (double(point.y) - a.y) * dy) / squared, 0.0, 1.0)
                    : double(i - first) / (last - first);
                const double ex = double(point.x) - a.x - t * dx;
                const double ey = double(point.y) - a.y - t * dy;
                const double alpha = points[first].alpha + t * (points[last].alpha - points[first].alpha);
                const double error = std::max((ex * ex + ey * ey) / (tolerance * tolerance),
                    std::abs(points[i].alpha - alpha));
                if (error > worst) { worst = error; split = i; }
            }
            if (split != first) {
                keep[split] = true;
                pending.emplace_back(first, split);
                pending.emplace_back(split, last);
            }
        }
        retained.clear();
        for (std::size_t i = 0; i < count; ++i) if (keep[i]) retained.push_back(i);
    }

public:
    void build(const Planet& body, const OrbitTrail& trail, const Camera& camera, float tolerance = 0.5f) {
        vertices.clear();
        retained.clear();
        if (!trail.count) return;
        const auto oldest = (trail.next + OrbitTrail::capacity - trail.count) % OrbitTrail::capacity;
        const float radius = displayRadius(body);
        float minX = std::numeric_limits<float>::infinity(), minY = minX;
        float maxX = -minX, maxY = -minX;
        for (std::size_t i = 0; i <= trail.count; ++i) {
            const auto world = i == trail.count ? WorldPoint{body.getX(), body.getY()}
                : trail.points[(oldest + i) % OrbitTrail::capacity];
            const auto position = camera.toScreen(world.x, world.y);
            // Never submit nonfinite coordinates to the graphics driver.
            if (!std::isfinite(position.x) || !std::isfinite(position.y)) return;
            points[i] = {position, 160.f * (1.f - float(trail.count - i) / OrbitTrail::capacity)};
            minX = std::min(minX, position.x); maxX = std::max(maxX, position.x);
            minY = std::min(minY, position.y); maxY = std::max(maxY, position.y);
        }
        if (maxX < -radius || maxY < -radius || minX > camera.viewport.x + radius ||
            minY > camera.viewport.y + radius) return;
        simplify(trail.count + 1, std::max(tolerance, 0.001f));
        auto color = body.isBlackHole() ? sf::Color(180, 120, 255)
            : sf::Color(body.getColor().r, body.getColor().g, body.getColor().b);
        color.r = static_cast<unsigned char>(color.r * 0.55f);
        color.g = static_cast<unsigned char>(color.g * 0.55f);
        color.b = static_cast<unsigned char>(color.b * 0.55f);
        sf::Vector2f previousNormal(0, radius);
        for (std::size_t i = 1; i < retained.size(); ++i) {
            const auto& a = points[retained[i - 1]];
            const auto& b = points[retained[i]];
            const double dx = double(b.position.x) - a.position.x;
            const double dy = double(b.position.y) - a.position.y;
            const double length = std::hypot(dx, dy);
            const auto normal = length > 0.001 ? sf::Vector2f(float(-dy / length * radius),
                float(dx / length * radius)) : sf::Vector2f(0, radius);
            double start, end;
            if (clip(a.position, b.position, camera, radius + 1, start, end)) {
                // Add pixel widths after clipping: far-away float coordinates
                // cannot represent a small ribbon width until brought on-screen.
                const auto centerA = interpolate(a.position, b.position, start);
                const auto centerB = interpolate(a.position, b.position, end);
                const auto normalA = interpolate(previousNormal, normal, start);
                const auto normalB = interpolate(previousNormal, normal, end);
                const auto leftA = centerA + normalA, rightA = centerA - normalA;
                const auto leftB = centerB + normalB, rightB = centerB - normalB;
                auto colorA = color, colorB = color;
                colorA.a = static_cast<unsigned char>(a.alpha + (b.alpha - a.alpha) * start);
                colorB.a = static_cast<unsigned char>(a.alpha + (b.alpha - a.alpha) * end);
                vertices.insert(vertices.end(), {{leftA, colorA}, {rightA, colorA}, {leftB, colorB},
                    {rightA, colorA}, {leftB, colorB}, {rightB, colorB}});
            }
            previousNormal = normal;
        }
        // Keep the original rounded tail, using its original first tangent.
        const auto first = points[0].position;
        const auto tangent = points[1].position - first;
        if (trail.count > 1 && std::hypot(tangent.x, tangent.y) > 0.001f &&
            first.x >= -radius && first.y >= -radius && first.x <= camera.viewport.x + radius &&
            first.y <= camera.viewport.y + radius) {
            color.a = 30;
            const float angle = std::atan2(tangent.y, tangent.x) + 0.5f * 3.14159265f;
            for (int i = 0; i < 12; ++i) {
                const float a = angle + 3.14159265f * i / 12;
                const float b = angle + 3.14159265f * (i + 1) / 12;
                vertices.insert(vertices.end(), {{first, color},
                    {first + sf::Vector2f(radius * std::cos(a), radius * std::sin(a)), color},
                    {first + sf::Vector2f(radius * std::cos(b), radius * std::sin(b)), color}});
            }
        }
    }

    const std::vector<sf::Vertex>& getVertices() const { return vertices; }
    std::size_t retainedPointCount() const { return retained.size(); }
};
