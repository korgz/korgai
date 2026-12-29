#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace korgai {

// Small exact spatial hash for unit/building queries. Points are indexed into
// fixed square buckets; callers still perform their own exact distance tests.
class SpatialGrid {
public:
    static constexpr float CELL = 256.0f;

    void clear() { buckets.clear(); }
    bool empty() const { return buckets.empty(); }

    void add(int id, float x, float z) {
        int cx = int(std::floor(x / CELL));
        int cz = int(std::floor(z / CELL));
        buckets[key(cx, cz)].push_back(id);
    }

    void query(float x, float z, float radius, std::vector<int>& out) const {
        out.clear();
        if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(radius) ||
            radius < 0.0f)
            return;
        radius = std::min(radius, 8192.0f);
        float x0f = (x - radius) / CELL, x1f = (x + radius) / CELL;
        float z0f = (z - radius) / CELL, z1f = (z + radius) / CELL;
        if (!std::isfinite(x0f) || !std::isfinite(x1f) ||
            !std::isfinite(z0f) || !std::isfinite(z1f))
            return;
        // Limit the cell span so a degenerate coordinate cannot trigger an
        // unbounded nested loop.
        int x0 = std::clamp(int(std::floor(x0f)), -10000, 10000);
        int x1 = std::clamp(int(std::floor(x1f)), -10000, 10000);
        int z0 = std::clamp(int(std::floor(z0f)), -10000, 10000);
        int z1 = std::clamp(int(std::floor(z1f)), -10000, 10000);
        if (x1 - x0 > 128 || z1 - z0 > 128) return;
        for (int cz = z0; cz <= z1; ++cz) {
            for (int cx = x0; cx <= x1; ++cx) {
                auto it = buckets.find(key(cx, cz));
                if (it == buckets.end()) continue;
                out.insert(out.end(), it->second.begin(), it->second.end());
            }
        }
    }

private:
    static std::uint64_t key(int cx, int cz) {
        return (std::uint64_t(std::uint32_t(cx)) << 32) |
               std::uint64_t(std::uint32_t(cz));
    }
    std::unordered_map<std::uint64_t, std::vector<int>> buckets;
};

} // namespace korgai
