#pragma once

#include <vector>
#include <array>

#include "../../common/SimulationConfig.h"
#include "../entities/TrafficLight.h"
#include "../entities/Vehicle.h"
#include "../entities/Pedestrian.h"

class DynamicController {
public:
    DynamicController();

    void setConfig(const SimulationConfig& config);

    void update(
        double dt,
        std::vector<TrafficLight>& trafficLights);

    void update(
        double dt,
        std::vector<TrafficLight>& trafficLights,
        const std::vector<Vehicle>& vehicles,
        const std::vector<Pedestrian>& pedestrians);

    void reset();
    bool isPedestrianWalk() const;

private:
    enum class ControllerState {
        Green,
        Yellow,
        AllRed,
        RedYellow
    };

    enum class LogicalPhase {
        NS_Concurrent,
        EW_Concurrent,
        NS_Left,
        EW_Left,
        Pedestrian
    };

    struct ApproachData {
        int queueCars{0};       // Автомобили в заторе (v < 2.0 м/с)
        int movingCars{0};      // Приближающиеся автомобили
        int detectorCars{0};    // Автомобили у стоп-линии
    };

    void updateMetrics(const std::vector<Vehicle>& vehicles);
    void updatePedestrianCall(const std::vector<Pedestrian>& pedestrians);
    double getDistanceToStopLine(DirectionId dir, const Vector2D& pos) const;

    bool canSwitchFromGreen() const;
    LogicalPhase determineNextPhase() const;

    void applyPhaseLights(std::vector<TrafficLight>& trafficLights) const;

private:
    SimulationConfig m_config;

    ControllerState m_state;
    LogicalPhase m_currentPhase;
    LogicalPhase m_nextPhase;

    double m_stateTime;
    double m_currentGreenTime;
    double m_passageGapSec;
    double m_timeSinceLastPedPhase;

    // 0: NS through/right, 1: NS protected left, 2: EW through/right,
    // 3: EW protected left. With permissive left turns, all cars use 0 or 2.
    std::array<ApproachData, 4> m_phaseDemand;
    int m_carsInIntersection;
    bool m_pedestrianCall{false};
    std::array<double, 4> m_waitingSec{};
};
