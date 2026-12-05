#include "core/traffic_control/DynamicController.h"
#include "core/traffic_control/StaticController.h"
#include "core/analytics/StatisticsCollector.h"
#include "core/simulation/SimulationEngine.h"

#include <array>
#include <cstdio>

static std::vector<TrafficLight> makeLights() {
    return {TrafficLight(1, DirectionId::North), TrafficLight(2, DirectionId::South),
            TrafficLight(3, DirectionId::East), TrafficLight(4, DirectionId::West)};
}

static Vehicle waitingVehicle(int id, DirectionId direction, double distance) {
    Vector2D position;
    if (direction == DirectionId::North) position = Vector2D(1.75, distance);
    else if (direction == DirectionId::South) position = Vector2D(-1.75, -distance);
    else if (direction == DirectionId::East) position = Vector2D(distance, -1.75);
    else position = Vector2D(-distance, 1.75);
    Vehicle vehicle(id, position, 0.0, TurnDirection::Straight);
    vehicle.setApproachDirection(direction);
    return vehicle;
}

static bool allRed(const std::vector<TrafficLight>& lights) {
    for (const auto& light : lights) {
        if (light.getColor() != LightColor::Red || light.isLeftArrowGreen()) return false;
    }
    return true;
}

static bool boundedGreenAndClearance() {
    SimulationConfig config;
    DynamicController controller;
    controller.setConfig(config);
    auto lights = makeLights();
    std::vector<Vehicle> vehicles;
    for (int i = 0; i < 15; ++i) {
        vehicles.push_back(waitingVehicle(i + 1, DirectionId::North, 15.0 + 2.8 * i));
        vehicles.push_back(waitingVehicle(i + 16, DirectionId::South, 15.0 + 2.8 * i));
    }
    vehicles.push_back(waitingVehicle(31, DirectionId::East, 18.0));

    double firstYellow = -1.0;
    bool sawClearance = false;
    for (int step = 1; step <= 700; ++step) {
        controller.update(0.1, lights, vehicles, {});
        if (firstYellow < 0 && lights[0].getColor() != LightColor::Green)
            firstYellow = step * 0.1;
        if (allRed(lights)) {
            sawClearance = true;
            if (controller.isPedestrianWalk()) return false;
        }
    }
    return firstYellow >= 44.9 && firstYellow <= 45.1 && sawClearance;
}

static bool greenEndsAfterDetectorGap() {
    SimulationConfig config;
    DynamicController controller;
    controller.setConfig(config);
    auto lights = makeLights();
    auto north = waitingVehicle(1, DirectionId::North, 18.0);
    north.setSpeed(36.0);
    std::vector<Vehicle> vehicles{north, waitingVehicle(2, DirectionId::East, 18.0)};

    for (int step = 0; step < 200; ++step) {
        controller.update(0.1, lights, vehicles, {});
    }
    if (lights[0].getColor() != LightColor::Green) return false;

    vehicles.erase(vehicles.begin());
    for (int step = 0; step < 20; ++step) {
        controller.update(0.1, lights, vehicles, {});
    }
    if (lights[0].getColor() != LightColor::Green) return false;
    for (int step = 0; step < 15; ++step) {
        controller.update(0.1, lights, vehicles, {});
    }
    return lights[0].getColor() == LightColor::Yellow;
}

static bool pedestrianCallIsServed() {
    SimulationConfig config;
    DynamicController controller;
    controller.setConfig(config);
    auto lights = makeLights();
    std::vector<Vehicle> vehicles{
        waitingVehicle(1, DirectionId::North, 18.0),
        waitingVehicle(2, DirectionId::East, 18.0)};
    Pedestrian pedestrian(1, Vector2D(-8.0, -8.0));
    pedestrian.setWaiting(true);
    const std::vector<Pedestrian> pedestrians{pedestrian};

    double firstWalk = -1.0;
    double lastWalk = -1.0;
    double nextVehicleGreen = -1.0;
    for (int step = 1; step <= 3000; ++step) {
        controller.update(0.1, lights, vehicles, pedestrians);
        if (controller.isPedestrianWalk()) {
            if (!allRed(lights)) return false;
            if (firstWalk < 0) firstWalk = step * 0.1;
            if (nextVehicleGreen < 0) lastWalk = step * 0.1;
        }
        if (firstWalk >= 0 && nextVehicleGreen < 0 &&
            (lights[0].getColor() == LightColor::Green ||
             lights[2].getColor() == LightColor::Green)) {
            nextVehicleGreen = step * 0.1;
        }
    }
    return firstWalk >= 120.0 && firstWalk < 220.0 &&
           lastWalk - firstWalk < 7.1 &&
           nextVehicleGreen - firstWalk >= pedestrianPhaseDurationSec(config);
}

static bool pedestrianCallRepeatsWithoutVehicles() {
    SimulationConfig config;
    DynamicController controller;
    controller.setConfig(config);
    auto lights = makeLights();
    Pedestrian pedestrian(1, Vector2D(-8.0, -8.0));
    pedestrian.setWaiting(true);
    const std::vector<Pedestrian> pedestrians{pedestrian};
    int walkStarts = 0;
    bool wasWalk = false;
    for (int step = 1; step <= 3200; ++step) {
        controller.update(0.1, lights, {}, pedestrians);
        const bool walk = controller.isPedestrianWalk();
        if (walk && !wasWalk) ++walkStarts;
        wasWalk = walk;
    }
    return walkStarts >= 2;
}

static bool lowVolumeApproachesAreServed() {
    SimulationConfig config;
    config.permitLeftTurnFilter = false;
    DynamicController controller;
    controller.setConfig(config);
    auto lights = makeLights();
    std::vector<Vehicle> vehicles;
    for (int i = 0; i < 15; ++i) {
        vehicles.push_back(waitingVehicle(i + 1, DirectionId::North, 15.0 + 2.8 * i));
        vehicles.push_back(waitingVehicle(i + 16, DirectionId::South, 15.0 + 2.8 * i));
    }
    vehicles.push_back(waitingVehicle(31, DirectionId::East, 18.0));
    vehicles.push_back(waitingVehicle(32, DirectionId::West, 18.0));

    bool eastGreen = false;
    bool westGreen = false;
    for (int step = 1; step <= 3000; ++step) {
        controller.update(0.1, lights, vehicles, {});
        eastGreen |= lights[2].getColor() == LightColor::Green;
        westGreen |= lights[3].getColor() == LightColor::Green;
    }
    return eastGreen && westGreen;
}

static bool protectedLeftRunsTogether() {
    SimulationConfig config;
    config.permitLeftTurnFilter = false;
    DynamicController controller;
    controller.setConfig(config);
    auto lights = makeLights();
    auto northLeft = waitingVehicle(1, DirectionId::North, 18.0);
    auto southLeft = waitingVehicle(2, DirectionId::South, 18.0);
    northLeft.setTurnDirection(TurnDirection::Left);
    southLeft.setTurnDirection(TurnDirection::Left);
    const std::vector<Vehicle> vehicles{
        northLeft, southLeft,
        waitingVehicle(3, DirectionId::East, 18.0)};

    bool sawProtectedPair = false;
    for (int step = 1; step <= 1000; ++step) {
        controller.update(0.1, lights, vehicles, {});
        if (lights[0].isLeftArrowGreen() || lights[1].isLeftArrowGreen()) {
            if (!lights[0].isLeftArrowGreen() || !lights[1].isLeftArrowGreen()) return false;
            if (lights[0].getColor() != LightColor::Red ||
                lights[1].getColor() != LightColor::Red) return false;
            sawProtectedPair = true;
        }
    }
    return sawProtectedPair;
}

static bool staticPedestrianWalkIsLimited() {
    SimulationConfig config;
    StaticController controller;
    controller.setConfig(config);
    auto lights = makeLights();
    double firstWalk = -1.0;
    double lastWalk = -1.0;
    for (int step = 1; step <= 1000; ++step) {
        controller.update(0.1, lights);
        if (controller.isPedestrianWalk()) {
            if (!allRed(lights)) return false;
            if (firstWalk < 0) firstWalk = step * 0.1;
            lastWalk = step * 0.1;
        }
    }
    return firstWalk > 0.0 && lastWalk - firstWalk < 7.1;
}

static bool resetClearsAverageWait() {
    StatisticsCollector stats;
    stats.update(5.0, 5.0, {1}, 1);
    stats.registerPassedVehicles(1);
    if (stats.getAverageWaitTimeSec() != 5.0) return false;
    stats.reset();
    stats.registerPassedVehicles(2);
    return stats.getAverageWaitTimeSec() == 0.0;
}

static bool enginePedestrianSignalsMatchPhase() {
    SimulationConfig config;
    config.mode = ControllerMode::Dynamic;
    config.pedestrianFlow = 0;
    config.north.flowP = config.south.flowP = 200;
    config.east.flowP = config.west.flowP = 200;
    SimulationEngine engine;
    engine.setRandomSeed(1000);
    engine.updateConfig(config);
    engine.start();
    bool sawClearance = false;
    for (int step = 0; step < 1200; ++step) {
        engine.step(0.1);
        const auto snapshot = engine.getSnapshot();
        bool vehicleAllRed = true;
        for (const auto& light : snapshot.trafficLights) {
            vehicleAllRed &= light.mainColor == LightColor::Red && !light.leftArrowGreen;
        }
        if (vehicleAllRed) {
            sawClearance = true;
            for (const auto& light : snapshot.pedestrianLights) {
                if (light.signalNS != PedestrianLightSignal::Red ||
                    light.signalEW != PedestrianLightSignal::Red) return false;
            }
        }
    }
    return sawClearance;
}

static bool parallelPedestriansStopDuringClearance() {
    SimulationConfig config;
    config.mode = ControllerMode::Dynamic;
    config.permitLeftTurnFilter = false;
    config.allowParallelPeds = true;
    config.pedestrianFlow = 0;
    config.north.flowP = config.south.flowP = 200;
    config.east.flowP = config.west.flowP = 200;
    SimulationEngine engine;
    engine.setRandomSeed(1000);
    engine.updateConfig(config);
    engine.start();
    bool sawClearance = false;
    for (int step = 0; step < 1200; ++step) {
        engine.step(0.1);
        const auto snapshot = engine.getSnapshot();
        bool vehicleAllRed = true;
        for (const auto& light : snapshot.trafficLights) {
            vehicleAllRed &= light.mainColor == LightColor::Red && !light.leftArrowGreen;
        }
        if (vehicleAllRed) {
            sawClearance = true;
            for (const auto& light : snapshot.pedestrianLights) {
                if (light.signalNS != PedestrianLightSignal::Red ||
                    light.signalEW != PedestrianLightSignal::Red) return false;
            }
        }
    }
    return sawClearance;
}

int main() {
    const std::array<bool, 10> results{
        boundedGreenAndClearance(), greenEndsAfterDetectorGap(), pedestrianCallIsServed(),
        pedestrianCallRepeatsWithoutVehicles(),
        lowVolumeApproachesAreServed(), protectedLeftRunsTogether(),
        staticPedestrianWalkIsLimited(), resetClearsAverageWait(),
        enginePedestrianSignalsMatchPhase(), parallelPedestriansStopDuringClearance()};
    const char* names[] = {"bounded green and safe clearance", "detector gap out", "pedestrian call",
                           "repeated pedestrian call without vehicles",
                           "low volume approaches", "protected left turns",
                           "static pedestrian walk", "statistics reset",
                           "engine pedestrian signals", "parallel pedestrian clearance"};
    bool ok = true;
    for (size_t i = 0; i < results.size(); ++i) {
        std::printf("%s: %s\n", names[i], results[i] ? "PASS" : "FAIL");
        ok &= results[i];
    }
    return ok ? 0 : 1;
}
