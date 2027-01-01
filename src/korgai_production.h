#pragma once
#include <array>
#include <algorithm>

#include "korgai_catalog.h"

namespace korgai {
namespace Production {

struct RoleWeights {
    std::array<float, 16> w{};
    float& at(UnitRole r) { return w[size_t(std::clamp(int(r), 0, 15))]; }
    const float& at(UnitRole r) const { return w[size_t(std::clamp(int(r), 0, 15))]; }
};

// Early land-factory order rhythm: open with a cheap raider and a
// constructor, then keep roughly half of the early queue as builders while
// interspersing combat roles. -1 means constructor; non-negative values are
// UnitRole enums. Keeping builders flowing early is what turns a single lab
// into a large extractor/power economy instead of stalling at a handful of
// workers.
inline int earlyLandOrderSlot(int index) {
    // Startup rhythm: constructor first, then 1-2 fast raiders, a
    // resurrection support bot (-3 sentinel), the second constructor, then a
    // balanced constructor/combat rotation. -1 means constructor; non-negative
    // values are UnitRole enums.
    static constexpr int seq[] = {
        -1, int(UnitRole::Raider), int(UnitRole::Raider), -3,
        -1, int(UnitRole::Raider), int(UnitRole::Assault), -1,
        int(UnitRole::Riot), int(UnitRole::Raider), -1, int(UnitRole::Skirmish),
        int(UnitRole::Assault), -1, int(UnitRole::Raider), int(UnitRole::Riot),
        -1, int(UnitRole::Raider), int(UnitRole::Skirmish), -1,
        int(UnitRole::Assault), int(UnitRole::Raider), -1, int(UnitRole::Skirmish),
        int(UnitRole::Riot), -1, int(UnitRole::Assault), int(UnitRole::Raider),
        -1, int(UnitRole::Riot), int(UnitRole::Skirmish), -1,
        int(UnitRole::Raider), int(UnitRole::Assault), -1, int(UnitRole::Raider),
        int(UnitRole::Riot), -1, int(UnitRole::Raider)
    };
    static constexpr int tail[] = {
        -1, -1, int(UnitRole::Raider), -1, int(UnitRole::Assault), -1,
        int(UnitRole::Riot), -1, int(UnitRole::Raider), -1,
        int(UnitRole::Skirmish), -1
    };
    const int n = int(sizeof(seq) / sizeof(seq[0]));
    if (index >= 0 && index < n) return seq[index];
    const int m = int(sizeof(tail) / sizeof(tail[0]));
    return tail[size_t(std::max(0, index - n)) % size_t(m)];
}

// Advanced land line: keep a couple of constructors mixed into T2 rather
// than dumping every slot into heavy units, then settle into a balanced
// constructor/combat rotation.
inline int midLandOrderSlot(int index) {
    static constexpr int seq[] = {
        -1, int(UnitRole::Artillery), int(UnitRole::AntiAir), int(UnitRole::Heavy),
        int(UnitRole::Heavy), -1, int(UnitRole::Artillery), int(UnitRole::AntiAir),
        -1, int(UnitRole::Assault), int(UnitRole::Artillery), -1, int(UnitRole::Heavy),
        -1, int(UnitRole::Artillery), int(UnitRole::AntiAir), int(UnitRole::Heavy), -1
    };
    static constexpr int tail[] = {
        -1, int(UnitRole::Artillery), -1, int(UnitRole::Heavy), -1,
        int(UnitRole::Assault), -1, int(UnitRole::AntiAir), int(UnitRole::Raider), -1
    };
    const int n = int(sizeof(seq) / sizeof(seq[0]));
    if (index >= 0 && index < n) return seq[index];
    const int m = int(sizeof(tail) / sizeof(tail[0]));
    return tail[size_t(std::max(0, index - n)) % size_t(m)];
}

// Air line rhythm: one strike aircraft first, then air constructors to feed
// the expanding ground economy, with fighters/raiders folded in afterwards.
inline int airOrderSlot(int index) {
    static constexpr int seq[] = {
        int(UnitRole::Bomber), -1, -1, -1, -1, int(UnitRole::AntiAir),
        int(UnitRole::Raider), -1
    };
    static constexpr int tail[] = {
        -1, int(UnitRole::Bomber), -1, int(UnitRole::Raider), -1,
        -1, int(UnitRole::AntiAir), -1
    };
    const int n = int(sizeof(seq) / sizeof(seq[0]));
    if (index >= 0 && index < n) return seq[index];
    const int m = int(sizeof(tail) / sizeof(tail[0]));
    return tail[size_t(std::max(0, index - n)) % size_t(m)];
}

inline RoleWeights baseRoleWeights(bool airSeen, bool airFactory) {
    RoleWeights rw;
    rw.at(UnitRole::Raider) = 1.25f;
    rw.at(UnitRole::Assault) = 1.35f;
    rw.at(UnitRole::Skirmish) = 1.1f;
    rw.at(UnitRole::Riot) = 0.75f;
    rw.at(UnitRole::Artillery) = 0.95f;
    rw.at(UnitRole::Heavy) = 0.8f;
    rw.at(UnitRole::AntiAir) = airSeen ? 1.5f : 0.0f;
    rw.at(UnitRole::Bomber) = airFactory ? 1.0f : 0.15f;
    rw.at(UnitRole::Scout) = 0.05f;
    return rw;
}

// Counter-mix preference: weights a candidate role by the enemy composition
// we have actually seen. Uses a small matchup matrix (our role -> what it
// answers) instead of only boolean "has enemy heavy" flags.
inline float counterMixBonus(UnitRole ours, const float* enemyRole) {
    if (!enemyRole) return 1.0f;
    float total = 0.0f;
    for (int r = 0; r < 16; ++r) total += std::max(0.0f, enemyRole[r]);
    if (total <= 0.01f) return 1.0f;
    auto share = [&](UnitRole r) {
        return std::max(0.0f, enemyRole[size_t(std::clamp(int(r), 0, 15))]) / total;
    };
    const float eRaider = share(UnitRole::Raider);
    const float eAssault = share(UnitRole::Assault);
    const float eSkirmish = share(UnitRole::Skirmish);
    const float eRiot = share(UnitRole::Riot);
    const float eArtillery = share(UnitRole::Artillery);
    const float eHeavy = share(UnitRole::Heavy);
    const float eAntiAir = share(UnitRole::AntiAir);
    const float eAir = share(UnitRole::Bomber) + eAntiAir;
    float bonus = 0.0f;
    switch (ours) {
        case UnitRole::Raider:
            bonus = 0.55f * eArtillery + 0.25f * eSkirmish + 0.18f * eAntiAir -
                    0.18f * eRiot - 0.12f * eHeavy;
            break;
        case UnitRole::Assault:
            bonus = 0.40f * eHeavy + 0.28f * eSkirmish + 0.30f * eArtillery +
                    0.15f * eRaider - 0.10f * eRiot;
            break;
        case UnitRole::Skirmish:
            bonus = 0.38f * eRiot + 0.30f * eRaider + 0.22f * eAssault +
                    0.10f * eHeavy - 0.10f * eArtillery;
            break;
        case UnitRole::Riot:
            bonus = 0.42f * eRaider + 0.28f * eAssault + 0.18f * eSkirmish -
                    0.15f * eArtillery - 0.12f * eHeavy;
            break;
        case UnitRole::Artillery:
            bonus = 0.55f * eHeavy + 0.45f * eAssault + 0.35f * eSkirmish +
                    0.38f * eRiot + 0.25f * eAir - 0.22f * eRaider;
            break;
        case UnitRole::Heavy:
            bonus = 0.45f * eAssault + 0.32f * eSkirmish + 0.30f * eRiot +
                    0.16f * eRaider - 0.20f * eArtillery;
            break;
        case UnitRole::AntiAir:
            bonus = 0.75f * eAir + 0.12f * eArtillery + 0.08f * eSkirmish;
            break;
        case UnitRole::Bomber:
            bonus = 0.35f * eHeavy + 0.25f * eArtillery + 0.18f * eRiot -
                    0.15f * eAir;
            break;
        default:
            bonus = 0.0f;
            break;
    }
    return std::clamp(1.0f + bonus, 0.68f, 1.72f);
}


// Pairwise per-metal fight value under a square-law attrition model.
// Returns roughly 1 for equal-cost equal-strength units, above 1 for a
// favorable matchup and below 1 for a poor one. Uses only discovered stats.
inline float pairFightValue(const DefInfo& a, const DefInfo& b) {
    if (!a.canAttack) return 0.15f;
    bool bAir = b.isAir;
    float dpsA = bAir ? a.aaDps : (a.antiAirOnly ? 0.0f : a.dps);
    if (dpsA <= 0.01f) return 0.15f;
    float dpsB = a.isAir ? b.aaDps : (b.antiAirOnly ? 0.0f : b.dps);
    if (dpsB <= 0.01f) return 2.10f;
    float hpA = std::max(20.0f, a.health);
    float hpB = std::max(20.0f, b.health);
    float cA = std::max(10.0f, a.costMetal);
    float cB = std::max(10.0f, b.costMetal);
    float spA = std::max(8.0f, a.speed);
    float spB = std::max(8.0f, b.speed);
    float rA = a.weaponRange > 1.0f ? a.weaponRange : 220.0f;
    float rB = b.weaponRange > 1.0f ? b.weaponRange : 220.0f;
    auto splash = [&](const DefInfo& x, const DefInfo& y) -> float {
        if (y.isAir || x.aoe <= 0.01f) return 1.0f;
        float foot = std::max(8.0f, float(std::max(y.xsize, y.zsize)) * 8.0f);
        float s = std::max(20.0f, 2.0f * foot);
        float cov = 3.14159265f * x.aoe * x.aoe / (s * s);
        return 1.0f + (cov > 1.0f ? std::min(1.5f, (cov - 1.0f) / 3.0f) : 0.0f);
    };
    float eA = dpsA * splash(a, b);
    float eB = dpsB * splash(b, a);
    auto closingLoss = [&](float eFoe, float gap, float spd, float c,
                           float h, float cFoe) -> float {
        if (gap <= 0.0f) return 0.0f;
        if (spd <= 0.01f) return 0.85f;
        float f = eFoe * (gap / spd) * c / std::max(1.0f, h * cFoe);
        return std::clamp(f, 0.0f, 0.85f);
    };
    float fa = closingLoss(eB, rB - rA, spA, cA, hpA, cB);
    float fb = closingLoss(eA, rA - rB, spB, cB, hpB, cA);
    float na = (1.0f - fa) / cA;
    float nb = (1.0f - fb) / cB;
    float sB = (eB / hpA) * nb * nb;
    if (sB <= 1e-9f) return 2.0f;
    float sA = (eA / hpB) * na * na;
    float rs = sA / sB;
    float v = 2.0f * rs / (1.0f + rs);
    if (rs > 1.0f && spB > spA)
        v = 1.0f + (v - 1.0f) * spA / spB;
    return std::clamp(v, 0.0f, 2.2f);
}

} // namespace Production
} // namespace korgai
