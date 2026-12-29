#include "renderer.hpp"
#include "async_accuracy.hpp"
#include "async_trajectory_preview.hpp"
#include "body_marker_batch.hpp"
#include "body_markers.hpp"
#include "grid.hpp"
#include "performance_stats.hpp"
#include "preview_batch.hpp"
#include "simulation_throughput.hpp"
#include "trail_batch.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

using namespace std;

namespace {
class StatusDisplay {
    sf::Text text;
    sf::RectangleShape background;
    string contents;
    AsyncAccuracy accuracyWorker;

  public:
    explicit StatusDisplay(const sf::Font& font) : text(font, "", 14) {
        contents.reserve(2048);
        text.setPosition({12, 10});

        background.setPosition({6, 6});
        background.setFillColor(sf::Color(12, 16, 24, 220));
    }

    bool contains(sf::Vector2f point) const { return background.getGlobalBounds().contains(point); }

    void draw(sf::RenderWindow& window, const SimulationSession& session,
              const PerformanceStats& performance, const string& previewError, bool previewLimited,
              double achievedDaysPerSecond, bool physicsBusy, double forecastProgress,
              bool forecastComplete) {
        char row[320];
        snprintf(row, sizeof(row), "%s | %.2gx | Day %.2f | %zu bodies\n",
                 session.pendingLaunch() ? "Aiming" : (session.isPaused() ? "Paused" : "Running"),
                 session.speed(), session.elapsedTime() / 86400.0,
                 session.getSystem().getBodies().size());
        contents = row;
        snprintf(row, sizeof(row), "Achieved: %.3f days/s | Physics: %s\n", achievedDaysPerSecond,
                 physicsBusy ? "working"
                             : (session.isPaused() || session.pendingLaunch() ? "held" : "idle"));
        contents += row;
        contents += session.preferences.mouseTool == MouseTool::Select
                        ? "Tool: Select (1) | Launch (2)"
                        : "Tool: Launch (2) | Select (1)";
        contents += session.preferences.showGrid ? " | Grid: On (G)\n" : " | Grid: Off (G)\n";
        contents += session.getSystem().usesApproximateGravity()
                        ? "Gravity: Barnes-Hut (O, approximate) | F4: check drift\n"
                        : "Gravity: Exact (O)\n";
        if (session.getSystem().accuracyLimitReached()) {
            contents += "WARNING: Accuracy limit reached; results may be unreliable.\n";
            contents +=
                session.getSystem().usesFineSteps()
                    ? "Fine steps also have a limit. Reset/load a less extreme scene.\n"
                    : "Press P for fine steps; restart/load known-good initial conditions.\n";
        }
        if (previewLimited)
            contents += "WARNING: Forecast accuracy limit reached.\n";
        contents += session.preferences.showHelp
                        ? "F1: hide help | Space: pause | N: step (paused)\n"
                        : "F1: show help | Space: pause | N: step (paused)\n";
        if (session.preferences.showHelp) {
            contents += session.getSystem().usesFineSteps()
                            ? "P: integration = Fine (up to 16384 substeps)\n"
                            : "P: integration = Standard (up to 4096 substeps)\n";
            contents += "Up/Down: speed | R: reset | Home: fit all bodies\n"
                        "Select: click or Tab/Shift+Tab | F: follow | Esc: deselect\n"
                        "F2: edit selected body | Ctrl+Z: undo launch/edit\n"
                        "Launch tool: left-drag | Right-drag: pan | Wheel: zoom\n"
                        "F3: performance | F4: accuracy | F5: save | F9: load\n"
                        "T: preview on/off | H: horizon | B: all/selected paths\n"
                        "Q/E: mass /10 or x10 | Z/X: radius /2 or x2\n";
        } else {
            contents += session.getSystem().usesFineSteps() ? "Integration: Fine | "
                                                            : "Integration: Standard | ";
            contents += "F2: edit selected body | Ctrl+Z: undo\n";
        }
        snprintf(row, sizeof(row), "Next launch: %.3e kg | Radius: %.3e m\n",
                 session.asteroidMass(), session.asteroidRadius());
        contents += row;

        if (!session.fileStatus.empty())
            contents += session.fileStatus + "\n";
        if (!previewError.empty())
            contents += "Forecast failed: " + previewError + "\n";

        accuracyWorker.update(session);
        if (session.preferences.showAccuracy && !accuracyWorker.result())
            contents += "Accuracy: calculating...\n";
        if (session.preferences.showAccuracy && accuracyWorker.result()) {
            const auto& result = *accuracyWorker.result();
            const auto& accuracy = result.accuracy;
            const auto& baseline = result.baseline;
            contents += "Accuracy: since last reset, launch or merge\n";
            snprintf(row, sizeof(row), "Sample: day %.2f\n", result.elapsedSeconds / 86400.0);
            contents += row;
            if (accuracy.energyDefined && baseline.energyDefined) {
                const double drift = accuracy.energy - baseline.energy;
                snprintf(row, sizeof(row), "Energy: %.3e J | Drift: %+.3e J\n", accuracy.energy,
                         drift);
                contents += row;
                if (baseline.energyScale > 0) {
                    snprintf(row, sizeof(row), "Relative drift: %+.3e (K + |U| scale)\n",
                             drift / baseline.energyScale);
                    contents += row;
                }
            } else
                contents += "Energy: undefined for coincident/extreme bodies\n";
            const auto momentumDrift = measureMomentumDrift(accuracy, baseline);
            if (accuracy.momentumDefined) {
                snprintf(row, sizeof(row), "Momentum: (%.3e, %.3e) kg m/s\n", accuracy.momentumX,
                         accuracy.momentumY);
                contents += row;
            } else
                contents += "Momentum: undefined for extreme bodies\n";
            if (momentumDrift.defined) {
                snprintf(row, sizeof(row), "Momentum drift: %.3e kg m/s\n",
                         momentumDrift.magnitude);
                contents += row;
                if (momentumDrift.relativeDefined) {
                    snprintf(row, sizeof(row), "Relative momentum drift: %.3e (sum |p| scale)\n",
                             momentumDrift.relative);
                    contents += row;
                }
            } else
                contents += "Momentum drift: undefined for extreme bodies\n";
            snprintf(row, sizeof(row), "Merge kinetic loss: %.3e J\n", result.collisionLoss);
            contents += row;
        }

        if (session.preferences.showPerformance) {
            const auto& p = performance.average;
            snprintf(row, sizeof(row),
                     "%.1f FPS | Frame: %.2f ms (0.5 s average)\n"
                     "CPU ms: Physics %.3f | Render submission %.3f\n"
                     "Render breakdown: Grid %.3f | Trails %.3f | Preview %.3f\n",
                     performance.fps, p.frameMs, p.physicsMs, p.renderMs, p.gridMs, p.trailsMs,
                     p.previewMs);
            contents += row;
        }

        if (session.isPaused() || session.pendingLaunch()) {
            if (!session.preferences.previewSettings.enabled)
                contents += "Forecast: off (T)\n";
            else if (!session.wantsPreview())
                contents += "Forecast: select a body, or choose Paths: All (B)\n";
            else {
                snprintf(row, sizeof(row), "Forecast: %.0f%% (%s)\n", forecastProgress * 100,
                         !previewError.empty() ? "failed"
                                               : (forecastComplete ? "complete" : "working"));
                contents += row;
                contents += "Dotted forecast: up to " +
                            std::to_string(session.preferences.previewSettings.days()) +
                            " days (H) | ";
                contents +=
                    session.pendingLaunch()
                        ? "launch path\n"
                        : (session.preferences.previewSettings.selectedOnly ? "selected body (B)\n"
                                                                            : "all bodies (B)\n");
            }
        }

        if (session.pendingLaunch()) {
            snprintf(row, sizeof(row), "Launch: %.1f km/s | Release: launch | Esc: cancel\n",
                     hypot(session.pendingLaunch()->vx, session.pendingLaunch()->vy) / 1000.0);
            contents += row;
        }

        if (session.selectedBody() &&
            *session.selectedBody() < session.getSystem().getBodies().size()) {
            const auto& body = session.getSystem().getBodies()[*session.selectedBody()];
            contents +=
                "\n" + body.getName() + (session.preferences.following ? " (following)\n" : "\n");
            snprintf(row, sizeof(row), "Mass: %.3e kg | Speed: %.2f km/s\nPosition: (%.3e, %.3e) m",
                     body.getMass(), hypot(body.getXVelocity(), body.getYVelocity()) / 1000.0,
                     body.getX(), body.getY());
            contents += row;
        } else {
            contents += "\nSelect tool: click a body to inspect it.";
        }

        text.setString(contents);
        auto bounds = text.getLocalBounds();
        background.setSize({bounds.size.x + 18, bounds.size.y + 18});
        window.draw(background);
        window.draw(text);
    }
};

} // namespace

struct Renderer::Impl {
    Grid grid;
    StatusDisplay statusDisplay;
    PerformanceStats performance;
    SimulationThroughput throughput;
    BodyMarkers markers;
    AsyncTrajectoryPreview preview;
    vector<Planet> previewBodies;
    vector<vector<PredictedPoint>> retainedPreviewPaths;
    bool previewReady = false;
    std::uint64_t previewRevision = 0;
    sf::Clock previewRefresh;
    bool previewWasLaunching = false;
    int previewDays = 0;
    bool previewApproximateGravity = false;
    std::optional<std::size_t> previewTrackedBody;

    PreviewBatch previewBatch;
    std::uint64_t previewGeometryRevision = 0;

    TrailBatch trailBatch;
    BodyMarkerBatch bodyBatch;
    explicit Impl(const sf::Font& font) : statusDisplay(font) {}
    void drawGrid(sf::RenderWindow& window, const vector<Planet>& bodies, const Camera& camera,
                  bool enabled) {

        // Update the decorative grid before drawing it.
        grid.updateGrid(bodies, camera, std::chrono::steady_clock::now(), enabled);
        if (!enabled)
            return;

        const auto& vertices = grid.getLineVertices();
        window.draw(vertices.data(), vertices.size(), sf::PrimitiveType::Lines);
    }

    void drawTrails(sf::RenderWindow& window, const vector<Planet>& bodies,
                    const vector<OrbitTrail>& trails, const Camera& camera,
                    std::uint64_t revision) {
        trailBatch.draw(window, bodies, trails, camera, revision);
    }

    void drawPreview(sf::RenderWindow& window, const SimulationSession& session,
                     const Camera& camera) {
        if (!session.wantsPreview()) {
            if (previewReady)
                preview.cancel();
            previewReady = false;
            retainedPreviewPaths.clear();
            previewBatch.clear();
            previewBodies.clear();
            return;
        }

        const bool launching = session.pendingLaunch().has_value();
        // Aiming always records the draft asteroid. Selected-only mode still
        // integrates every body, but stores samples only for the chosen identity.
        const auto trackedBody =
            launching ? std::optional<std::size_t>(session.getSystem().getBodies().size())
                      : (session.preferences.previewSettings.selectedOnly ? session.selectedBody()
                                                                          : std::nullopt);
        // Solver changes replace forecasts immediately, even during throttled
        // aiming refreshes, and must not retain a path from the other solver.
        const bool settingsChanged =
            previewDays != session.preferences.previewSettings.days() ||
            previewTrackedBody != trackedBody ||
            previewApproximateGravity != session.getSystem().usesApproximateGravity();
        const bool modeChanged = launching != previewWasLaunching;
        // Selection leaves the physics revision unchanged. All-body forecasts
        // continue; selected-only forecasts restart through trackedBody above.
        const bool stateChanged = previewRevision != session.stateRevision();

        // Replace outdated forecasts at most ten times a second while aiming.
        // Keep the previous aiming path until replacement samples are ready.
        const bool propertiesChanged =
            launching && !previewBodies.empty() &&
            (previewBodies.back().getMass() != session.pendingLaunch()->mass ||
             previewBodies.back().getRadius() != session.pendingLaunch()->radius);
        const bool refreshDue = propertiesChanged || !launching ||
                                previewRefresh.getElapsedTime().asMilliseconds() >= 100;

        if (!previewReady || modeChanged || settingsChanged || (stateChanged && refreshDue)) {
            PlanetSystem forecast = session.getSystem();

            if (session.pendingLaunch()) {
                const auto& launch = *session.pendingLaunch();
                launch.addTo(forecast);
            }

            if (previewReady && launching && !modeChanged && !settingsChanged &&
                !propertiesChanged && forecast.getBodies().size() == previewBodies.size()) {
                if (preview.hasSamples())
                    retainedPreviewPaths = preview.paths;
            } else {
                retainedPreviewPaths.clear();
            }
            previewBodies = forecast.getBodies();
            preview.begin(forecast, session.preferences.previewSettings.days(), trackedBody);
            previewDays = session.preferences.previewSettings.days();
            previewApproximateGravity = session.getSystem().usesApproximateGravity();
            previewTrackedBody = trackedBody;
            ++previewGeometryRevision;
            previewRevision = session.stateRevision();
            previewReady = true;
            previewWasLaunching = launching;
            previewRefresh.restart();
        }

        if (preview.advance())
            ++previewGeometryRevision;
        if (preview.hasSamples())
            retainedPreviewPaths.clear();

        const auto& visiblePaths =
            retainedPreviewPaths.empty() ? preview.paths : retainedPreviewPaths;
        previewBatch.draw(window, previewBodies, visiblePaths, camera, previewGeometryRevision,
                          trackedBody, launching);
    }

    void drawLaunch(sf::RenderWindow& window, const SimulationSession& session,
                    const Camera& camera) {
        if (!session.pendingLaunch())
            return;

        const auto& launch = *session.pendingLaunch();
        const auto start = camera.toScreen(launch.x, launch.y);
        const sf::Vector2f direction(
            static_cast<float>(launch.vx / AsteroidLaunch::speedPerPixel),
            static_cast<float>(-launch.vy / AsteroidLaunch::speedPerPixel));
        const auto end = start + direction;
        const sf::Color color(255, 190, 100);

        const double radiusPixels = launch.radius * camera.zoom / SCALE;
        // Avoid building a huge off-screen outline when zoomed far into a body.
        if (radiusPixels >= 6 &&
            radiusPixels <= 2.0 * std::max(camera.viewport.x, camera.viewport.y)) {
            const float radius = static_cast<float>(radiusPixels);
            sf::CircleShape footprint(radius, 96);
            footprint.setOrigin({radius, radius});
            footprint.setPosition(start);
            footprint.setFillColor(sf::Color::Transparent);
            footprint.setOutlineColor(sf::Color(255, 190, 100, 110));
            footprint.setOutlineThickness(1.f);
            window.draw(footprint);
        }

        sf::CircleShape marker(5.0f, 24);
        marker.setOrigin({5.0f, 5.0f});
        marker.setPosition(start);
        marker.setFillColor(sf::Color(255, 165, 0, 100));
        marker.setOutlineColor(color);
        marker.setOutlineThickness(1.5f);
        window.draw(marker);

        const float length = hypot(direction.x, direction.y);
        if (length < 3.0f)
            return;

        const auto unit = direction / length;
        const sf::Vector2f normal(-unit.y, unit.x);
        const float headSize = min(10.0f, length * 0.4f);

        const array<sf::Vertex, 6> arrow = {
            {{start, color},
             {end, color},
             {end, color},
             {end - unit * headSize + normal * headSize * 0.5f, color},
             {end, color},
             {end - unit * headSize - normal * headSize * 0.5f, color}}};
        window.draw(arrow.data(), arrow.size(), sf::PrimitiveType::Lines);
    }

    void drawBodies(sf::RenderWindow& window, const vector<Planet>& bodies, const Camera& camera) {
        bodyBatch.build(bodies, camera);
        bodyBatch.draw(window);
    }

    void drawSelection(sf::RenderWindow& window, const SimulationSession& session,
                       const Camera& camera) {
        const auto& bodies = session.getSystem().getBodies();

        if (session.selectedBody() && *session.selectedBody() < bodies.size()) {
            const auto& body = bodies[*session.selectedBody()];
            auto& planet = markers.selection(body);
            planet.setPosition(camera.toScreen(body.getX(), body.getY()));
            planet.setFillColor(sf::Color::Transparent);
            planet.setOutlineColor(sf::Color::White);
            window.draw(planet);
        }
    }

    void draw(sf::RenderWindow& window, const SimulationSession& session, const Camera& camera,
              double frameMs, double physicsMs, bool physicsBusy) {
        const auto renderStart = std::chrono::steady_clock::now();
        const auto& bodies = session.getSystem().getBodies();
        PerformanceSample sample;
        sample.frameMs = frameMs;
        sample.physicsMs = physicsMs;
        sample.gridMs = measureMilliseconds(
            [&] { drawGrid(window, bodies, camera, session.preferences.showGrid); });
        sample.trailsMs = measureMilliseconds([&] {
            drawTrails(window, bodies, session.getTrails(), camera, session.stateRevision());
        });
        sample.previewMs = measureMilliseconds([&] { drawPreview(window, session, camera); });
        drawBodies(window, bodies, camera);
        drawSelection(window, session, camera);
        drawLaunch(window, session, camera);
        throughput.observe(frameMs, session.elapsedTime(), session.accuracyInterval(),
                           !session.isPaused() && !session.pendingLaunch());
        statusDisplay.draw(window, session, performance, preview.error(),
                           preview.accuracyLimitReached(), throughput.daysPerSecond, physicsBusy,
                           preview.completionFraction(), preview.isComplete());
        // Include markers and HUD (including accuracy calculations), which
        // are absent from the component timers. Presentation and frame-cap
        // waiting happen in main, outside this render-submission measurement.
        sample.renderMs = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - renderStart)
                              .count();
        performance.add(sample);
    }
};
Renderer::Renderer(const sf::Font& font) : impl(std::make_unique<Impl>(font)) {}
Renderer::~Renderer() = default;
bool Renderer::hudContains(sf::Vector2f point) const {
    return impl->statusDisplay.contains(point);
}
void Renderer::draw(sf::RenderWindow& window, const SimulationSession& session,
                    const Camera& camera, double frameMs, double physicsMs, bool physicsBusy) {
    impl->draw(window, session, camera, frameMs, physicsMs, physicsBusy);
}

optional<size_t> Renderer::pickBody(sf::Vector2f mouse, const vector<Planet>& bodies,
                                    const Camera& camera) const {

    // Select the topmost visible marker when markers overlap.
    for (size_t i = bodies.size(); i-- > 0;) {
        const auto point = camera.toScreen(bodies[i].getX(), bodies[i].getY());

        if (hypot(mouse.x - point.x, mouse.y - point.y) <= displayRadius(bodies[i]) + 5) {
            return i;
        }
    }

    return nullopt;
}
