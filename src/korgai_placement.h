#pragma once
#include <algorithm>
#include <cmath>

namespace korgai {
namespace Placement {

inline float footprintPitch(int xsize, int zsize) {
    return std::max(16.0f, float(std::max(xsize, zsize)) * 8.0f);
}

inline float latticePitch(int xsize, int zsize, float clearance) {
    float step = std::max(clearance, footprintPitch(xsize, zsize) + 12.0f);
    return std::max(16.0f, std::ceil(step / 16.0f) * 16.0f);
}

inline float aisleFromHulls(float widestHullSide) {
    return std::clamp(widestHullSide * 2.0f, 64.0f, 300.0f);
}

} // namespace Placement
} // namespace korgai
