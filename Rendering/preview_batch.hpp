#pragma once
#include "camera.hpp"
#include "trajectory_preview.hpp"
#include <SFML/Graphics/CircleShape.hpp>
#include <SFML/Graphics/RenderTarget.hpp>
#include <array>
#include <cstdint>
#include <optional>

// Cache projected dots until paths, display mode, selection, or camera change.
// Oversized previews stream bounded chunks in the same drawing order.
class PreviewBatch {
    std::vector<sf::Vertex> vertices;
    const std::size_t vertexBudget;
    Camera lastCamera;
    std::uint64_t lastRevision = 0;
    std::optional<std::size_t> lastSelected;
    bool lastLaunching = false, ready = false;
    const std::array<sf::Vector2f, 12> outline = [] {
        const sf::CircleShape dot(2.f, 12);
        std::array<sf::Vector2f, 12> points;
        for (std::size_t i = 0; i < points.size(); ++i)
            points[i] = dot.getPoint(i) - sf::Vector2f(2.f, 2.f);
        return points;
    }();

    void submit(sf::RenderTarget& target) const {
        if (!vertices.empty()) target.draw(vertices.data(), vertices.size(), sf::PrimitiveType::Triangles);
    }

public:
    explicit PreviewBatch(std::size_t budget = 1000000) : vertexBudget(std::max<std::size_t>(36, budget)) {}

    void clear() { vertices.clear(); ready = false; }
    std::size_t cachedVertexCount() const { return vertices.size(); }

    // revision must change whenever paths or their starting bodies change,
    // including retained aiming paths being replaced by fresh worker samples.
    bool draw(sf::RenderTarget& target, const std::vector<Planet>& bodies,
        const std::vector<std::vector<PredictedPoint>>& paths, const Camera& camera,
        std::uint64_t revision, std::optional<std::size_t> selected, bool launching) {
        if (ready && revision == lastRevision && selected == lastSelected && launching == lastLaunching &&
            camera.x == lastCamera.x && camera.y == lastCamera.y && camera.zoom == lastCamera.zoom &&
            camera.viewport == lastCamera.viewport) {
            submit(target);
            return false;
        }
        vertices.clear();
        bool fits = true;
        for (std::size_t i = 0; i < std::min(bodies.size(), paths.size()); ++i) {
            if (launching ? i + 1 != bodies.size() : (selected && *selected != i)) continue;
            const auto tint = bodies[i].getColor();
            auto color = bodies[i].isBlackHole() ? sf::Color(180, 120, 255) : sf::Color(tint.r, tint.g, tint.b);
            auto lastDot = camera.toScreen(bodies[i].getX(), bodies[i].getY());
            const auto& path = paths[i];
            for (std::size_t j = 0; j < path.size(); ++j) {
                const auto point = camera.toScreen(path[j].x, path[j].y);
                if (!std::isfinite(point.x) || !std::isfinite(point.y)) continue;
                if (std::hypot(point.x - lastDot.x, point.y - lastDot.y) < 7.f) continue;
                // Off-screen accepted dots still determine spacing on reentry.
                lastDot = point;
                if (point.x < -2.f || point.y < -2.f || point.x > double(camera.viewport.x) + 2 ||
                    point.y > double(camera.viewport.y) + 2) continue;
                color.a = static_cast<unsigned char>(210 - 150 * j / path.size());
                const auto required = vertices.size() + 36;
                if (required > vertexBudget) {
                    submit(target);
                    vertices.clear();
                    fits = false;
                }
                if (vertices.size() + 36 > vertices.capacity())
                    vertices.reserve(std::min(vertexBudget, std::max(vertices.size() + 36, vertices.capacity() * 2)));
                for (std::size_t edge = 0; edge < outline.size(); ++edge) {
                    vertices.push_back({point, color});
                    vertices.push_back({point + outline[edge], color});
                    vertices.push_back({point + outline[(edge + 1) % outline.size()], color});
                }
            }
        }
        submit(target);
        ready = fits;
        if (!fits) vertices.clear();
        lastRevision = revision;
        lastCamera = camera;
        lastSelected = selected;
        lastLaunching = launching;
        return true;
    }
};
