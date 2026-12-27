#pragma once
#include <algorithm>
#include <cmath>

namespace korgai {
namespace Market {

// Trip risk discount for a builder heading to a site: the more threat on the
// ground it must cross and the longer the walk, the less attractive a job is
// versus a safer nearby one. Never vetoes a job entirely.
inline float tripRisk(float threat, float walkSeconds) {
    float risk = 1.0f /
                 (1.0f + std::max(0.0f, threat) / 1800.0f +
                  std::max(0.0f, walkSeconds) * 0.0035f);
    return std::clamp(risk, 0.55f, 1.0f);
}

// A wall slot holds one tower, so a placement's worth is how much valuable
// uncovered ground it protects adjusted for local threat, not raw tower DPS.
inline float defenseGapValue(float protectedValue, float threat, int covered) {
    return (std::max(0.0f, protectedValue) + std::max(0.0f, threat) * 0.25f) /
           (1.0f + 1.25f * float(std::max(0, covered)));
}

} // namespace Market
} // namespace korgai
