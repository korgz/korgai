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

// Priced job terms shared by builder proposals: metal + energy opportunity
// cost + builder wage for walk/build time + staging/lockup/future-commitment
// cost, with a late-start horizon discount on the gain. This is a compact,
// original model for KorgAI's public-callback economy.
struct JobPrice {
    float value = 0.0f;
    float mCost = 0.0f;
    float timeCost = 0.0f;
    float eCost = 0.0f;
    float riskMul = 1.0f;
    float buildSec = 0.0f;
    float effectiveGain = 0.0f;
};

inline JobPrice priceJob(float gain, float metalCost, float energyCost,
                         float energyToMetal, float rawBuildSec,
                         float walkSec, float riskMul, float wage,
                         float metalIncome, float paybackHorizon) {
    JobPrice p;
    const float hz = std::max(45.0f, paybackHorizon);
    float feedBuild = std::max(0.5f, rawBuildSec);
    if (metalIncome > 0.05f && metalCost > 0.0f) {
        // A build cannot finish faster than income can feed it once the bank
        // is mostly committed; this stops underpricing long projects.
        float feedSec = std::max(0.0f, metalCost * 0.65f - metalIncome * 4.0f) /
                        std::max(1.0f, metalIncome);
        feedBuild = std::max(rawBuildSec, std::min(rawBuildSec * 4.0f, feedSec));
    }
    float late = std::clamp(1.0f - (walkSec + feedBuild * 0.5f) / hz, 0.25f, 1.0f);
    p.effectiveGain = std::max(0.0f, gain) * late;
    p.buildSec = feedBuild;
    p.riskMul = std::clamp(riskMul, 0.35f, 1.0f);
    p.mCost = std::max(0.0f, metalCost);
    p.eCost = std::max(0.0f, energyCost) * std::max(0.0f, energyToMetal);
    float time = std::max(0.0f, walkSec) + feedBuild;
    p.timeCost = time * std::max(0.4f, wage);
    float lock = std::max(0.0f, metalCost) * (feedBuild / hz) * 0.30f;
    float riskCost = p.mCost * (1.0f - p.riskMul) * 0.65f;
    float denom = std::max(1.0f, p.mCost + p.eCost + p.timeCost + lock + riskCost);
    p.value = p.effectiveGain / denom;
    return p;
}

// A wall slot holds one tower, so a placement's worth is how much valuable
// uncovered ground it protects adjusted for local threat, not raw tower DPS.
inline float defenseGapValue(float protectedValue, float threat, int covered) {
    return (std::max(0.0f, protectedValue) + std::max(0.0f, threat) * 0.25f) /
           (1.0f + 1.25f * float(std::max(0, covered)));
}

} // namespace Market
} // namespace korgai
