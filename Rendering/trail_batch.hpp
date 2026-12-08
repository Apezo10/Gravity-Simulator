#pragma once
#include "trail_geometry.hpp"
#include <SFML/Graphics/RenderTarget.hpp>
#include <cstdint>

// Cache one completed scene's projected mesh, rather than duplicating every
// body's 1024-point scratch buffer. A fixed budget bounds retained CPU memory.
class TrailBatch {
    TrailGeometry scratch;
    std::vector<sf::Vertex> cached;
    const std::size_t vertexBudget;
    Camera lastCamera;
    std::uint64_t lastRevision = 0;
    std::size_t lastBodies = 0, lastTrails = 0;
    bool ready = false;

    static void submit(sf::RenderTarget& target, const std::vector<sf::Vertex>& vertices) {
        if (!vertices.empty()) target.draw(vertices.data(), vertices.size(), sf::PrimitiveType::Triangles);
    }

public:
    explicit TrailBatch(std::size_t budget = 1000000) : vertexBudget(budget) {}

    // True means geometry was rebuilt. The session revision must change when
    // bodies or trail history change; camera edits always invalidate immediately.
    bool draw(sf::RenderTarget& target, const std::vector<Planet>& bodies,
        const std::vector<OrbitTrail>& trails, const Camera& camera, std::uint64_t revision) {
        if (ready && revision == lastRevision && bodies.size() == lastBodies && trails.size() == lastTrails &&
            camera.x == lastCamera.x && camera.y == lastCamera.y && camera.zoom == lastCamera.zoom &&
            camera.viewport == lastCamera.viewport) {
            submit(target, cached);
            return false;
        }
        cached.clear();
        bool fits = true;
        for (std::size_t i = 0; i < trails.size(); ++i) {
            scratch.build(bodies[i], trails[i], camera);
            const auto& vertices = scratch.getVertices();
            if (fits && cached.size() + vertices.size() > vertexBudget) {
                submit(target, cached);
                cached.clear();
                fits = false;
            }
            if (fits) {
                const auto required = cached.size() + vertices.size();
                if (required > cached.capacity()) {
                    cached.reserve(std::min(vertexBudget, std::max(required, cached.capacity() * 2)));
                }
                cached.insert(cached.end(), vertices.begin(), vertices.end());
            }
            else submit(target, vertices);
        }
        if (fits) submit(target, cached);
        ready = fits;
        lastRevision = revision;
        lastCamera = camera;
        lastBodies = bodies.size();
        lastTrails = trails.size();
        return true;
    }

    std::size_t cachedVertexCount() const { return cached.size(); }
};
