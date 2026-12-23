#pragma once
#include "planet.hpp"
#include "simulation_cancellation.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

// Balanced spatial binary tree: Barnes-Hut needs spatial bounds, not a fixed
// number of children. Median splits also terminate for coincident/collinear
// inputs. Nodes own indices, never pointers into a live or copied PlanetSystem.
class GravityTree {
    struct Node {
        std::size_t begin = 0, end = 0;
        std::array<std::size_t, 2> children{};
        double left = 0, right = 0, bottom = 0, top = 0;
        double minVx = 0, maxVx = 0, minVy = 0, maxVy = 0;
        double mass = 0, maxMass = 0, x = 0, y = 0;
        bool leaf() const { return children[0] == 0; }
    };
    std::vector<Node> nodes;
    std::vector<std::size_t> order, rank;

    std::size_t split(const std::vector<Planet>& bodies, std::size_t begin, std::size_t end,
        const SimulationCancellation& cancellation) {
        cancellation.check();
        Node node;
        node.begin = begin;
        node.end = end;
        const auto& first = bodies[order[begin]];
        node.left = node.right = first.getX();
        node.bottom = node.top = first.getY();
        node.minVx = node.maxVx = first.getXVelocity();
        node.minVy = node.maxVy = first.getYVelocity();
        for (auto i = begin; i < end; ++i) {
            cancellation.checkEvery(i);
            const auto& body = bodies[order[i]];
            node.left = std::min(node.left, body.getX());
            node.right = std::max(node.right, body.getX());
            node.bottom = std::min(node.bottom, body.getY());
            node.top = std::max(node.top, body.getY());
            node.minVx = std::min(node.minVx, body.getXVelocity());
            node.maxVx = std::max(node.maxVx, body.getXVelocity());
            node.minVy = std::min(node.minVy, body.getYVelocity());
            node.maxVy = std::max(node.maxVy, body.getYVelocity());
            node.maxMass = std::max(node.maxMass, body.getMass());
            const double total = node.mass + body.getMass();
            const double fraction = body.getMass() / total;
            node.x = node.x * (node.mass / total) + body.getX() * fraction;
            node.y = node.y * (node.mass / total) + body.getY() * fraction;
            node.mass = total;
        }
        // Expand once during construction rather than paying four nextafter
        // calls at every target/node encounter query.
        const double infinity = std::numeric_limits<double>::infinity();
        node.left = std::nextafter(node.left, -infinity);
        node.right = std::nextafter(node.right, infinity);
        node.bottom = std::nextafter(node.bottom, -infinity);
        node.top = std::nextafter(node.top, infinity);
        const auto index = nodes.size();
        nodes.push_back(node);
        if (end - begin > 8) {
            const bool horizontal = node.right - node.left >= node.top - node.bottom;
            const auto middle = begin + (end - begin) / 2;
            std::nth_element(order.begin() + begin, order.begin() + middle, order.begin() + end,
                [&](std::size_t a, std::size_t b) {
                    cancellation.check();
                    const double av = horizontal ? bodies[a].getX() : bodies[a].getY();
                    const double bv = horizontal ? bodies[b].getX() : bodies[b].getY();
                    return av < bv || (av == bv && a < b);
                });
            // Recursion can reallocate nodes: never keep references across it.
            const auto left = split(bodies, begin, middle, cancellation);
            const auto right = split(bodies, middle, end, cancellation);
            nodes[index].children = {left, right};
        }
        return index;
    }

    template <typename Add>
    void sources(const std::vector<Planet>& bodies, std::size_t target, std::size_t index,
        double theta, Add& add, const SimulationCancellation& cancellation) const {
        cancellation.check();
        const auto& node = nodes[index];
        const auto& body = bodies[target];
        const bool containsTarget = rank[target] >= node.begin && rank[target] < node.end;
        const double distance = separation(node.x - body.getX(), node.y - body.getY());
        const double width = std::max(node.right - node.left, node.top - node.bottom);
        // Far leaf buckets can be grouped too; nearby buckets remain direct.
        if (!containsTarget && width < theta * distance) {
            add(node.x, node.y, node.mass);
            return;
        }
        if (node.leaf()) {
            for (auto i = node.begin; i < node.end; ++i)
                if (order[i] != target) {
                    const auto& other = bodies[order[i]];
                    add(other.getX(), other.getY(), other.getMass());
                }
            return;
        }
        for (auto child : node.children) sources(bodies, target, child, theta, add, cancellation);
    }

    static double separation(double x, double y) {
        const double squared = x * x + y * y;
        return std::isfinite(squared) && squared >= std::numeric_limits<double>::min()
            ? std::sqrt(squared) : std::hypot(x, y);
    }

    void encounters(const std::vector<Planet>& bodies, std::size_t target, std::size_t index,
        double gravity, double& limit, const SimulationCancellation& cancellation) const {
        cancellation.check();
        const auto& node = nodes[index];
        const auto& body = bodies[target];
        // AABB distance is a lower bound on separation; maximum individual mass
        // and component velocity ranges bound every pair's curvature/speed.
        // Outward rounding and slack make pruning conservative at boundaries.
        const double infinity = std::numeric_limits<double>::infinity();
        const double dx = std::max({0.0, node.left - body.getX(), body.getX() - node.right});
        const double dy = std::max({0.0, node.bottom - body.getY(), body.getY() - node.top});
        const double distance = std::nextafter(std::hypot(dx, dy), 0.0);
        if (distance > 0) {
            const double vx = std::max(std::abs(node.minVx - body.getXVelocity()),
                std::abs(node.maxVx - body.getXVelocity()));
            const double vy = std::max(std::abs(node.minVy - body.getYVelocity()),
                std::abs(node.maxVy - body.getYVelocity()));
            const double speed = std::nextafter(std::hypot(vx, vy), infinity);
            const double mass = std::nextafter(body.getMass() + node.maxMass, infinity);
            const double dynamical = distance / std::sqrt(gravity * mass / distance);
            const double lowerLimit = 0.05 * std::min(dynamical, distance / speed) * (1 - 1e-12);
            if (lowerLimit >= limit) return;
        }
        if (node.leaf()) {
            for (auto i = node.begin; i < node.end; ++i) {
                if (order[i] == target) continue;
                const auto& other = bodies[order[i]];
                const double d = separation(other.getX() - body.getX(), other.getY() - body.getY());
                const double speed = separation(other.getXVelocity() - body.getXVelocity(),
                    other.getYVelocity() - body.getYVelocity());
                limit = std::min(limit, 0.05 * (d / std::sqrt(gravity * (body.getMass() + other.getMass()) / d)));
                if (speed > 0) limit = std::min(limit, 0.05 * d / speed);
            }
        } else {
            for (auto child : node.children) encounters(bodies, target, child, gravity, limit, cancellation);
        }
    }

public:
    bool build(const std::vector<Planet>& bodies, const SimulationCancellation& cancellation = {}) {
        cancellation.check();
        nodes.clear();
        order.resize(bodies.size());
        rank.resize(bodies.size());
        std::iota(order.begin(), order.end(), 0);
        double totalMass = 0;
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            cancellation.checkEvery(i);
            const auto& body = bodies[i];
            totalMass += body.getMass();
            if (!(body.getMass() > 0) || !std::isfinite(totalMass) || !std::isfinite(body.getX()) ||
                !std::isfinite(body.getY()) || !std::isfinite(body.getXVelocity()) ||
                !std::isfinite(body.getYVelocity())) return false;
        }
        if (!bodies.empty()) {
            nodes.reserve(bodies.size());
            split(bodies, 0, bodies.size(), cancellation);
            for (std::size_t i = 0; i < order.size(); ++i) rank[order[i]] = i;
            // Unrepresentable spatial spans fall back to direct pair scans.
            if (!std::isfinite(nodes[0].right - nodes[0].left) ||
                !std::isfinite(nodes[0].top - nodes[0].bottom)) { nodes.clear(); return false; }
        }
        return true;
    }

    template <typename Add>
    void visitSources(const std::vector<Planet>& bodies, std::size_t target, double theta,
        Add add, const SimulationCancellation& cancellation = {}) const {
        if (!nodes.empty()) sources(bodies, target, 0, theta, add, cancellation);
    }

    double encounterLimit(const std::vector<Planet>& bodies, double gravity, double cap,
        const SimulationCancellation& cancellation = {}) const {
        double limit = cap;
        for (std::size_t i = 0; i < bodies.size() && !nodes.empty(); ++i)
            encounters(bodies, i, 0, gravity, limit, cancellation);
        return limit;
    }
};
