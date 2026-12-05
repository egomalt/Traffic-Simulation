#pragma once

#include "Types.h"
#include <algorithm>

enum class IntersectionTopology {
    Lanes_2x2,
    Lanes_2x3,
    Lanes_3x3
};

struct ApproachParams {
    int flowP{600};
    int greenZ{30};
    int redK{60};
};

struct SimulationConfig {
    ControllerMode mode{ControllerMode::Static};
    IntersectionTopology topology{IntersectionTopology::Lanes_2x2};

    bool permitLeftTurnFilter{true};
    bool allowParallelPeds{false};

    double totalCycleSec{90.0};
    double visibilityDistance{60.0};
    double pedestrianGreenSec{15.0};
    double pedestrianFlow{300.0};

    double minSpeedKmh{30.0};
    double maxSpeedKmh{80.0};

    ApproachParams north;
    ApproachParams south;
    ApproachParams east;
    ApproachParams west;

    double timeStepDt{0.05};
};

// Allow seven seconds to enter the crossing, then clearance at 1 m/s.
inline double pedestrianPhaseDurationSec(const SimulationConfig& config) {
    const double halfNS = config.topology == IntersectionTopology::Lanes_3x3 ? 10.5 : 7.0;
    const double halfEW = config.topology == IntersectionTopology::Lanes_2x2 ? 7.0 : 10.5;
    return std::max(config.pedestrianGreenSec,
                    7.0 + 2.0 * std::max(halfNS, halfEW) + 1.0);
}
