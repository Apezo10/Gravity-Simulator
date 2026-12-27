#include "simulation_session.hpp"

bool SimulationSession::validateLaunch(const AsteroidLaunch& draft) {
    if (system.getBodies().size() >= InputLimits::maxBodies) {
        fileStatus = "Launch rejected: " + InputLimits::bodyCountError();
        return false;
    }
    const auto field = draft.invalidField();
    if (!field)
        return true;
    fileStatus = std::string("Launch rejected: ") + InputLimits::error(*field);
    if (*field < 2)
        fileStatus += "\nPan closer to the origin and try again.";
    else if (*field < 4)
        fileStatus += "\nUse a shorter drag and try again.";
    return false;
}

void SimulationSession::rememberUndo() {
    undoHistory.push_back(
        {system, timing, stepsSinceTrailSample, selected, elapsedSeconds, preferences.following});
    if (undoHistory.size() > 8)
        undoHistory.pop_front();
}

void SimulationSession::restartTrails() {
    const auto& bodies = system.getBodies();
    // Fresh buffers release high-water storage after reset/load/undo.
    std::vector<OrbitTrail> fresh(bodies.size());
    for (std::size_t i = 0; i < bodies.size(); ++i)
        fresh[i].add(bodies[i]);
    trails.swap(fresh);
}

void SimulationSession::applyTrailMerge(std::size_t survivorIndex, std::size_t removedIndex) {
    trails[survivorIndex] = OrbitTrail{};
    trails.erase(trails.begin() + removedIndex);
}

void SimulationSession::remapSelection(std::optional<std::size_t>& selected,
                                       std::size_t survivorIndex, std::size_t removedIndex) {
    if (!selected) {
        return;
    }

    // Follow the survivor, or shift an index affected by the removal.
    if (*selected == removedIndex) {
        selected = survivorIndex;
    } else if (*selected > removedIndex) {
        --*selected;
    }
}

void SimulationSession::remapSelectedBody(std::size_t survivorIndex, std::size_t removedIndex) {
    const auto previous = selected;
    remapSelection(selected, survivorIndex, removedIndex);
    if (selected != previous)
        ++selectionRevisionValue;
}

bool SimulationSession::wantsPreview() const {
    return preferences.previewSettings.enabled && (paused || launch) &&
           (!preferences.previewSettings.selectedOnly || selected || launch);
}

void SimulationSession::setPaused(bool enabled) {
    if (paused == enabled)
        return;
    paused = enabled;
    ++revision;
}

void SimulationSession::selectBody(std::optional<std::size_t> index) {
    if (index && *index >= system.getBodies().size())
        index.reset();
    if (selected == index)
        return;
    selected = index;
    if (!selected)
        preferences.following = false;
    ++selectionRevisionValue;
}

void SimulationSession::restore(const std::vector<Planet>& bodies, double elapsed, int quarters,
                                double mass, double radius, bool accuracyLimited) {
    initialBodies = bodies;
    initialAccuracyLimited = accuracyLimited;
    reset();
    elapsedSeconds = elapsed;
    speedQuarters = quarters;
    setLaunchProperties(mass, radius);
    paused = true;
}

void SimulationSession::toggleFineSteps() {
    system.setFineSteps(!system.usesFineSteps());
    ++revision; // Cancel old live work and regenerate the forecast.
}

void SimulationSession::toggleGravitySolver() {
    system.setApproximateGravity(!system.usesApproximateGravity());
    ++revision; // Discard work and forecasts using the other solver.
}

void SimulationSession::faster() {
    const int next = std::min(16, speedQuarters * 2);
    if (next == speedQuarters)
        return;
    speedQuarters = next;
    ++revision;
}

void SimulationSession::slower() {
    const int next = std::max(1, speedQuarters / 2);
    if (next == speedQuarters)
        return;
    speedQuarters = next;
    ++revision;
}

void SimulationSession::setLaunchProperties(double mass, double radius) {
    if (!std::isfinite(mass) || !std::isfinite(radius) || mass <= 0 || radius <= 0)
        return;
    mass = std::clamp(mass, 1.0, 1.0e30);
    radius = std::clamp(radius, 1.0, 1.0e9);
    if (mass == launchMass && radius == launchRadius)
        return;
    launchMass = mass;
    launchRadius = radius;
    if (launch) {
        launch->mass = mass;
        launch->radius = radius;
    }
    ++revision;
}

void SimulationSession::reset() {
    ++revision;
    undoHistory.clear();
    launch.reset();
    system.setBodies(initialBodies, initialAccuracyLimited);
    accuracyBaseline = std::make_shared<const std::vector<Planet>>(system.getBodies());
    ++conservationInterval;
    timing = SimulationTiming{};
    stepsSinceTrailSample = 0;
    speedQuarters = 4;
    paused = false;
    preferences.following = false;
    selectBody(std::nullopt);
    elapsedSeconds = 0;
    restartTrails();
}

void SimulationSession::addAsteroid(double x, double y, double vx, double vy) {
    const AsteroidLaunch draft{x, y, vx, vy, launchRadius, launchMass};
    if (!validateLaunch(draft))
        return;
    rememberUndo();
    ++revision;
    draft.addTo(system);
    fileStatus.clear();
    accuracyBaseline = std::make_shared<const std::vector<Planet>>(system.getBodies());
    ++conservationInterval;
    trails.emplace_back();
    trails.back().add(system.getBodies().back());
}

void SimulationSession::beginLaunch(double x, double y) {
    const AsteroidLaunch draft{x, y, 0, 0, launchRadius, launchMass};
    if (!validateLaunch(draft)) {
        if (launch)
            cancelLaunch();
        return;
    }
    launch = draft;
    fileStatus.clear();
    ++revision;
}

void SimulationSession::aimLaunch(double dx, double dy) {
    if (!launch)
        return;

    // Screen Y points down; world Y points up. Speed is independent of zoom.
    auto draft = *launch;
    draft.vx = dx * AsteroidLaunch::speedPerPixel;
    draft.vy = -dy * AsteroidLaunch::speedPerPixel;
    if (!validateLaunch(draft)) {
        cancelLaunch();
        return;
    }
    launch = draft;
    ++revision;
}

void SimulationSession::cancelLaunch() {
    if (!launch)
        return;
    launch.reset();
    ++revision;
}

void SimulationSession::finishLaunch() {
    if (!launch)
        return;
    // Recheck at commit as well as before forecasting a draft. Rejection
    // must not consume undo history or change trails/conservation state.
    if (!validateLaunch(*launch)) {
        cancelLaunch();
        return;
    }

    rememberUndo();
    launch->addTo(system);
    fileStatus.clear();
    accuracyBaseline = std::make_shared<const std::vector<Planet>>(system.getBodies());
    ++conservationInterval;
    trails.emplace_back();
    trails.back().add(system.getBodies().back());
    cancelLaunch();
}

bool SimulationSession::editSelectedBody(double mass, double radius, double vx, double vy,
                                         std::string& error) {
    if (!selected || *selected >= system.getBodies().size()) {
        error = "Select a body before editing.";
        return false;
    }
    for (const auto& field :
         {std::pair<std::size_t, double>{5, mass}, {4, radius}, {2, vx}, {3, vy}}) {
        if (!InputLimits::valid(field.first, field.second)) {
            error = InputLimits::error(field.first);
            return false;
        }
    }
    error.clear();
    const auto& body = system.getBodies()[*selected];
    if (mass == body.getMass() && radius == body.getRadius() && vx == body.getXVelocity() &&
        vy == body.getYVelocity())
        return true;
    Planet replacement(body.getX(), body.getY(), vx, vy, radius, mass, body.getColor(),
                       body.isBlackHole(), body.storedName());
    rememberUndo();
    system.replaceBody(*selected, std::move(replacement));
    accuracyBaseline = std::make_shared<const std::vector<Planet>>(system.getBodies());
    ++conservationInterval;
    ++revision;
    launch.reset();
    paused = true;
    fileStatus = "Body updated (paused). Ctrl+Z: undo.";
    return true;
}

bool SimulationSession::undo() {
    if (launch) {
        cancelLaunch();
        fileStatus = "Launch cancelled.";
        return true;
    }
    if (undoHistory.empty())
        return false;
    auto previous = std::move(undoHistory.back());
    undoHistory.pop_back();
    const bool fine = system.usesFineSteps();
    const bool approximate = system.usesApproximateGravity();
    system = std::move(previous.system);
    system.setFineSteps(fine);
    system.setApproximateGravity(approximate);
    timing = previous.timing;
    stepsSinceTrailSample = previous.stepsSinceTrailSample;
    elapsedSeconds = previous.elapsedSeconds;
    selectBody(previous.selected);
    preferences.following = previous.following;
    paused = true;
    ++revision;
    accuracyBaseline = std::make_shared<const std::vector<Planet>>(system.getBodies());
    ++conservationInterval;
    restartTrails();
    fileStatus = "Undone: restored the state before the last launch/edit (paused).";
    return true;
}

bool SimulationSession::acceptAdvance(Advance&& completed) {
    if (!completed.isCurrentFor(*this))
        return false;
    const bool hasMerges = std::any_of(completed.trailUpdates.begin(), completed.trailUpdates.end(),
                                       [](const auto& update) { return update.isMerge; });
    std::vector<std::size_t> survivors;
    if (hasMerges) {
        survivors.reserve(trails.size());
        for (std::size_t i = 0; i < trails.size(); ++i)
            survivors.push_back(i);
    }
    for (const auto& update : completed.trailUpdates) {
        if (update.isMerge) {
            // Replay onto the UI's latest selection, not the selection at
            // capture time: a user may have picked another body mid-batch.
            remapSelectedBody(update.survivor, update.removed);
            trails[survivors[update.survivor]] = OrbitTrail{};
            survivors.erase(survivors.begin() + update.removed);
        } else {
            for (std::size_t i = 0; i < update.points.size(); ++i) {
                trails[hasMerges ? survivors[i] : i].addPoint(update.points[i]);
            }
        }
    }
    // Replay against stable slots, then transfer each surviving buffer's
    // ownership at most once. Erasure preserves survivor order without
    // copying stored samples on the UI thread.
    if (hasMerges) {
        for (std::size_t i = 0; i < survivors.size(); ++i) {
            if (i != survivors[i])
                trails[i] = std::move(trails[survivors[i]]);
        }
        trails.resize(survivors.size());
    }
    system = std::move(completed.system);
    timing = completed.timing;
    stepsSinceTrailSample = completed.stepsSinceTrailSample;
    revision = completed.revision;
    accuracyBaseline = completed.accuracyBaseline;
    conservationInterval = completed.conservationInterval;
    elapsedSeconds = completed.elapsedSeconds;
    completed.owner = nullptr;
    return true;
}

void SimulationSession::advance(std::int64_t microseconds,
                                const SimulationCancellation& cancellation) {

    // Discard paused wall time to prevent a catch-up jump on resume.
    if (paused || launch) {
        return;
    }

    advancePhysics(
        *this, microseconds, cancellation,
        [this](std::size_t survivor, std::size_t removed) {
            remapSelectedBody(survivor, removed);
            applyTrailMerge(survivor, removed);
        },
        [this](const std::vector<Planet>& bodies) {
            for (std::size_t i = 0; i < bodies.size(); ++i) {
                trails[i].add(bodies[i]);
            }
        });
}
