#pragma once
#include <algorithm>

namespace korgai {
namespace Defense {

inline float coverageValueFactor(float protectedBuildingValue, float threat) {
    return 1.0f + std::min(1.5f, protectedBuildingValue / 4000.0f) +
           std::min(0.8f, threat * 0.0004f);
}

} // namespace Defense
} // namespace korgai
