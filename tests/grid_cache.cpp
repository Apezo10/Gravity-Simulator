#include "grid.hpp"
#include <iostream>
#include <stdexcept>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Original per-point calculation checks that caching preserves the appearance.
sf::Vector2f originalPoint(float x, float y, const std::vector<Planet>& bodies,
    const Camera& camera) {
    const auto world = camera.toWorld({x, y});
    double dxTotal = 0, dyTotal = 0;

    for (const auto& body : bodies) {
        const double dx = body.getX() - world.x;
        const double dy = body.getY() - world.y;
        const double distance = std::max(std::hypot(dx, dy), 10.0 * SCALE);
        const double factor = std::log1p(std::max(0.0, body.getMass()) / 5.972e24) / std::log(2.0);
        double depth = 15.0 * SCALE * factor / (1.0 + factor);
        if (body.isBlackHole()) depth *= 10.0;

        const double strength = std::min(depth / (1.0 + distance / (80.0 * SCALE)), 0.9 * distance);
        dxTotal += strength * dx / distance;
        dyTotal += strength * dy / distance;
    }

    const double displacement = std::hypot(dxTotal, dyTotal);
    const double limit = 150.0 * SCALE;
    if (displacement > limit) {
        dxTotal *= limit / displacement;
        dyTotal *= limit / displacement;
    }

    return camera.toScreen(world.x + dxTotal, world.y + dyTotal);
}

void checkAdaptiveGrid() {
    Grid grid;
    Camera camera;
    auto now = std::chrono::steady_clock::time_point{};
    // Co-located clusters have an exact depth-weighted representation. Include
    // off-screen clusters to catch accidentally discarded distant influences.
    std::vector<Planet> clusters;
    for (double x : {-2e12, 2e12})
        for (double y : {-2e12, 2e12})
            for (int i = 0; i < 25; ++i)
                clusters.emplace_back(x, y, 0, 0, 1, 1e22);
    grid.updateGrid(clusters, camera, now);
    require(grid.distortionWellCount() == 4, "Spatial clusters were lost or not combined");
    for (std::size_t line = 0; line < grid.getVerticalLines().size(); ++line) {
        const auto& points = grid.getVerticalLines()[line];
        for (std::size_t point = 0; point < points.size(); ++point) {
            const auto expected = originalPoint(line * 50.f, point * float(grid.samplingSpacing()), clusters, camera);
            const auto actual = points[point].position;
            require(std::hypot(actual.x - expected.x, actual.y - expected.y) < 0.001,
                "Depth-weighted clusters changed an exactly representable field");
        }
    }

    std::vector<Planet> population;
    for (int i = 0; i < 10000; ++i)
        population.emplace_back((i % 100 - 50) * 5e10, (i / 100 - 50) * 5e10,
            1, 0, 1000, i % 2 ? 1e12 : 1e26);
    camera.resize({1920, 1080});
    require(grid.updateGrid(population, camera, now), "Large scene did not refresh immediately");
    require(grid.distortionWellCount() <= 64 && grid.samplingSpacing() > 5,
        "Large scene did not bound wells and adapt sampling");
    std::size_t samples = 0;
    for (const auto* lines : {&grid.getVerticalLines(), &grid.getHorizontalLines()})
        for (const auto& line : *lines) samples += line.size();
    require(samples * grid.distortionWellCount() <= 200000,
        "1080p large scene exceeded the distortion work budget");
    require(!grid.updateGrid(population, camera, now), "Unchanged aggregate rebuilt every frame");
    population[0].advancePosition(1800);
    require(!grid.updateGrid(population, camera, now), "Aggregate motion bypassed refresh throttle");
    now += std::chrono::milliseconds(34);
    require(grid.updateGrid(population, camera, now), "Aggregate retained stale positions");
    for (int frame = 0; frame < 4; ++frame) {
        camera.x += 1e10;
        camera.zoom *= 1.25;
        require(grid.updateGrid(population, camera, now), "Camera change left a stale aggregate");
        for (const auto& vertex : grid.getLineVertices())
            require(std::isfinite(vertex.position.x) && std::isfinite(vertex.position.y),
                "Aggregate generated nonfinite grid coordinates");
    }
    require(!grid.updateGrid(population, camera, now, false) && grid.getLineVertices().empty(),
        "Hidden grid retained drawable geometry");
    camera.x += 1e10;
    population.clear();
    population.emplace_back(camera.x, 0, 0, 0, 1, 1e30);
    require(!grid.updateGrid(population, camera, now, false), "Hidden grid performed a rebuild");
    require(grid.updateGrid(population, camera, now) && grid.distortionWellCount() == 1 &&
        grid.samplingSpacing() == 5, "Re-enabled grid retained stale groups or coarse detail");
    require(!grid.getLineVertices().empty(), "Re-enabled grid stayed invisible");
}

int main() {
    try {
        checkAdaptiveGrid();
        Grid grid;
        Camera camera;
        auto now = std::chrono::steady_clock::time_point{};
        std::vector<Planet> bodies = {
            Planet(0, 0, 20, 0, 1, 1.9885e30),
            Planet(1.5e11, 1e10, 0, 0, 1, 5.972e24)
        };

        require(grid.updateGrid(bodies, camera, now), "First frame was not built");
        require(!grid.updateGrid(bodies, camera, now), "Unchanged grid was rebuilt");

        bodies[0].advancePosition(1800);
        const auto cachedPoint = grid.getVerticalLines()[0][0].position;
        now += std::chrono::milliseconds(16);
        require(!grid.updateGrid(bodies, camera, now), "Motion rebuilt grid before refresh deadline");
        require(grid.getVerticalLines()[0][0].position == cachedPoint, "Throttled grid changed vertices");
        bodies[0].advancePosition(1800);
        now += std::chrono::microseconds(17333);
        require(grid.updateGrid(bodies, camera, now), "Pending movement did not refresh at deadline");
        require(std::hypot(grid.getVerticalLines()[0][0].position.x - originalPoint(0, 0, bodies, camera).x,
            grid.getVerticalLines()[0][0].position.y - originalPoint(0, 0, bodies, camera).y) < 0.001f,
            "Refresh used stale body positions");
        camera.x += 1e10;
        require(grid.updateGrid(bodies, camera, now), "Camera X did not refresh grid");
        camera.y -= 2e10;
        require(grid.updateGrid(bodies, camera, now), "Camera Y did not refresh grid");
        camera.zoom = 2;
        require(grid.updateGrid(bodies, camera, now), "Zoom did not refresh grid");

        bodies[1] = Planet(1.5e11, 1e10, 0, 0, 1, 1e31);
        require(grid.updateGrid(bodies, camera, now), "Mass change did not refresh grid");
        bodies[1] = Planet(1.5e11, 1e10, 0, 0, 1, 1e31, {}, true);
        require(grid.updateGrid(bodies, camera, now), "Black hole change did not refresh grid");

        for (double zoom : {0.01, 1.0, 2.0, 10000.0}) {
            camera.zoom = zoom;
            grid.updateGrid(bodies, camera, now);
            std::size_t segmentVertex = 0;
            for (int axis = 0; axis < 2; ++axis) {
                const auto& lines = axis == 0 ? grid.getVerticalLines() : grid.getHorizontalLines();

                for (std::size_t line = 0; line < lines.size(); ++line) {
                    for (std::size_t point = 0; point < lines[line].size(); ++point) {
                        const float x = axis == 0 ? line * 50.0f : point * 5.0f;
                        const float y = axis == 0 ? point * 5.0f : line * 50.0f;
                        const auto expected = originalPoint(x, y, bodies, camera);
                        const auto actual = lines[line][point].position;
                        require(std::hypot(actual.x - expected.x, actual.y - expected.y) < 0.001f,
                            "Cached grid changed the original appearance");
                        if (point > 0) {
                            const auto& vertices = grid.getLineVertices();
                            require(segmentVertex + 1 < vertices.size(), "Missing grid segment");
                            require(vertices[segmentVertex++].position == lines[line][point - 1].position,
                                "Grid segment begins on the wrong line");
                            require(vertices[segmentVertex++].position == actual,
                                "Grid segment ends at the wrong point");
                        }
                    }
                }
            }
            require(segmentVertex == grid.getLineVertices().size(), "Extra grid segments");
            }

            camera.dragging = true;
            require(!grid.updateGrid(bodies, camera, now), "Drag flag unnecessarily refreshed grid");
            bodies.emplace_back(0, 0, 0, 0, 1, 1e12);
            require(grid.updateGrid(bodies, camera, now), "Added body did not refresh grid");
            bodies.clear();
            require(grid.updateGrid(bodies, camera, now), "Removed bodies did not refresh grid");
            require(!grid.updateGrid(bodies, camera, now), "Empty grid was not cached");

            for (const sf::Vector2u size : {sf::Vector2u{1280, 720},
                    sf::Vector2u{603, 901}, sf::Vector2u{1, 1}, sf::Vector2u{800, 600}}) {
                camera.resize(size);
                require(grid.updateGrid(bodies, camera, now), "Resize did not refresh paused grid");
                require(!grid.updateGrid(bodies, camera, now), "Resized grid was not cached");
                const auto center = camera.toScreen(camera.x, camera.y);
                require(center == sf::Vector2f(size.x * 0.5f, size.y * 0.5f),
                    "Camera target is not centered after resize");
                const sf::Vector2f cursor(size.x * 0.25f, size.y * 0.75f);
                const auto before = camera.toWorld(cursor);
                camera.scroll(1, cursor);
                const auto after = camera.toWorld(cursor);
                require(std::hypot(before.x - after.x, before.y - after.y) < 0.01,
                    "Zoom moved the world point under the cursor");
                const auto projected = camera.toScreen(after.x, after.y);
                require(std::hypot(projected.x - cursor.x, projected.y - cursor.y) < 0.001,
                    "Screen/world conversion changed after resize");
                camera.reset();
                require(camera.viewport == size, "Reset discarded window size");
                require(camera.toScreen(SCALE, 0).x - camera.toScreen(0, 0).x == 1.f &&
                    camera.toScreen(0, 0).y - camera.toScreen(0, SCALE).y == 1.f,
                    "Resize changed pixel scale or aspect ratio");
                grid.updateGrid(bodies, camera, now);
                require(grid.getVerticalLines().front().back().position.y >= size.y &&
                    grid.getHorizontalLines().front().back().position.x >= size.x,
                    "Grid does not cover resized window");
                for (const auto& vertex : grid.getLineVertices()) {
                    require(std::isfinite(vertex.position.x) && std::isfinite(vertex.position.y),
                        "Resized grid contains invalid vertices");
                }
                camera.resize({0, 0});
                require(camera.viewport == size, "Zero-size resize discarded valid viewport");
            }

            // Fit both axes across window shapes, including systems beyond manual zoom's old limit.
            for (const sf::Vector2u size : {sf::Vector2u{800, 600}, sf::Vector2u{1600, 500},
                                           sf::Vector2u{400, 900}}) {
                camera.resize(size);
                for (double distance : {1e8, 1e12, 1e18, 1e308}) {
                    std::vector<Planet> spread = {
                        Planet(-distance, -distance * 0.25, 0, 0, 1, 1),
                        Planet(distance, distance * 0.5, 0, 0, 1, 1),
                        Planet(0, 0, 0, 0, 1, 1)};
                    camera.dragging = true;
                    require(camera.fitBodies(spread), "Valid system did not fit");
                    require(!camera.dragging && std::isfinite(camera.zoom) && camera.zoom > 0,
                        "Fit retained drag or invalid zoom");
                    for (const auto& body : spread) {
                        const auto point = camera.toScreen(body.getX(), body.getY());
                        require(point.x >= 39 && point.x <= size.x - 39 &&
                                point.y >= 39 && point.y <= size.y - 39,
                            "Fitted body lies outside padded viewport");
                    }
                }
            }
            camera.resize({800, 600});
            require(camera.fitBodies({Planet(1e12, -2e12, 0, 0, 1, 1)}), "Single body did not fit");
            require(camera.toScreen(1e12, -2e12) == sf::Vector2f(400, 300) && camera.zoom == 1,
                "Single body was not centered at a useful scale");
            const Camera beforeEmpty = camera;
            require(!camera.fitBodies({}) && camera.x == beforeEmpty.x && camera.zoom == beforeEmpty.zoom,
                "Empty fit changed camera");
            const double nan = std::numeric_limits<double>::quiet_NaN();
            require(!camera.fitBodies({Planet(nan, 0, 0, 0, 1, 1)}),
                "Invalid body poisoned fit");
            require(camera.fitBodies({Planet(5, 10, 0, 0, 1, 1), Planet(5, 10, 0, 0, 1, 1)}),
                "Coincident bodies did not fit");
            require(camera.zoom == 1, "Coincident fit produced excessive zoom");
            camera.fitBodies({Planet(-1e18, 0, 0, 0, 1, 1), Planet(1e18, 0, 0, 0, 1, 1)});
            const double fittedZoom = camera.zoom;
            camera.scroll(1, {400, 300});
            require(std::abs(camera.zoom / fittedZoom - 1.25) < 1e-12,
                "Manual zoom jumped after fitting a distant system");

            camera.reset();
            const sf::Vector2f cursor{200, 450};
            const auto anchored = camera.toWorld(cursor);
            for (int i = 0; i < 100; ++i) camera.scroll(-100, cursor);
            require(camera.zoom == 1e-6 && std::isfinite(camera.x) && std::isfinite(camera.y),
                "Repeated zoom-out exceeded safe limits");
            const auto atLimit = camera.toWorld(cursor);
            require(std::hypot(atLimit.x - anchored.x, atLimit.y - anchored.y) < 1,
                "Zoom limit moved the world point under the cursor");
            camera.scroll(1, cursor);
            require(camera.zoom > 1e-6, "Camera cannot zoom back in from lower limit");
            const Camera beforeInvalid = camera;
            camera.scroll(std::numeric_limits<float>::quiet_NaN(), cursor);
            camera.scroll(1, {std::numeric_limits<float>::infinity(), 0});
            require(camera.zoom == beforeInvalid.zoom && camera.x == beforeInvalid.x &&
                    camera.y == beforeInvalid.y, "Invalid scroll input changed camera");

            camera.zoom = 1e-298;
            camera.x = camera.y = 0;
            const float huge = std::numeric_limits<float>::max();
            camera.scroll(1, {huge, 0});
            require(camera.zoom == 1e-298 && camera.x == 0 && camera.y == 0,
                "Overflowing scroll partially changed camera");
            camera.lastMouse = {0, 0};
            camera.drag({huge, 0});
            require(camera.x == 0 && camera.y == 0 && camera.lastMouse == sf::Vector2f(0, 0),
                "Overflowing drag changed camera");

            std::cout << "Grid cache invalidation and vertex equivalence passed.\n";
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
