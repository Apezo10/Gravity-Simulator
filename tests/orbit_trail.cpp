#include "session_test_access.hpp"
#include <array>
#include <iostream>
#include <stdexcept>
#include <type_traits>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static_assert(std::is_nothrow_move_constructible_v<OrbitTrail>);
static_assert(std::is_nothrow_move_assignable_v<OrbitTrail>);

void checkRingAndGrowth() {
    OrbitTrail trail;
    std::array<WorldPoint, OrbitTrail::capacity> reference{};
    require(trail.points.empty() && trail.points.capacity() == 0 && trail.count == 0 && trail.next == 0,
        "Empty trail allocated sample storage");
    WorldPoint* fullStorage = nullptr;
    std::size_t allocations = 0;
    for (std::size_t i = 0; i < OrbitTrail::capacity * 4 + 17; ++i) {
        const WorldPoint point{static_cast<double>(i), -static_cast<double>(i)};
        const auto oldCapacity = trail.points.capacity();
        trail.addPoint(point);
        reference[i % OrbitTrail::capacity] = point;
        if (trail.points.capacity() != oldCapacity) ++allocations;
        const auto count = std::min(i + 1, OrbitTrail::capacity);
        require(trail.count == count && trail.points.size() == count &&
            trail.next == (i + 1) % OrbitTrail::capacity && trail.points.capacity() <= OrbitTrail::capacity,
            "Growing trail changed ring indices, size or storage bound");
        for (std::size_t j = 0; j < count; ++j)
            require(trail.points[j].x == reference[j].x && trail.points[j].y == reference[j].y,
                "Trail differs from the original fixed-size ring");
        // Validate the chronological indexing used by TrailGeometry too.
        const auto oldest = (trail.next + OrbitTrail::capacity - trail.count) % OrbitTrail::capacity;
        for (std::size_t j = 0; j < count; ++j)
            require(trail.points[(oldest + j) % OrbitTrail::capacity].x == static_cast<double>(i + 1 - count + j),
                "Trail lost chronological samples while growing or wrapping");
        if (count == OrbitTrail::capacity) {
            if (!fullStorage) fullStorage = trail.points.data();
            require(trail.points.data() == fullStorage, "Full trail allocated while overwriting the ring");
        }
    }
    require(allocations <= 11, "Trail allocated per point instead of growing geometrically");
}

void checkOwnership() {
    OrbitTrail original;
    for (std::size_t i = 0; i < OrbitTrail::capacity + 13; ++i)
        original.addPoint({static_cast<double>(i), 0});
    auto copied = original;
    const auto index = original.next;
    const auto before = original.points[index].x;
    copied.addPoint({-123, 456});
    require(original.points[index].x == before && copied.points[index].x == -123 &&
        copied.points.data() != original.points.data(), "Copied trails shared mutable storage");
    OrbitTrail assigned;
    assigned = original;
    require(assigned.points.data() != original.points.data() && assigned.count == original.count &&
        assigned.next == original.next, "Copy assignment lost the ring or shared storage");
    auto* storage = original.points.data();
    OrbitTrail moved(std::move(original));
    require(moved.points.data() == storage && original.count == 0 && original.next == 0 && original.points.empty(),
        "Moving a trail copied its buffer or left an unusable source");
    original.addPoint({1, 2});
    require(original.count == 1 && original.points[0].x == 1, "Moved-from trail could not be reused");
    original = std::move(moved);
    require(original.points.data() == storage && moved.count == 0 && moved.next == 0 && moved.points.empty(),
        "Move assignment failed to transfer ownership");
    original = OrbitTrail{};
    require(original.points.capacity() == 0 && original.count == 0, "Clearing a trail retained its allocation");
}

void fillTrails(SimulationSession& session) {
    for (auto& trail : SimulationSessionTestAccess::trails(session))
        for (std::size_t i = 0; i < OrbitTrail::capacity; ++i) trail.addPoint({static_cast<double>(i), 0});
}

void requireSeeded(const SimulationSession& session) {
    for (std::size_t i = 0; i < session.getTrails().size(); ++i) {
        const auto& trail = session.getTrails()[i];
        require(trail.count == 1 && trail.next == 1 && trail.points.size() == 1 && trail.points.capacity() == 1 &&
            trail.points[0].x == session.getSystem().getBodies()[i].getX(),
            "Restart did not release the old history and seed a minimal buffer");
    }
}

void checkSessionLifecycle() {
    PlanetSystem initial;
    initial.setBodies({Planet(-1e12, 0, 0, 0, 1, 1), Planet(1e12, 0, 0, 0, 1, 1)});
    SimulationSession session(initial);
    requireSeeded(session);
    fillTrails(session);
    session.reset();
    requireSeeded(session);
    fillTrails(session);
    session.restore(initial.getBodies(), 42, 4, 1e12, 1000);
    requireSeeded(session);
    session.addAsteroid(3e12, 0);
    fillTrails(session);
    require(session.undo() && session.getSystem().getBodies().size() == 2, "Undo fixture failed");
    requireSeeded(session);

    PlanetSystem overlapping;
    overlapping.setBodies({Planet(0, 0, 0, 0, 1, 1), Planet(1, 0, 0, 0, 1, 1)});
    SimulationSession merging(overlapping);
    fillTrails(merging);
    merging.advance(20000); // One update, before the next four-step sample.
    require(merging.getTrails().size() == 1 && merging.getTrails()[0].count == 0 &&
        merging.getTrails()[0].points.capacity() == 0, "Merge retained a discarded history allocation");
}

void checkLargeSceneMemory() {
    PlanetSystem initial;
    initial.setBodies(std::vector<Planet>(InputLimits::maxBodies, Planet(0, 0, 0, 0, 1, 1)));
    SimulationSession session(initial); // No physics/pair scan needed to seed trails.
    requireSeeded(session);
    std::size_t bytes = session.getTrails().capacity() * sizeof(OrbitTrail);
    for (const auto& trail : session.getTrails()) bytes += trail.points.capacity() * sizeof(WorldPoint);
    const auto previousBytes = InputLimits::maxBodies *
        (OrbitTrail::capacity * sizeof(WorldPoint) + 2 * sizeof(std::size_t));
    require(bytes * 100 < previousBytes, "Seeded trails did not reduce storage by at least 100x");
    std::cout << InputLimits::maxBodies << " seeded trails: " << bytes
        << " bytes of objects/sample capacity versus " << previousBytes
        << " bytes with fixed rings (excludes allocator overhead).\n";
}

int main() {
    try {
        checkRingAndGrowth();
        checkOwnership();
        checkSessionLifecycle();
        checkLargeSceneMemory();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
