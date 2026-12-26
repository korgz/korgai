#pragma once
#include <cstdio>
#include <string>

namespace korgai {

struct PerfSlices {
    double collectMs = 0.0;
    double assignMs = 0.0;
    double factoriesMs = 0.0;
    double armyMs = 0.0;
    double otherMs = 0.0;

    void reset() {
        collectMs = assignMs = factoriesMs = armyMs = otherMs = 0.0;
    }

    double total() const {
        return collectMs + assignMs + factoriesMs + armyMs + otherMs;
    }
};

struct DecisionCounters {
    enum Job {
        ENERGY = 0, CONVERTER, NANO, DEFENSE, AA, RADAR, JAMMER,
        ADV_ENERGY, FUSION, ANTINUKE, LRPC, NUKE, UPGRADE, MEX, RECLAIM,
        SHIELD, COASTAL,
        JOB_COUNT
    };
    int hits[JOB_COUNT] = {};

    void hit(int id) {
        if (id >= 0 && id < JOB_COUNT) ++hits[id];
    }
    void reset() {
        for (int& h : hits) h = 0;
    }
    std::string summary() const {
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "jobs=e%d c%d n%d d%d a%d r%d j%d ae%d f%d an%d l%d nk%d up%d mx%d rc%d sh%d co%d",
                      hits[ENERGY], hits[CONVERTER], hits[NANO], hits[DEFENSE],
                      hits[AA], hits[RADAR], hits[JAMMER], hits[ADV_ENERGY],
                      hits[FUSION], hits[ANTINUKE], hits[LRPC], hits[NUKE],
                      hits[UPGRADE], hits[MEX], hits[RECLAIM], hits[SHIELD], hits[COASTAL]);
        return std::string(buf);
    }
};

} // namespace korgai
