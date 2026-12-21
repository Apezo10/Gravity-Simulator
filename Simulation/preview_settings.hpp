#pragma once
#include <array>
#include <cstddef>

// Presentation preferences: changing these never invalidates live physics.
class PreviewSettings {
    inline static constexpr std::array<int, 4> horizons{{1, 7, 30, 90}};
    std::size_t horizonIndex = horizons.size() - 1;
public:
    bool enabled = true;
    bool selectedOnly = false;

    int days() const { return horizons[horizonIndex]; }
    void cycleHorizon() { horizonIndex = (horizonIndex + 1) % horizons.size(); }
};
