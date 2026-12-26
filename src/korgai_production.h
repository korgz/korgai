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

} // namespace Production
} // namespace korgai
