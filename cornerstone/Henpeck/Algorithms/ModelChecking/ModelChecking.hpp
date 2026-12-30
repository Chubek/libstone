#pragma once
#include "../../Solvers/SatProof.hpp"
#include "../../Logics/Temporal.hpp"
#include <tuple>

namespace henpeck::algorithms::model_checking {
namespace fp = Firestone::proof;
using logics::Kripke;
using logics::State;
using logics::States;
using logics::CTL;

// Checked finite-state evidence, explicitly separate from HOL theorems.
struct Evidence {
    fp::Status status=fp::Status::Unknown;
    States invariant;
    std::vector<State> trace;
};
namespace safety_detail {
inline fp::Limits remaining(const fp::Budget& b){
    auto limits=b.limits();
    limits.steps-=b.used();
    return limits;
}
inline fp::Diagnostic replay(const Kripke& graph,const States& safe,const Evidence& evidence,fp::Budget& b){
    graph.validate(b);logics::temporal_detail::validate_states(graph,safe,b);
    if(evidence.status==fp::Status::Counterexample){
        fp::require(evidence.invariant.empty()&&!evidence.trace.empty(),"mixed or absent trace");
        fp::bounded(evidence.trace.size()<=b.limits().nodes,"trace length limit");
        fp::require(graph.initial.count(evidence.trace.front())!=0,"trace must start initially");
        for(std::size_t n=1;n<evidence.trace.size();++n){
            b.tick();const auto src=evidence.trace[n-1],dst=evidence.trace[n];
            fp::require(src<graph.successors.size()&&dst<graph.successors.size(),"invalid trace index");
            bool found=false;for(auto d:graph.successors[src]){b.tick();if(d==dst){found=true;break;}}
            fp::require(found,"trace edge missing");
        }
        fp::require(!safe.count(evidence.trace.back()),"trace ends safely");
        return {fp::Status::Counterexample,"validated initial-to-unsafe path",{}};
    }
    fp::require(evidence.status==fp::Status::Checked&&evidence.trace.empty(),"no definitive safety evidence");
    logics::temporal_detail::validate_states(graph,evidence.invariant,b);
    for(auto s:graph.initial){b.tick();fp::require(evidence.invariant.count(s)!=0,"initial state outside invariant");}
    for(auto s:evidence.invariant){
        b.tick();fp::require(safe.count(s)!=0,"invariant contains unsafe state");
        for(auto d:graph.successors[s]){b.tick();fp::require(evidence.invariant.count(d)!=0,"invariant not inductive");}
    }
    return {fp::Status::Checked,"checked initial inclusion, transition closure, safety",{}};
}
}
inline fp::Diagnostic check(const Kripke& graph,const States& safe,const Evidence& evidence,fp::Limits limits={}){
    try{
        fp::Budget b(limits);
        return safety_detail::replay(graph,safe,evidence,b);
    }catch(const fp::Error& e){return {e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){return {fp::Status::ResourceLimit,"allocation failure",{}};}
}
struct PDRStats {
    std::size_t frames=0, obligations=0, predecessor_queries=0,
        blocked_cubes=0, generalized_bits=0, pushed_clauses=0;
};
struct PDRResult {Evidence evidence;PDRStats stats;std::string detail;};
struct Cube {
    State mask=0,bits=0;
    bool matches(State s)const noexcept{return (s&mask)==bits;}
    friend bool operator<(const Cube& a,const Cube& b){return std::tie(a.mask,a.bits)<std::tie(b.mask,b.bits);}
};

// Explicit-state IC3/PDR. Frames represent conjunctions of blocking clauses
// over the binary state index, clipped to valid states. Relative induction
// queries enumerate real transitions rather than invoke an external SAT oracle.
class PDR {
    const Kripke& g_;
    const States& safe_;
    fp::Budget b_;
    std::vector<States> frames_;
    std::vector<std::vector<State>> predecessors_;
    std::set<Cube> clauses_; // reusable generalized blocking clauses
    State full_mask_=0;
    PDRStats stats_;
    std::vector<State> trace_;
    void append_frame(){
        const auto n=frames_.size()+1;
        fp::bounded(n<=b_.limits().depth&&n<=b_.limits().nodes,"PDR frame limit");
        fp::bounded(n<=b_.limits().nodes/g_.successors.size(),"PDR frame storage limit");
        b_.tick(safe_.size()+1);frames_.push_back(safe_);stats_.frames=n;
    }
    std::optional<State> predecessor(std::size_t frame,State target){
        ++stats_.predecessor_queries;
        b_.tick();
        for(auto src:predecessors_[target]){b_.tick();if(frames_[frame].count(src))return src;}
        return {};
    }
    bool initial_intersects(const Cube& cube){
        for(auto s:g_.initial){b_.tick();if(cube.matches(s))return true;}
        return false;
    }
    bool intersects(const States& frame,const Cube& cube){
        for(auto s:frame){b_.tick();if(cube.matches(s))return true;}
        return false;
    }
    bool has_predecessor(std::size_t f,const Cube& cube){
        ++stats_.predecessor_queries;b_.tick();
        for(auto s:frames_[f])for(auto d:g_.successors[s]){
            b_.tick();if(cube.matches(d))return true;
        }
        return false;
    }
    void remove(std::size_t f,const Cube& cube){
        auto& frame=frames_[f];
        for(auto i=frame.begin();i!=frame.end();){
            b_.tick();if(cube.matches(*i))i=frame.erase(i);else ++i;
        }
    }
    // Try dropping literals in a cube while preserving both initial exclusion
    // and relative induction against the previous frame. This stronger
    // admissibility test (no predecessor at all) is always sound.
    Cube generalize(State s,std::size_t level){
        Cube cube{full_mask_,s&full_mask_};
        for(State bit=1;bit&&(bit&full_mask_);bit<<=1){
            b_.tick();Cube proposal{cube.mask&~bit,cube.bits&~bit};
            if(!initial_intersects(proposal)&&!has_predecessor(level-1,proposal)){
                cube=proposal;++stats_.generalized_bits;
            }
        }
        return cube;
    }
    // An obligation denotes a state with a concrete suffix to bad. If
    // blocking recursively hits an initial state, unwind gives the prefix
    // of that very path, not an unrelated witness.
    bool block(State s,std::size_t level,std::size_t depth){
        b_.depth(depth);b_.tick();++stats_.obligations;
        if(g_.initial.count(s)){trace_={s};return false;}
        fp::require(level!=0,"noninitial level-zero obligation");
        while(auto p=predecessor(level-1,s)){
            if(!block(*p,level-1,depth+1)){
                fp::bounded(trace_.size()<b_.limits().nodes,"PDR trace limit");
                trace_.push_back(s);return false;
            }
        }
        auto cube=generalize(s,level);
        fp::bounded(clauses_.size()<b_.limits().nodes||clauses_.count(cube),"PDR clause storage limit");
        clauses_.insert(cube);++stats_.blocked_cubes;
        for(std::size_t f=1;f<=level;++f)remove(f,cube);
        return true;
    }
    std::optional<std::pair<State,State>> bad_edge(const States& frame){
        for(auto s:frame)for(auto d:g_.successors[s]){
            b_.tick();if(!safe_.count(d))return std::make_pair(s,d);
        }
        return {};
    }
    void push_clauses(std::size_t last){
        for(std::size_t i=1;i<last;++i)for(const auto& cube:clauses_){
            b_.tick();
            if(intersects(frames_[i+1],cube)&&!intersects(frames_[i],cube)&&!has_predecessor(i,cube)){
                remove(i+1,cube);++stats_.pushed_clauses;
            }
        }
    }
    PDRResult finish(Evidence evidence){
        const auto checked=safety_detail::replay(g_,safe_,evidence,b_);
        return {std::move(evidence),stats_,checked.message};
    }
public:
    PDR(const Kripke& graph,const States& safe,fp::Limits limits={})
        :g_(graph),safe_(safe),b_(limits){}
    PDR(Kripke&&,const States&,fp::Limits={})=delete;
    PDR(const Kripke&,States&&,fp::Limits={})=delete;
    PDRResult run(){
        // Re-running starts from a fresh search.
        b_=fp::Budget(b_.limits());frames_.clear();predecessors_.clear();
        clauses_.clear();stats_={};trace_.clear();full_mask_=0;
        try{
            g_.validate(b_);logics::temporal_detail::validate_states(g_,safe_,b_);
            // Check violations requiring no search before allocating the
            // reverse index or any noninitial frames.
            stats_.frames=1;
            for(auto s:g_.initial){b_.tick();if(!safe_.count(s))return finish({fp::Status::Counterexample,{}, {s}});}
            if(auto e=bad_edge(g_.initial))return finish({fp::Status::Counterexample,{}, {e->first,e->second}});
            predecessors_.resize(g_.successors.size());
            std::size_t edges=0;
            for(State s=0;s<g_.successors.size();++s)for(auto d:g_.successors[s]){
                b_.tick();fp::bounded(edges++<b_.limits().nodes,"PDR edge storage limit");predecessors_[d].push_back(s);
            }
            for(State last=g_.successors.size()-1;last;last>>=1)full_mask_=(full_mask_<<1)|State(1);
            // F0 is exactly Init, F1 is the property.
            frames_.push_back(g_.initial);
            append_frame();
            for(std::size_t k=1;;++k){
                b_.tick();
                while(auto edge=bad_edge(frames_[k])){
                    if(!block(edge->first,k,1)){
                        fp::bounded(trace_.size()<b_.limits().nodes,"PDR trace limit");
                        trace_.push_back(edge->second);
                        return finish({fp::Status::Counterexample,{},std::move(trace_)});
                    }
                }
                // post(F_k) implies P, so extend the sequence. Propagate a
                // clause only if it holds in the previous frame and excludes
                // no successor of that frame.
                append_frame();push_clauses(k+1);
                for(std::size_t i=1;i<=k;++i){
                    b_.tick(frames_[i].size()+frames_[i+1].size()+1);
                    if(frames_[i]==frames_[i+1])return finish({fp::Status::Checked,frames_[i],{}});
                }
            }
        }catch(const fp::Error& e){return {{e.status(),{},{}},stats_,e.what()};}
        catch(const std::bad_alloc&){return {{fp::Status::ResourceLimit,{},{}},stats_,"allocation failure"};}
    }
};
inline PDRResult pdr(const Kripke& graph,const States& safe,fp::Limits limits={}){
    return PDR(graph,safe,limits).run();
}

// Optional proof-producing bridge: encode the exact validated invariant
// (not a fresh reachability search) as the existing HOL safety obligations.
inline logics::SafetyResult prove_invariant(const Kripke& g,const States& safe,const Evidence& evidence,fp::Limits limits={}){
    logics::SafetyResult r;
    try{
        fp::Budget b(limits);
        const auto valid=safety_detail::replay(g,safe,evidence,b);
        if(valid.status==fp::Status::Counterexample){
            r.status=valid.status;
            r.reachability.counterexample=evidence.trace;
            return r;
        }
        r.reachability.reachable=evidence.invariant;
        r.claims=logics::temporal_detail::safety_claims(g,safe,evidence.invariant,b);
        const fp::Theory theory(fp::Logic::ClassicalHOL);
        for(const auto& claim:r.claims){
            auto cert=fp::certificate(theory,{{fp::Rule::Finite,{},fp::certificate_terms(claim)}},0,claim,limits);
            // Reserve room for bit-blast generation and replay when finite
            // reflection would enumerate too many assignments.
            auto local=safety_detail::remaining(b);
            local.steps/=2;
            auto checked=fp::Kernel().check(theory,cert,{},local);
            b.tick(checked.steps);
            if(checked.diagnostic.status==fp::Status::ResourceLimit){
                auto proof=solvers::sat::generate_bitblast(claim,b);
                fp::bounded(proof.has_value(),"limited finite reflection and no bit-blast proof");
                cert.nodes.front().rule=fp::Rule::BitBlastRUP;
                cert.nodes.front().clauses=std::move(*proof);
                checked=fp::Kernel().check(theory,cert,{},safety_detail::remaining(b));
                b.tick(checked.steps);
            }
            if(checked.diagnostic.status!=fp::Status::Checked){
                r.status=checked.diagnostic.status;
                r.certificates.clear();
                return r;
            }
            r.certificates.push_back(std::move(cert));
        }
        r.status=fp::Status::Checked;
        return r;
    }catch(const fp::Error& e){r.status=e.status();r.certificates.clear();return r;}
    catch(const std::bad_alloc&){r.status=fp::Status::ResourceLimit;r.certificates.clear();return r;}
}
}
