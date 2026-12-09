#include "preview_batch.hpp"
#include <SFML/Graphics/RenderTexture.hpp>
#include <SFML/Graphics/Image.hpp>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Original uncached, unclipped renderer: compare actual pixels, including
// edge dots, overlap order, spacing after off-screen travel, and sample fading.
void reference(sf::RenderTarget& target, const std::vector<Planet>& bodies,
    const std::vector<std::vector<PredictedPoint>>& paths, const Camera& camera,
    std::optional<std::size_t> selected, bool launching) {
    const sf::CircleShape dot(2.f, 12);
    std::array<sf::Vector2f, 12> outline;
    for (std::size_t edge = 0; edge < outline.size(); ++edge)
        outline[edge] = dot.getPoint(edge) - sf::Vector2f(2.f, 2.f);
    std::vector<sf::Vertex> vertices;
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        if (launching ? i + 1 != bodies.size() : (selected && *selected != i)) continue;
        const auto tint = bodies[i].getColor();
        auto color = bodies[i].isBlackHole() ? sf::Color(180, 120, 255) : sf::Color(tint.r, tint.g, tint.b);
        auto lastDot = camera.toScreen(bodies[i].getX(), bodies[i].getY());
        const auto& path = paths[i];
        for (std::size_t j = 0; j < path.size(); ++j) {
            const auto point = camera.toScreen(path[j].x, path[j].y);
            if (std::hypot(point.x - lastDot.x, point.y - lastDot.y) < 7.f) continue;
            color.a = static_cast<unsigned char>(210 - 150 * j / path.size());
            for (std::size_t edge = 0; edge < 12; ++edge) {
                vertices.push_back({point, color});
                vertices.push_back({point + outline[edge], color});
                vertices.push_back({point + outline[(edge + 1) % 12], color});
            }
            lastDot = point;
        }
    }
    if (!vertices.empty()) target.draw(vertices.data(), vertices.size(), sf::PrimitiveType::Triangles);
}

int main() {
    try {
        Camera camera;
        camera.viewport = {320, 240};
        std::vector<Planet> bodies;
        std::vector<std::vector<PredictedPoint>> paths(3);
        for (int i = 0; i < 3; ++i) {
            const auto start = camera.toWorld({40, 40});
            bodies.emplace_back(start.x, start.y, 0, 0, 1, 1, BodyColor(80, 160, 255), i == 1);
            for (const auto point : {sf::Vector2f{-100, 40}, {-6, 40}, {-1, 40}, {8, 40},
                {20, 40}, {23, 40}, {40.25f, 60.75f}, {321, 80}, {200, -1}, {200, 241},
                {400, 400}, {300, 200}, {308, 200}, {309, 200}, {100, 100}}) {
                const auto world = camera.toWorld(point);
                paths[i].push_back({world.x, world.y});
            }
        }
        PreviewBatch cached;
        PreviewBatch streamed(36);
        std::uint64_t revision = 1;
        const auto compare = [&](std::optional<std::size_t> selected, bool launching) {
            sf::RenderTexture expected(camera.viewport), actual(camera.viewport), chunks(camera.viewport);
            expected.clear(sf::Color(12, 18, 29));
            actual.clear(sf::Color(12, 18, 29));
            chunks.clear(sf::Color(12, 18, 29));
            reference(expected, bodies, paths, camera, selected, launching);
            require(cached.draw(actual, bodies, paths, camera, revision, selected, launching),
                "Changed preview did not invalidate cached geometry");
            require(cached.cachedVertexCount() > 36 && cached.cachedVertexCount() < paths.size() * paths[0].size() * 36,
                "Preview fixture did not exercise visible dots and off-screen culling");
            streamed.draw(chunks, bodies, paths, camera, revision, selected, launching);
            require(streamed.cachedVertexCount() == 0, "Oversized preview retained partial geometry");
            expected.display(); actual.display(); chunks.display();
            const auto expectedImage = expected.getTexture().copyToImage();
            const auto samePixels = [&](const sf::RenderTexture& rendered) {
                const auto image = rendered.getTexture().copyToImage();
                require(std::memcmp(expectedImage.getPixelsPtr(), image.getPixelsPtr(),
                    camera.viewport.x * camera.viewport.y * 4) == 0,
                    "Cached or streamed preview changed visible pixels");
            };
            samePixels(actual);
            samePixels(chunks);
            actual.clear(sf::Color(12, 18, 29));
            require(!cached.draw(actual, bodies, paths, camera, revision, selected, launching),
                "Unchanged frame rebuilt preview geometry");
            actual.display();
            samePixels(actual);
        };
        compare(std::nullopt, false);
        compare(0, false);
        compare(1, false);
        compare(1, true);
        compare(std::nullopt, true);
        camera.x += SCALE * 3;
        compare(std::nullopt, true);
        camera.y += SCALE * 2;
        compare(std::nullopt, true);
        camera.zoom = 0.9;
        compare(std::nullopt, true);
        camera.viewport = {350, 260};
        compare(std::nullopt, true);
        // Same sample count and starting bodies, different replacement path.
        paths.back()[7] = paths.back()[3];
        ++revision;
        compare(std::nullopt, true);
        // New progressive samples and changed fade denominators.
        paths.back().push_back(paths.back().front());
        ++revision;
        compare(std::nullopt, true);
        cached.clear();
        compare(std::nullopt, true);

        sf::RenderTexture target(camera.viewport);
        std::vector<std::vector<PredictedPoint>> invisible(3, {{1e30, 1e30}, {-1e30, -1e30},
            {std::numeric_limits<double>::infinity(), 0}, {0, std::numeric_limits<double>::quiet_NaN()}});
        require(cached.draw(target, bodies, invisible, camera, ++revision, std::nullopt, false) &&
            cached.cachedVertexCount() == 0, "Invisible or non-finite dots produced geometry");
        require(!cached.draw(target, bodies, invisible, camera, revision, std::nullopt, false),
            "Empty geometry was not cached");
        std::cout << "Preview pixel equivalence, culling, bounded streaming and cache invalidation passed.\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
