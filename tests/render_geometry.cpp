#include "body_marker_batch.hpp"
#include "toolbar.hpp"
#include "trail_batch.hpp"
#include "trail_geometry.hpp"
#include <SFML/Graphics/Image.hpp>
#include <SFML/Graphics/RenderTexture.hpp>
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>

void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}

Planet atScreen(const Camera& camera, sf::Vector2f point, double mass = 1, bool hole = false) {
    const auto world = camera.toWorld(point);
    return Planet(world.x, world.y, 0, 0, 1, mass, BodyColor(80, 160, 255), hole);
}

void addScreen(OrbitTrail& trail, const Camera& camera, sf::Vector2f point) {
    const auto world = camera.toWorld(point);
    trail.addPoint({world.x, world.y});
}

void checkMarkerPixels() {
    BodyMarkerBatch batch;
    BodyMarkers referenceMarkers;
    for (int frame = 0; frame < 4; ++frame) {
        Camera camera;
        camera.viewport = frame < 2 ? sf::Vector2u(320, 240) : sf::Vector2u(517, 313);
        camera.x = frame * 1e12;
        camera.y = -frame * 3e11;
        camera.zoom = frame == 3 ? 10000 : 0.1 + frame;
        sf::RenderTexture reference(camera.viewport), actual(camera.viewport);
        reference.clear(sf::Color(12, 18, 29));
        actual.clear(sf::Color(12, 18, 29));
        std::vector<Planet> bodies;
        const double masses[] = {1, 1e23, 1e24, 1e25, 1e27, 1e30};
        for (int i = 0; i < 6; ++i) {
            for (int mode = 0; mode < 2; ++mode) {
                bodies.push_back(
                    atScreen(camera, {30.25f + i * 47.f, 40.75f + mode * 80.f}, masses[i], mode));
            }
        }
        // Overlap order, partially visible outlines, and completely culled bodies.
        bodies.push_back(atScreen(camera, {200.5f, 180.25f}, 1e30, true));
        bodies.push_back(atScreen(camera, {210.5f, 180.25f}, 1e25));
        bodies.push_back(atScreen(camera, {-30, 200}, 1e30, true));
        bodies.push_back(atScreen(camera, {float(camera.viewport.x) + 1, 10}, 1e25, true));
        bodies.push_back(atScreen(camera, {-1000, -1000}, 1e30));
        for (const auto& body : bodies) {
            auto& marker = referenceMarkers.body(body);
            const auto color = body.getColor();
            marker.setFillColor(sf::Color(color.r, color.g, color.b));
            marker.setOutlineColor(sf::Color(180, 120, 255));
            marker.setPosition(camera.toScreen(body.getX(), body.getY()));
            reference.draw(marker);
        }
        batch.build(bodies, camera);
        batch.draw(actual);
        reference.display();
        actual.display();
        const auto expected = reference.getTexture().copyToImage();
        const auto rendered = actual.getTexture().copyToImage();
        require(std::memcmp(expected.getPixelsPtr(), rendered.getPixelsPtr(),
                            camera.viewport.x * camera.viewport.y * 4) == 0,
                "Batched markers changed pixels, overlap order, or edge visibility");
    }
    Camera camera;
    batch.build({atScreen(camera, {-1000, 0})}, camera);
    require(batch.getVertices().empty(), "Off-screen marker was not culled");
    batch.build({}, camera);
    require(batch.getVertices().empty(), "Empty scene retained stale markers");
}

void checkTrails() {
    Camera camera;
    camera.viewport = {320, 240};
    TrailGeometry geometry;
    OrbitTrail straight;
    for (int i = 0; i < 1024; ++i)
        addScreen(straight, camera, {float(i) * 0.3f, 100});
    const auto body = atScreen(camera, {310, 100});
    geometry.build(body, straight, camera);
    require(geometry.retainedPointCount() <= 6 && geometry.getVertices().size() < 100,
            "Dense straight trail was not simplified");
    sf::RenderTexture target(camera.viewport);
    target.clear(sf::Color::Black);
    const auto& straightVertices = geometry.getVertices();
    target.draw(straightVertices.data(), straightVertices.size(), sf::PrimitiveType::Triangles);
    target.display();
    require(target.getTexture().copyToImage().getPixel({150, 100}) != sf::Color::Black,
            "Simplified trail disappeared");

    OrbitTrail crossing;
    addScreen(crossing, camera, {-1000000, 120});
    geometry.build(atScreen(camera, {1000000, 120}), crossing, camera);
    require(!geometry.getVertices().empty(),
            "Crossing segment with off-screen endpoints was culled");
    target.clear(sf::Color::Black);
    target.draw(geometry.getVertices().data(), geometry.getVertices().size(),
                sf::PrimitiveType::Triangles);
    target.display();
    require(target.getTexture().copyToImage().getPixel({160, 120}) != sf::Color::Black,
            "Clipped off-screen crossing lost its ribbon width");
    for (const auto& vertex : geometry.getVertices()) {
        require(std::isfinite(vertex.position.x) && std::isfinite(vertex.position.y) &&
                    vertex.position.x >= -10 && vertex.position.x <= 330 &&
                    vertex.position.y >= -10 && vertex.position.y <= 250,
                "Clipped geometry was not bounded by the padded viewport");
    }
    OrbitTrail outside;
    addScreen(outside, camera, {-100, -100});
    addScreen(outside, camera, {-100, 400});
    geometry.build(atScreen(camera, {-100, 500}), outside, camera);
    require(geometry.getVertices().empty(), "Entirely off-screen trail was submitted");

    // A tight turn and a return across the same path must survive simplification.
    OrbitTrail turn;
    for (const auto point : {sf::Vector2f(10, 10), {100, 10}, {100, 100}, {10, 100}, {10, 10}}) {
        addScreen(turn, camera, point);
    }
    geometry.build(atScreen(camera, {100, 10}), turn, camera);
    require(geometry.retainedPointCount() == 6, "Simplification cut a sharp turn or loop");

    OrbitTrail curve;
    std::vector<sf::Vector2f> originalPoints;
    for (int i = 0; i < 1024; ++i) {
        const double angle = i * 2 * std::acos(-1.0) / 1024;
        const sf::Vector2f point(160 + 70 * std::cos(angle), 120 + 70 * std::sin(angle));
        originalPoints.push_back(point);
        addScreen(curve, camera, point);
    }
    geometry.build(atScreen(camera, {230, 120}), curve, camera);
    require(geometry.retainedPointCount() < 100, "Smooth orbit retained excessive geometry");
    const auto& curveVertices = geometry.getVertices();
    for (const auto point : originalPoints) {
        double closest = 1e20;
        // Each ribbon quad contributes six vertices; the final 36 are its cap.
        for (std::size_t i = 0; i + 36 < curveVertices.size(); i += 6) {
            const auto a = (curveVertices[i].position + curveVertices[i + 1].position) / 2.f;
            const auto b = (curveVertices[i + 2].position + curveVertices[i + 5].position) / 2.f;
            const auto delta = b - a;
            const double squared = delta.x * delta.x + delta.y * delta.y;
            const double t =
                squared > 0 ? std::clamp((point - a).dot(delta) / squared, 0.0, 1.0) : 0;
            closest = std::min(
                closest, std::hypot(point.x - a.x - t * delta.x, point.y - a.y - t * delta.y));
        }
        require(closest <= 0.501, "Simplification exceeded its half-pixel centerline tolerance");
    }
    // Repeated positions and ring wrap must produce finite, chronological geometry.
    OrbitTrail wrapped;
    for (int i = 0; i < 1100; ++i)
        addScreen(wrapped, camera, {float(i % 200), 50});
    geometry.build(atScreen(camera, {100, 50}), wrapped, camera);
    require(!geometry.getVertices().empty(), "Wrapped trail disappeared");
    OrbitTrail repeated;
    for (int i = 0; i < 10; ++i)
        addScreen(repeated, camera, {50, 50});
    geometry.build(atScreen(camera, {50, 50}), repeated, camera);
    for (const auto& vertex : geometry.getVertices()) {
        require(std::isfinite(vertex.position.x) && std::isfinite(vertex.position.y),
                "Repeated samples produced nonfinite geometry");
    }
    geometry.build(body, OrbitTrail{}, camera);
    require(geometry.getVertices().empty(), "Empty trail retained stale geometry");
}

void checkTrailCache() {
    Camera camera;
    camera.viewport = {320, 240};
    std::vector<Planet> bodies{atScreen(camera, {200, 70}), atScreen(camera, {200, 160}, 1e25)};
    std::vector<OrbitTrail> trails(2);
    for (int i = 0; i < 100; ++i) {
        addScreen(trails[0], camera, {float(i), 70});
        addScreen(trails[1], camera, {float(i), 160});
    }
    sf::RenderTexture reference(camera.viewport), target(camera.viewport);
    reference.clear(sf::Color::Black);
    TrailGeometry geometry;
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        geometry.build(bodies[i], trails[i], camera);
        reference.draw(geometry.getVertices().data(), geometry.getVertices().size(),
                       sf::PrimitiveType::Triangles);
    }
    reference.display();
    const auto expected = reference.getTexture().copyToImage();
    for (std::size_t budget : {1000, 55, 1}) {
        TrailBatch batch(budget);
        for (int frame = 0; frame < 2; ++frame) {
            target.clear(sf::Color::Black);
            const bool rebuilt = batch.draw(target, bodies, trails, camera, 1);
            require(frame == 0 ? rebuilt : (rebuilt == (budget < 1000)),
                    "Unchanged frame missed cache reuse or exceeded-budget fallback");
            require(batch.cachedVertexCount() <= budget, "Trail cache exceeded its vertex budget");
            target.display();
            const auto actual = target.getTexture().copyToImage();
            require(std::memcmp(expected.getPixelsPtr(), actual.getPixelsPtr(), 320 * 240 * 4) == 0,
                    "Trail batching, caching or budget fallback changed pixels");
        }
    }
    TrailBatch batch;
    require(batch.draw(target, bodies, trails, camera, 1), "First trail frame was not built");
    require(!batch.draw(target, bodies, trails, camera, 1), "Unchanged trail geometry was rebuilt");
    addScreen(trails[0], camera, {210, 70});
    require(batch.draw(target, bodies, trails, camera, 2),
            "New trail sample did not invalidate cache");
    camera.x += 1e10;
    require(batch.draw(target, bodies, trails, camera, 2), "Pan did not invalidate trail cache");
    camera.zoom *= 2;
    require(batch.draw(target, bodies, trails, camera, 2), "Zoom did not invalidate trail cache");
    camera.resize({500, 300});
    require(batch.draw(target, bodies, trails, camera, 2), "Resize did not invalidate trail cache");
    require(batch.draw(target, {}, {}, camera, 3) && batch.cachedVertexCount() == 0,
            "Reset to an empty scene retained trail geometry");
}

template <typename Work> double elapsedMs(Work work) {
    const auto start = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
        .count();
}

void benchmarkTrailPreparation() {
    Camera camera;
    OrbitTrail trail;
    for (int i = 0; i < 1024; ++i)
        addScreen(trail, camera, {float(i) * 0.7f, 300});
    const auto body = atScreen(camera, {720, 300});
    std::vector<sf::Vertex> original((OrbitTrail::capacity + 1) * 2);
    TrailGeometry simplified;
    simplified.build(body, trail, camera); // Allocate reusable scratch storage.
    constexpr int iterations = 2000;
    volatile float checksum = 0;
    const double originalMs = elapsedMs([&] {
        for (int iteration = 0; iteration < iterations; ++iteration) {
            sf::Vector2f previous;
            for (std::size_t i = 0; i <= trail.count; ++i) {
                const auto point = i == trail.count
                                       ? camera.toScreen(body.getX(), body.getY())
                                       : camera.toScreen(trail.points[i].x, trail.points[i].y);
                const auto direction = i == 0 ? sf::Vector2f{} : point - previous;
                previous = point;
                const float length = std::hypot(direction.x, direction.y);
                const auto normal = length > 0.001f ? sf::Vector2f(-direction.y * 3 / length,
                                                                   direction.x * 3 / length)
                                                    : sf::Vector2f(0, 3);
                sf::Color color(74, 113, 129,
                                static_cast<unsigned char>(
                                    160.f * (1.f - float(trail.count - i) / OrbitTrail::capacity)));
                original[2 * i] = {point + normal, color};
                original[2 * i + 1] = {point - normal, color};
            }
            checksum = original[iteration % original.size()].position.x;
        }
    });
    const double simplifiedMs = elapsedMs([&] {
        for (int i = 0; i < iterations; ++i) {
            simplified.build(body, trail, camera);
            checksum = simplified.getVertices().front().position.x;
        }
    });
    std::cout << "Dense straight trail preparation, " << iterations << " iterations: " << originalMs
              << " ms original, " << simplifiedMs << " ms simplified; " << original.size() << " -> "
              << simplified.getVertices().size() << " submitted vertices.\n";
}

int main() {
    try {
        for (const sf::Vector2u viewport :
             {sf::Vector2u(800, 600), {500, 300}, {144, 600}, {1920, 1080}}) {
            const auto buttons = toolbarButtons(viewport);
            const auto panel = toolbarBounds(viewport);
            require(buttons.size() == toolbarActionCount && panel,
                    "Toolbar lost controls after wrapping");
            for (std::size_t i = 0; i < buttons.size(); ++i) {
                const auto& bounds = buttons[i].bounds;
                require(panel->contains(bounds.position) && bounds.position.x >= 0 &&
                            bounds.position.y >= 0 &&
                            bounds.position.x + bounds.size.x <= viewport.x &&
                            bounds.position.y + bounds.size.y <= viewport.y,
                        "Toolbar button is outside the viewport or panel");
                const auto center = bounds.position + bounds.size / 2.f;
                for (std::size_t j = 0; j < buttons.size(); ++j)
                    require(buttons[j].bounds.contains(center) == (i == j),
                            "Toolbar hitboxes overlap");
            }
        }
        require(toolbarButtons({100, 80}).empty() && !toolbarBounds({100, 80}) &&
                    toolbarButtons({0, 0}).empty(),
                "Tiny viewports must retain keyboard-only controls");
        PlanetSystem system;
        system.setBodies({Planet(0, 0, 0, 0, 1, 1)});
        SimulationSession session(system);
        require(session.preferences.mouseTool == MouseTool::Select &&
                    !toolbarEnabled(ToolbarAction::Step, session, false) &&
                    !toolbarEnabled(ToolbarAction::Edit, session, false),
                "Unsafe toolbar defaults");
        session.setPaused(true);
        session.selectBody(0);
        require(toolbarEnabled(ToolbarAction::Step, session, false) &&
                    toolbarEnabled(ToolbarAction::Edit, session, false) &&
                    !toolbarEnabled(ToolbarAction::Step, session, true),
                "Toolbar enablement disagrees with session state");
        session.beginLaunch(100, 0);
        require(!toolbarEnabled(ToolbarAction::Step, session, false),
                "Toolbar allows stepping during launch");
        session.cancelLaunch();
        const auto buttons = toolbarButtons({800, 600});
        for (const auto& button : buttons) {
            const auto center = button.bounds.position + button.bounds.size / 2.f;
            require(toolbarActionAt({800, 600}, center, session, false) == button.action,
                    "Toolbar click dispatched the wrong action");
        }
        const auto stepCenter = buttons[3].bounds.position + buttons[3].bounds.size / 2.f;
        require(!toolbarActionAt({800, 600}, stepCenter, session, true),
                "Busy step button still dispatches clicks");
        session.setPaused(false);
        require(!toolbarActionAt({800, 600}, stepCenter, session, false),
                "Running step button still dispatches clicks");
        session.selectBody(std::nullopt);
        const auto editCenter = buttons[4].bounds.position + buttons[4].bounds.size / 2.f;
        require(!toolbarActionAt({800, 600}, editCenter, session, false),
                "Unselected edit button still dispatches clicks");
        require(!toolbarActionAt({800, 600}, {1, 599}, session, false) &&
                    !toolbarActionAt({800, 600}, {300, 300}, session, false),
                "Toolbar padding or scene dispatched an action");
        checkMarkerPixels();
        checkTrails();
        checkTrailCache();
        benchmarkTrailPreparation();
        std::cout << "Marker pixel equivalence, trail simplification, clipping, turns and ring "
                     "wrap passed.\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
