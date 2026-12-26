#pragma once
#include <algorithm>
#include <cmath>

namespace korgai {
namespace Economy {

// Converter demand from actual surplus energy and one converter's capacity.
inline int converterTarget(float surplusEnergy, float capacity, int hardLimit) {
    if (surplusEnergy <= 0.0f || capacity <= 0.01f) return 0;
    int n = int(std::ceil(surplusEnergy / capacity));
    if (n == 1 && surplusEnergy < capacity * 0.5f) n = 0;
    return std::clamp(n, 0, hardLimit);
}

inline float energyToMetalEquivalent(float energy, float metalPerEnergy) {
    return std::max(0.0f, energy) * std::max(0.0f, metalPerEnergy);
}

} // namespace Economy
} // namespace korgai
