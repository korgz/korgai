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
    // Factory-side demand multipliers derived from the same bank/load/threat
    // state as the builder market. They scale production targets without
    // double-counting raw income (which is already in the target formulas).
    float builderNeed = 1.0f;
    float armyNeed = 1.0f;

    std::string summary() const {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "spend=e%.2f b%.2f a%.2f d%.2f aa%.2f s%.2f",
                      economy, buildPower, army, defense, airDefense, sense);
        return std::string(buf);
    }
};

inline SpendProfile computeSpendProfile(float mIncome, float eIncome, float eUsage,
                                        bool inDanger, bool airSeen,
                                        int nMex, int nFactory,
                                        float metalFill = -1.0f,
                                        float energyFill = -1.0f,
                                        int activeSites = 0,
                                        float threatRatio = 0.0f) {
    SpendProfile p;
    float inc = std::clamp(mIncome, 5.0f, 300.0f);
    p.economy = 5.0f;
    p.buildPower = 2.5f;
    p.army = 6.0f * (0.80f + 0.55f * std::min(1.0f, inc / 260.0f));
    p.defense = 4.0f;
    p.airDefense = airSeen ? 2.4f : 1.0f;
    p.sense = 1.2f;
    bool energyDeficit = (eIncome < eUsage * 1.12f + 2.0f);
    if (inDanger) {
        p.defense *= 1.55f;
        p.army *= 1.25f;
        p.economy *= 0.82f;
    }
    if (activeSites >= 4) p.buildPower *= 1.12f;
    if (activeSites >= 8) p.buildPower *= 1.12f;
    if (metalFill >= 0.60f) {
        float extra = std::clamp((metalFill - 0.60f) / 0.35f, 0.0f, 1.0f);
        p.buildPower *= 1.18f + 0.22f * extra;
        p.armyNeed *= 1.10f + 0.22f * extra;
        p.builderNeed *= 1.08f + 0.18f * extra;
        p.economy *= 1.0f + 0.05f * extra;
    }
    if (energyFill >= 0.0f && energyFill < 0.20f && !energyDeficit) {
        p.economy *= 1.12f;
        p.builderNeed *= 1.06f;
    }
    if (energyFill >= 0.85f && eIncome > eUsage * 1.5f + 5.0f) {
        p.economy *= 0.90f;
        p.buildPower *= 1.08f;
    }
    if (threatRatio > 1.15f) {
        p.defense *= 1.22f;
        p.armyNeed *= 1.12f;
        p.builderNeed *= 0.90f;
        p.economy *= 0.92f;
    }
    if (threatRatio > 1.80f) {
        p.defense *= 1.18f;
        p.armyNeed *= 1.12f;
        p.builderNeed *= 0.92f;
    }
    if (energyDeficit)
        p.economy *= 1.5f;
    if (nMex < 4)
        p.economy *= 1.2f;
    if (nFactory <= 0)
        p.army *= 0.85f;
    return p;
}

// Per-type constructor caps derived from the global builder budget so the
// portfolio scales with workload/income instead of sitting at fixed 32/14/30
// constants until the global cap takes over.
struct CtorTargets {
    int t1 = 32;
    int t2 = 14;
    int air = 30;
    int advAir = 10;
};

inline CtorTargets computeCtorTargets(int totalBuilderTarget) {
    int t = std::clamp(totalBuilderTarget, 2, 140);
    CtorTargets ct;
    ct.t1 = std::clamp((t * 55 + 50) / 100, 8, 48);
    ct.t2 = std::clamp((t * 40 + 50) / 100, 4, 28);
    ct.air = std::clamp((t * 55 + 50) / 100, 6, 50);
    ct.advAir = std::clamp((t * 20 + 50) / 100, 2, 18);
    return ct;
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
