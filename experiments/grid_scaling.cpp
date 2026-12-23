#include "grid.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string_view>

// No window or graphics context: measure CPU grid preparation during panning.
int main(int argc, char** argv) {
    const bool smoke = argc == 2 && std::string_view(argv[1]) == "--smoke";
    if (argc != 1 && !smoke) {
        std::cerr << "Usage: grid_scaling_benchmark [--smoke]\n";
        return 1;
    }
    try {
        std::cout << "width,height,bodies,median_rebuild_ms,distortion_wells,sample_spacing_px\n";
        for (auto viewport : {sf::Vector2u{800, 600}, sf::Vector2u{1920, 1080}}) {
            for (int count : {100, 1000, 3000, 10000}) {
                if (smoke && count != 100) continue;
                Camera camera;
                camera.resize(viewport);
                std::vector<Planet> bodies;
                for (int i = 0; i < count; ++i)
                    bodies.emplace_back((i % 100 - 50) * 5e10, (i / 100 - 50) * 5e10,
                        0, 0, 1000, 1e12);
                Grid grid;
                grid.updateGrid(bodies, camera); // Untimed allocation/warmup.
                std::vector<double> times;
                for (int run = 0; run < (smoke ? 1 : 5); ++run) {
                    camera.x += 1e8;
                    const auto start = std::chrono::steady_clock::now();
                    if (!grid.updateGrid(bodies, camera))
                        throw std::runtime_error("Panning failed to refresh grid.");
                    times.push_back(std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - start).count());
                    if (grid.distortionWellCount() > 64 || grid.getLineVertices().empty())
                        throw std::runtime_error("Grid lost geometry or exceeded its well budget.");
                    for (const auto& vertex : grid.getLineVertices())
                        if (!std::isfinite(vertex.position.x) || !std::isfinite(vertex.position.y))
                            throw std::runtime_error("Grid produced nonfinite geometry.");
                }
                std::sort(times.begin(), times.end());
                std::cout << viewport.x << ',' << viewport.y << ',' << count << ','
                    << times[times.size() / 2] << ',' << grid.distortionWellCount() << ','
                    << grid.samplingSpacing() << '\n';
            }
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
