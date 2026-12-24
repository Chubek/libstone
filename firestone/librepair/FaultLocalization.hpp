#pragma once
#include "Common.hpp"
#include <cmath>
#include <set>

namespace firestone::repair {
enum class SpectrumMetric { Ochiai, Tarantula, Jaccard, DStar2 };
struct CoverageCase { bool passed; std::set<std::string> executed_sites; };
struct SuspiciousSite {
    std::string id;
    std::size_t failing_hits = 0, passing_hits = 0;
    double score = 0;
};
// Coverage is counted once per test and site. This is statistical suspicion,
// not proof of root cause. Sites absent from all traces are not ranked.
inline std::vector<SuspiciousSite> localize_faults(const std::vector<CoverageCase>& cases,
                                                 SpectrumMetric metric = SpectrumMetric::Ochiai) {
    std::size_t failing = 0, passing = 0;
    std::map<std::string, SuspiciousSite> sites;
    for (const auto& test : cases) {
        if (test.passed) ++passing; else ++failing;
        for (const auto& id : test.executed_sites) {
            if (id.empty()) throw std::invalid_argument("empty coverage site ID");
            auto& site = sites[id]; site.id = id;
            if (test.passed) ++site.passing_hits; else ++site.failing_hits;
        }
    }
    std::vector<SuspiciousSite> result;
    if (!failing) return result;
    for (auto& item : sites) {
        auto& site = item.second;
        double ef = static_cast<double>(site.failing_hits), ep = static_cast<double>(site.passing_hits);
        double nf = static_cast<double>(failing - site.failing_hits);
        switch (metric) {
        case SpectrumMetric::Ochiai:
            site.score = ef ? ef / std::sqrt(static_cast<double>(failing) * (ef + ep)) : 0; break;
        case SpectrumMetric::Tarantula: {
            auto f = ef / static_cast<double>(failing);
            auto p = passing ? ep / static_cast<double>(passing) : 0;
            site.score = f + p > 0 ? f / (f + p) : 0; break;
        }
        case SpectrumMetric::Jaccard: site.score = ef / (ef + ep + nf); break;
        case SpectrumMetric::DStar2:
            site.score = ep + nf > 0 ? ef * ef / (ep + nf) :
                (ef > 0 ? std::numeric_limits<double>::infinity() : 0); break;
        default: throw std::invalid_argument("invalid spectrum metric");
        }
        result.push_back(site);
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.score != b.score ? a.score > b.score : a.id < b.id;
    });
    return result;
}
} // namespace firestone::repair
