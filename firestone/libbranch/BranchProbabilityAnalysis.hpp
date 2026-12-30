#pragma once
#include "BranchIR.hpp"
#include <cmath>
namespace libstone::firestone::libbranch {
enum class PredictionSource { Exact, Profile, Explicit, ColdHint, Loop, Uniform };
struct EdgeProbability { double probability{}; PredictionSource source{PredictionSource::Uniform}; };
struct BranchProbabilities {
    Word fingerprint{};
    std::map<EdgeID,EdgeProbability> edges;
    double at(EdgeID e) const { return edges.at(e).probability; }
    void validate(const CFG& cfg) const {
        cfg.validate();
        if(fingerprint!=cfg.fingerprint() || edges.size()!=cfg.edges().size())
            throw std::invalid_argument("stale branch probabilities");
        for(const auto& [id,b]:cfg.blocks) {
            double sum=0;
            for(unsigned s=0;s<b.term.degree();++s) {
                double p=at({id,s});
                if(!std::isfinite(p)||p<0||p>1) throw std::invalid_argument("invalid edge probability");
                sum+=p;
            }
            if(b.term.degree() && std::abs(sum-1)>1e-12) throw std::invalid_argument("edge probabilities must sum to one");
        }
    }
};
struct ProbabilityOptions {
    double likely{0.90}, loop{0.90}, cold{0.95};
    double profile_pseudocount{0.5}; // smoothing for observed branches
};
class BranchProbabilityAnalysis {
    ProbabilityOptions options_;
    static bool reaches(const CFG& cfg,BlockID from,BlockID to) {
        std::set<BlockID> visited{from};
        std::vector<BlockID> todo{from};
        while(!todo.empty()) {
            auto id=todo.back(); todo.pop_back();
            if(id==to) return true;
            const auto& t=cfg.at(id).term;
            for(unsigned s=0;s<t.degree();++s) if(visited.insert(t.targets[s]).second) todo.push_back(t.targets[s]);
        }
        return false;
    }
public:
    explicit BranchProbabilityAnalysis(ProbabilityOptions o={}):options_(o) {
        for(double p:{o.likely,o.loop,o.cold})
            if(!std::isfinite(p)||p<0.5||p>=1.0) throw std::invalid_argument("invalid heuristic probability");
        if(!std::isfinite(o.profile_pseudocount)||o.profile_pseudocount<0)
            throw std::invalid_argument("invalid profile smoothing");
    }
    BranchProbabilities run(const CFG& cfg,const Profile* profile=nullptr) const {
        cfg.validate(); if(profile) profile->validate(cfg);
        BranchProbabilities result{cfg.fingerprint(),{}};
        for(const auto& [id,b]:cfg.blocks) {
            const auto& t=b.term;
            if(t.kind==TermKind::Return) continue;
            if(t.kind==TermKind::Jump) {result.edges[{id,0}]={1,PredictionSource::Exact};continue;}
            double p=0.5; auto source=PredictionSource::Uniform;
            if(t.value.is_constant()) {p=t.value.value?1:0;source=PredictionSource::Exact;}
            else if(profile && (profile->counts.at({id,0}) || profile->counts.at({id,1}))) {
                long double a=profile->counts.at({id,0}), z=profile->counts.at({id,1}), s=options_.profile_pseudocount;
                // Preserve both observed/smoothed outcomes despite rounding near 0/1.
                // Below half a double ULP at 1, use that floor rather than an
                // accidental exact zero (which could change reachability).
                // Scale before addition to avoid overflow with huge pseudocounts.
                long double scale=std::max({a,z,s});
                a/=scale;z/=scale;s/=scale;
                p=static_cast<double>((a+s)/(a+z+2*s));
                if(a+s>0 && z+s>0) {
                    const double floor=std::numeric_limits<double>::epsilon()/2;
                    p=std::clamp(p,floor,1-floor);
                }
                source=PredictionSource::Profile;
            } else if(t.hint!=Hint::None) {
                p=t.hint==Hint::LikelyTrue?options_.likely:1-options_.likely;source=PredictionSource::Explicit;
            } else if(cfg.at(t.targets[0]).cold_hint!=cfg.at(t.targets[1]).cold_hint) {
                p=cfg.at(t.targets[0]).cold_hint?1-options_.cold:options_.cold;source=PredictionSource::ColdHint;
            } else {
                bool a=reaches(cfg,t.targets[0],id), z=reaches(cfg,t.targets[1],id);
                if(a!=z) {p=a?options_.loop:1-options_.loop;source=PredictionSource::Loop;}
            }
            result.edges[{id,0}]={p,source};result.edges[{id,1}]={1-p,source};
        }
        result.validate(cfg);return result;
    }
};
} // namespace
