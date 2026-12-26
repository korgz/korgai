#pragma once
#include <cmath>

namespace korgai {
namespace Military {

inline void formationOffset(int unitId, float baseRadius, bool rearRole, bool frontRole,
                            float& dx, float& dz) {
    const float pi = 3.14159265358979323846f;
    float roleR = baseRadius;
    if (rearRole) roleR = baseRadius * 1.35f;
    else if (frontRole) roleR = baseRadius * 0.65f;
    float a = float((unitId * 53) % 360) * pi / 180.0f;
    dx = std::cos(a) * roleR;
    dz = std::sin(a) * roleR;
}

} // namespace Military
} // namespace korgai
