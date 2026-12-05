#include "DynamicController.h"
#include <algorithm>
#include <cmath>

DynamicController::DynamicController() {
    reset();
}

void DynamicController::setConfig(const SimulationConfig& config) {
    m_config = config;
    reset();
}

void DynamicController::reset() {
    m_state = ControllerState::Green;
    m_currentPhase = LogicalPhase::NS_Concurrent;
    m_nextPhase = m_currentPhase;
    m_stateTime = 0.0;
    m_currentGreenTime = 0.0;
    m_passageGapSec = 0.0;
    m_timeSinceLastPedPhase = 0.0;

    for (auto& app : m_phaseDemand) {
        app = ApproachData{};
    }
    m_carsInIntersection = 0;
    m_pedestrianCall = false;
    m_waitingSec.fill(0.0);
}

bool DynamicController::isPedestrianWalk() const {
    return m_currentPhase == LogicalPhase::Pedestrian &&
           m_state == ControllerState::Green && m_currentGreenTime < 7.0;
}

void DynamicController::updatePedestrianCall(const std::vector<Pedestrian>& pedestrians) {
    m_pedestrianCall = std::any_of(pedestrians.begin(), pedestrians.end(),
                                   [](const Pedestrian& pedestrian) { return pedestrian.isWaiting(); });
}

double DynamicController::getDistanceToStopLine(DirectionId dir, const Vector2D& pos) const {
    const double hwNS = (m_config.topology == IntersectionTopology::Lanes_3x3) ? 10.5 : 7.0;
    const double hwEW = (m_config.topology == IntersectionTopology::Lanes_2x2) ? 7.0 : 10.5;

    const double stopLineNS = hwEW + 4.0 + 2.25;
    const double stopLineEW = hwNS + 4.0 + 2.25;

    if (dir == DirectionId::North) return pos.y - stopLineNS;
    if (dir == DirectionId::South) return -pos.y - stopLineNS;
    if (dir == DirectionId::East)  return pos.x - stopLineEW;
    if (dir == DirectionId::West)  return -pos.x - stopLineEW;
    return -1.0;
}

void DynamicController::updateMetrics(const std::vector<Vehicle>& vehicles) {
    for (auto& app : m_phaseDemand) {
        app.queueCars = 0;
        app.movingCars = 0;
        app.detectorCars = 0;
    }
    m_carsInIntersection = 0;

    const double hwNS = (m_config.topology == IntersectionTopology::Lanes_3x3) ? 10.5 : 7.0;
    const double hwEW = (m_config.topology == IntersectionTopology::Lanes_2x2) ? 7.0 : 10.5;

    for (const auto& v : vehicles) {
        const double x = v.getPosition().x;
        const double y = v.getPosition().y;
        const double speedMs = v.getSpeed() / 3.6;

        if (x > -(hwNS + 2.0) && x < (hwNS + 2.0) && y > -(hwEW + 2.0) && y < (hwEW + 2.0)) {
            m_carsInIntersection++;
        }

        const DirectionId dir = v.getApproachDirection();
        const double dist = getDistanceToStopLine(dir, v.getPosition());

        if (dist < 0.0 || dist > m_config.visibilityDistance) {
            continue;
        }
        const bool ns = dir == DirectionId::North || dir == DirectionId::South;
        const bool protectedLeft = !m_config.permitLeftTurnFilter &&
                                   v.getTurnDirection() == TurnDirection::Left;
        const int idx = (ns ? 0 : 2) + (protectedLeft ? 1 : 0);

        if (dist <= 30.0) {
            m_phaseDemand[idx].detectorCars++;
        }

        if (speedMs < 2.0) {
            m_phaseDemand[idx].queueCars++;
        } else {
            m_phaseDemand[idx].movingCars++;
        }
    }
}

bool DynamicController::canSwitchFromGreen() const {
    if (m_currentPhase == LogicalPhase::Pedestrian) {
        return m_currentGreenTime >= pedestrianPhaseDurationSec(m_config);
    }

    const bool leftPhase = m_currentPhase == LogicalPhase::NS_Left ||
                           m_currentPhase == LogicalPhase::EW_Left;
    const double maxGreenSec = leftPhase ? 12.0 : 45.0;

    int activeIdx = 0;
    if (m_currentPhase == LogicalPhase::NS_Left) activeIdx = 1;
    else if (m_currentPhase == LogicalPhase::EW_Concurrent) activeIdx = 2;
    else if (m_currentPhase == LogicalPhase::EW_Left) activeIdx = 3;

    const int activeQueue = m_phaseDemand[activeIdx].queueCars;
    int competingDemand = 0;
    for (int i = 0; i < 4; ++i) {
        if (i != activeIdx) competingDemand += m_phaseDemand[i].queueCars + m_phaseDemand[i].movingCars;
    }

    const double minGreen = std::min(maxGreenSec,
        std::max(leftPhase ? 6.0 : 12.0, 4.0 + 1.8 * activeQueue));
    if (m_currentGreenTime < minGreen) {
        return false;
    }

    const bool pedestrianDue = !m_config.allowParallelPeds && m_pedestrianCall &&
                               m_timeSinceLastPedPhase >= 120.0;
    if (competingDemand == 0 && !pedestrianDue) {
        return false;
    }

    if (m_currentGreenTime >= maxGreenSec) {
        return true;
    }

    return activeQueue == 0 && m_passageGapSec >= 3.0;
}

DynamicController::LogicalPhase DynamicController::determineNextPhase() const {
    if (!m_config.allowParallelPeds && m_pedestrianCall && m_timeSinceLastPedPhase >= 120.0) {
        return LogicalPhase::Pedestrian;
    }

    if (m_config.permitLeftTurnFilter) {
        if (m_currentPhase == LogicalPhase::NS_Concurrent) {
            return LogicalPhase::EW_Concurrent;
        }
        if (m_currentPhase == LogicalPhase::Pedestrian) {
            const int nsQueue = m_phaseDemand[0].queueCars;
            const int ewQueue = m_phaseDemand[2].queueCars;
            return ewQueue > nsQueue ? LogicalPhase::EW_Concurrent : LogicalPhase::NS_Concurrent;
        }
        return LogicalPhase::NS_Concurrent;
    }

    // Serve the protected left turn immediately after its through phase.
    // Otherwise a left-turning leader can hold the shared lane through
    // another whole axis cycle.
    if (m_currentPhase == LogicalPhase::NS_Concurrent &&
        m_phaseDemand[1].queueCars + m_phaseDemand[1].movingCars > 0) {
        return LogicalPhase::NS_Left;
    }
    if (m_currentPhase == LogicalPhase::EW_Concurrent &&
        m_phaseDemand[3].queueCars + m_phaseDemand[3].movingCars > 0) {
        return LogicalPhase::EW_Left;
    }

    const LogicalPhase phases[4] = {
        LogicalPhase::NS_Concurrent,
        LogicalPhase::NS_Left,
        LogicalPhase::EW_Concurrent,
        LogicalPhase::EW_Left
    };

    int maxQueue = -1;
    LogicalPhase best = m_currentPhase;
    double oldestWait = -1.0;
    LogicalPhase oldest = m_currentPhase;

    for (int i = 0; i < 4; ++i) {
        if (phases[i] == m_currentPhase) continue;
        const int score = m_phaseDemand[i].queueCars * 2 + m_phaseDemand[i].movingCars;
        if (score > 0 && m_waitingSec[i] > oldestWait) {
            oldestWait = m_waitingSec[i];
            oldest = phases[i];
        }
        if (score > maxQueue) {
            maxQueue = score;
            best = phases[i];
        }
    }

    if (oldestWait >= 120.0) {
        return oldest;
    }

    if (maxQueue == 0) {
        return m_currentPhase == LogicalPhase::Pedestrian
            ? LogicalPhase::NS_Concurrent : m_currentPhase;
    }

    return best;
}

void DynamicController::applyPhaseLights(std::vector<TrafficLight>& trafficLights) const {
    LogicalPhase targetPhase = m_currentPhase;
    LightColor targetColor = LightColor::Green;

    if (m_state == ControllerState::Green) {
        targetPhase = m_currentPhase;
        targetColor = LightColor::Green;
    } else if (m_state == ControllerState::Yellow) {
        targetPhase = m_currentPhase;
        targetColor = LightColor::Yellow;
    } else if (m_state == ControllerState::AllRed) {
        targetColor = LightColor::Red;
    } else if (m_state == ControllerState::RedYellow) {
        targetPhase = m_nextPhase;
        targetColor = LightColor::Yellow;
    }

    const bool showLeftArrow = !m_config.permitLeftTurnFilter;
    const bool arrowPhase = targetPhase == LogicalPhase::NS_Left ||
                            targetPhase == LogicalPhase::EW_Left;

    for (auto& light : trafficLights) {
        const DirectionId dir = light.getDirection();
        bool isActivePhase = false;
        bool isLeftActivePhase = false;

        if (m_state != ControllerState::AllRed) {
            switch (targetPhase) {
            case LogicalPhase::NS_Concurrent:
                if (dir == DirectionId::North || dir == DirectionId::South) isActivePhase = true;
                break;
            case LogicalPhase::EW_Concurrent:
                if (dir == DirectionId::East || dir == DirectionId::West) isActivePhase = true;
                break;
            case LogicalPhase::NS_Left:
                if (dir == DirectionId::North || dir == DirectionId::South) {
                    isActivePhase = true; isLeftActivePhase = true;
                }
                break;
            case LogicalPhase::EW_Left:
                if (dir == DirectionId::East || dir == DirectionId::West) {
                    isActivePhase = true; isLeftActivePhase = true;
                }
                break;
            case LogicalPhase::Pedestrian:
                break;
            }
        }

        if (isActivePhase) {
            light.setColor(arrowPhase ? LightColor::Red : targetColor);
            const bool arrowOn = targetColor == LightColor::Green;
            light.setLeftArrow(showLeftArrow, showLeftArrow && isLeftActivePhase && arrowOn);
        } else {
            light.setColor(LightColor::Red);
            light.setLeftArrow(showLeftArrow, false);
        }
    }
}

void DynamicController::update(double dt, std::vector<TrafficLight>& trafficLights) {
    if (dt <= 0.0) return;
    m_stateTime += dt;
    m_timeSinceLastPedPhase += dt;

    if (!m_config.permitLeftTurnFilter) {
        const LogicalPhase phases[4] = {LogicalPhase::NS_Concurrent, LogicalPhase::NS_Left,
                                         LogicalPhase::EW_Concurrent, LogicalPhase::EW_Left};
        for (int i = 0; i < 4; ++i) {
            const bool hasDemand = m_phaseDemand[i].queueCars + m_phaseDemand[i].movingCars > 0;
            if (!hasDemand || (m_currentPhase == phases[i] && m_state == ControllerState::Green)) {
                m_waitingSec[i] = 0.0;
            } else {
                m_waitingSec[i] += dt;
            }
        }
    }

    if (m_state == ControllerState::Green) {
        m_currentGreenTime += dt;
        if (m_currentPhase != LogicalPhase::Pedestrian) {
            int activeIdx = 0;
            if (m_currentPhase == LogicalPhase::NS_Left) activeIdx = 1;
            else if (m_currentPhase == LogicalPhase::EW_Concurrent) activeIdx = 2;
            else if (m_currentPhase == LogicalPhase::EW_Left) activeIdx = 3;
            m_passageGapSec = m_phaseDemand[activeIdx].detectorCars > 0
                ? 0.0 : m_passageGapSec + dt;
        }

        if (canSwitchFromGreen()) {
            const LogicalPhase next = determineNextPhase();
            if (next != m_currentPhase) {
                m_nextPhase = next;
                m_state = ControllerState::Yellow;
                m_stateTime = 0.0;
            }
        }
    } else if (m_state == ControllerState::Yellow) {
        if (m_stateTime >= 3.0) {
            m_state = ControllerState::AllRed;
            m_stateTime = 0.0;
        }
    } else if (m_state == ControllerState::AllRed) {
        if (m_stateTime >= 1.5) {
            if (m_carsInIntersection > 0 && m_stateTime < 5.0) {
            } else {
                m_state = ControllerState::RedYellow;
                m_stateTime = 0.0;
            }
        }
    } else if (m_state == ControllerState::RedYellow) {
        if (m_stateTime >= 1.5) {
            if (m_nextPhase == LogicalPhase::Pedestrian) {
                m_timeSinceLastPedPhase = 0.0;
            }
            m_currentPhase = m_nextPhase;
            m_state = ControllerState::Green;
            m_stateTime = 0.0;
            m_currentGreenTime = 0.0;
            m_passageGapSec = 0.0;
        }
    }

    applyPhaseLights(trafficLights);
}

void DynamicController::update(
    double dt,
    std::vector<TrafficLight>& trafficLights,
    const std::vector<Vehicle>& vehicles,
    const std::vector<Pedestrian>& pedestrians) {
    updateMetrics(vehicles);
    updatePedestrianCall(pedestrians);
    update(dt, trafficLights);
}
