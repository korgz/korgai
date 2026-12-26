#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace korgai {

// Relative spend pressures derived from current income, energy balance,
// danger and air activity. They scale builder-job preferences rather than
// hard-forbidding any category.
struct SpendProfile {
    float economy = 1.0f;
    float buildPower = 1.0f;
    float army = 1.0f;
    float defense = 1.0f;
    float airDefense = 1.0f;
    float sense = 1.0f;

    std::string summary() const {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "spend=e%.2f b%.2f a%.2f d%.2f aa%.2f s%.2f",
                      economy, buildPower, army, defense, airDefense, sense);
        return std::string(buf);
    }
};

inline SpendProfile computeSpendProfile(float mIncome, float eIncome, float eUsage,
                                        bool inDanger, bool airSeen,
                                        int nMex, int nFactory) {
    SpendProfile p;
    float inc = std::clamp(mIncome, 5.0f, 300.0f);
    p.economy = 5.0f;
    p.buildPower = 2.5f;
    p.army = 6.0f * (0.80f + 0.55f * std::min(1.0f, inc / 260.0f));
    p.defense = 4.0f;
    p.airDefense = airSeen ? 2.4f : 1.0f;
    p.sense = 1.2f;
    if (inDanger) {
        p.defense *= 1.55f;
        p.army *= 1.25f;
        p.economy *= 0.82f;
    }
    if (eIncome < eUsage * 1.12f + 2.0f)
        p.economy *= 1.5f;
    if (nMex < 4)
        p.economy *= 1.2f;
    if (nFactory <= 0)
        p.army *= 0.85f;
    return p;
}

// ETA / payback value: gain per second relative to effective metal-equivalent
// cost and build delay. Sooner arrival and shorter payback score higher.
inline float etaValue(float gainPerSec, float metalCost, float energyCost,
                      float energyToMetal, float buildSec, float walkSec,
                      float incomePerSec) {
    if (gainPerSec <= 0.0f) return 0.0f;
    float cost = std::max(1.0f, metalCost + energyCost * std::max(0.0f, energyToMetal));
    float timePenalty = (std::max(0.0f, buildSec) + std::max(0.0f, walkSec)) *
                        std::max(0.5f, incomePerSec) * 0.08f;
    float payback = (cost + timePenalty) / gainPerSec;
    return gainPerSec / (cost + timePenalty) *
           (1.0f + 45.0f / (payback + 30.0f));
}

} // namespace korgai
