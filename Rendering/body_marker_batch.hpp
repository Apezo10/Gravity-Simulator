#pragma once
#include "body_markers.hpp"
#include "camera.hpp"
#include <SFML/Graphics/RenderTarget.hpp>
#include <SFML/Graphics/Vertex.hpp>
#include <vector>

// Cache the five polygon sizes once. Append each body's fill and outline in
// storage order so overlapping markers retain the same painter's order.
class BodyMarkerBatch {
    struct Geometry {
        float radius;
        std::vector<sf::Vector2f> fill, outline;
    };
    std::array<Geometry, 5> geometry;
    std::vector<sf::Vertex> vertices;

public:
    BodyMarkerBatch() {
        constexpr float radii[] = {3, 6, 10, 16, 30};
        for (std::size_t size = 0; size < geometry.size(); ++size) {
            auto& mesh = geometry[size];
            mesh.radius = radii[size];
            const sf::CircleShape circle(mesh.radius);
            const auto count = circle.getPointCount();
            const auto center = circle.getLocalBounds().getCenter();
            std::vector<sf::Vector2f> outer(count);
            for (std::size_t i = 0; i < count; ++i) {
                const auto point = circle.getPoint(i);
                auto previous = (point - circle.getPoint((i + count - 1) % count)).perpendicular().normalized();
                auto next = (circle.getPoint((i + 1) % count) - point).perpendicular().normalized();
                if (previous.dot(center - point) > 0) previous = -previous;
                if (next.dot(center - point) > 0) next = -next;
                outer[i] = point + (previous + next) / (1.f + previous.dot(next)) * 2.f;
            }
            for (std::size_t i = 0; i < count; ++i) {
                const auto next = (i + 1) % count;
                mesh.fill.insert(mesh.fill.end(), {center, circle.getPoint(i), circle.getPoint(next)});
                mesh.outline.insert(mesh.outline.end(), {
                    circle.getPoint(i), outer[i], circle.getPoint(next),
                    outer[i], circle.getPoint(next), outer[next]});
            }
        }
    }

    void build(const std::vector<Planet>& bodies, const Camera& camera) {
        vertices.clear();
        for (const auto& body : bodies) {
            const auto& mesh = geometry[bodyMarkerIndex(body)];
            const auto position = camera.toScreen(body.getX(), body.getY());
            const float extent = mesh.radius + 3;
            if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
                position.x < -extent || position.y < -extent ||
                position.x > camera.viewport.x + extent || position.y > camera.viewport.y + extent) continue;
            // Match CircleShape's translation, including fractional positions.
            const auto translation = position - sf::Vector2f(mesh.radius, mesh.radius);
            const auto color = body.getColor();
            for (const auto point : mesh.fill) {
                vertices.push_back({point + translation, sf::Color(color.r, color.g, color.b)});
            }
            if (body.isBlackHole()) {
                for (const auto point : mesh.outline) {
                    vertices.push_back({point + translation, sf::Color(180, 120, 255)});
                }
            }
        }
    }

    void draw(sf::RenderTarget& target) const {
        if (!vertices.empty()) target.draw(vertices.data(), vertices.size(), sf::PrimitiveType::Triangles);
    }
    const std::vector<sf::Vertex>& getVertices() const { return vertices; }
};
