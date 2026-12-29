#pragma once
#include <algorithm>
#include <cmath>

#include "korgai_catalog.h"

namespace korgai {
namespace Military {

inline void formationOffset(int unitId, float baseRadius, bool rearRole, bool frontRole,
                            float& dx, float& dz) {
    const float pi = 3.14159265358979323846f;
    float roleR = baseRadius;
    if (rearRole) roleR = baseRadius * 1.35f;
    else if (frontRole) roleR = baseRadius * 0.65f;
    long long uid = static_cast<long long>(unitId);
    float a = float((uid * 53) % 360) * pi / 180.0f;
    dx = std::cos(a) * roleR;
    dz = std::sin(a) * roleR;
}

// Combat power from the stats discovered at runtime rather than raw metal
// cost: health, damage output, reach and splash all affect how much a unit
// actually contributes. Air-facing power reads anti-air DPS when present and
// falls back to ordinary DPS only for dedicated AA roles. Static weapons get
// a small defensive multiplier because they shoot first and do not retreat.
inline float combatPower(const DefInfo& d, bool vsAir, bool staticDefense) {
    if (!d.canAttack || d.isBuilder) return 0.0f;
    if (d.weaponRange <= 1.0f && d.dps <= 0.01f && d.aaDps <= 0.01f)
        return 0.0f;
    float hp = std::max(1.0f, d.health);
    float dps = 0.0f;
    if (vsAir) {
        if (d.aaDps > 0.01f) dps = d.aaDps;
        else if (d.role == UnitRole::AntiAir) dps = d.dps;
        if (dps <= 0.01f) return 0.0f;
    } else {
        if (d.antiAirOnly) return 0.0f;
        dps = d.dps;
        if (dps <= 0.01f) dps = std::max(1.0f, d.costMetal * 0.25f);
        if (dps <= 0.01f) return 0.0f;
    }
    float range = std::max(80.0f, d.weaponRange > 0.0f ? d.weaponRange : 220.0f);
    float rangeFactor = 1.0f + 0.35f * std::min(1.0f, range / 1100.0f);
    float aoeFactor = 1.0f + 0.25f * std::min(1.0f, d.aoe / 128.0f);
    float power = std::sqrt(hp * dps) * rangeFactor * aoeFactor;
    if (staticDefense) power *= 1.15f;
    return power;
}

} // namespace Military
} // namespace korgai
