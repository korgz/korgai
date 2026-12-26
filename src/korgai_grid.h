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
        int x0 = int(std::floor((x - radius) / CELL));
        int x1 = int(std::floor((x + radius) / CELL));
        int z0 = int(std::floor((z - radius) / CELL));
        int z1 = int(std::floor((z + radius) / CELL));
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
