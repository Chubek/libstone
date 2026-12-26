#include <capsule/capsule.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <set>

namespace capsule {
namespace {
void require(bool v,std::string_view message){if(!v)throw Error(std::string(message));}
std::vector<std::string> ordered(std::vector<std::string> xs){std::sort(xs.begin(),xs.end());xs.erase(std::unique(xs.begin(),xs.end()),xs.end());return xs;}
bool accepted(const Recipe& r,Verdict v){return v==Verdict::Proven||(r.allow_bounded&&v==Verdict::Bounded);}
template<class Map,class F> void add(Map& map,Component c,F f){require(valid_digest(c.implementation)&&!c.name.empty()&&!c.version.empty()&&bool(f),"invalid component registration");auto name=c.name;require(map.emplace(name,std::make_pair(std::move(c),std::move(f))).second,"duplicate component registration");}
template<class Map> const auto& lookup(const Map& map,const Component& c){auto it=map.find(c.name);require(it!=map.end()&&it->second.first==c,"component identity not locally registered: "+c.name);return it->second.second;}
void prepare(const Store& s,const Registry& reg,const Recipe& r){
    (void)encode(r);require(reg.toolchain()==r.toolchain,"toolchain identity mismatch");std::set<Digest> seen;std::size_t total=0;
    auto verify_blob=[&](const Digest& d){if(seen.insert(d).second){auto b=s.get(d);require(b.size()<=max_bundle-total,"recipe object budget exceeded");total+=b.size();}};
    for(auto* d:{&r.source,&r.ir,&r.target,&r.toolchain,&r.semantics})verify_blob(*d);
    for(auto& [_,v]:r.inputs)verify_blob(v.content);
    for(auto& x:r.stages){(void)reg.pass(x.pass);(void)reg.validator(x.validator);verify_blob(x.pass.implementation);verify_blob(x.validator.implementation);if(x.guard_checker){(void)reg.guard(*x.guard_checker);verify_blob(x.guard_checker->implementation);}}
    reg.check_recipe(s,r);
}

bool check_guard(Context& context, const Registry& registry, const Stage& stage) {
    if (!stage.guard_checker) return true;
    const auto assumption = context.input(stage.guard);
    const bool held = registry.guard(*stage.guard_checker)(context, assumption);
    require(context.healthy(), "guard suppressed a context failure");
    return held;
}

Evidence validate(Store& store, const Registry& registry, const Stage& stage,
                  Context& context, std::string_view prior, std::string_view candidate) {
    auto result = registry.validator(stage.validator)(context, prior, candidate);
    require(context.healthy(), "validator suppressed a context failure");
    require(static_cast<unsigned>(result.verdict) <= static_cast<unsigned>(Verdict::Refuted)
                && !result.scope.empty() && result.scope.size() <= 65536 && !result.evidence.empty(),
            "invalid validation evidence");
    context.account(result.evidence.size());
    return {result.verdict, std::move(result.scope), result.checked, store.put(result.evidence)};
}
}
Context::Context(const Store& s,const Recipe& r,const Stage& t,std::size_t i):store_(s),recipe_(r),stage_(t),rng_(r.seed+0x9e3779b97f4a7c15ULL*(i+1)){}
void Context::tick(std::uint64_t n){if(failed_||n>stage_.budget.steps-steps_){failed_=true;throw Error("step budget exceeded or context failed");}steps_+=n;}
void Context::account(std::uint64_t n){if(failed_||n>stage_.budget.bytes-bytes_){failed_=true;throw Error("byte budget exceeded or context failed");}bytes_+=n;}
Bytes Context::input(std::string_view n){try{tick();auto name=std::string(n);require(std::binary_search(stage_.reads.begin(),stage_.reads.end(),name),"input capability denied");auto& v=recipe_.inputs.at(name);require(v.category!=Category::Cache,"derived cache cannot be a semantic input");auto b=store_.get(v.content);account(b.size());if(std::find(read_.begin(),read_.end(),name)==read_.end())read_.push_back(name);return b;}catch(...){failed_=true;throw;}}
std::string Context::environment(std::string_view n){try{tick();auto name=std::string(n);require(std::binary_search(stage_.environment.begin(),stage_.environment.end(),name),"environment capability denied");auto& e=recipe_.environment.at(name);require(e.pinned,"environment property excluded");account(e.value.size());if(std::find(env_.begin(),env_.end(),name)==env_.end())env_.push_back(name);return e.value;}catch(...){failed_=true;throw;}}
Bytes Context::target(){try{tick();auto b=store_.get(recipe_.target);account(b.size());return b;}catch(...){failed_=true;throw;}}
Bytes Context::semantics(){try{tick();auto b=store_.get(recipe_.semantics);account(b.size());return b;}catch(...){failed_=true;throw;}}
std::uint64_t Context::random(){tick();auto z=(rng_+=0x9e3779b97f4a7c15ULL);z=(z^(z>>30))*0xbf58476d1ce4e5b9ULL;z=(z^(z>>27))*0x94d049bb133111ebULL;return z^(z>>31);}
std::vector<std::string> Context::reads() const{return ordered(read_);}
std::vector<std::string> Context::environments() const{return ordered(env_);}
Registry::Registry(Digest d):toolchain_(std::move(d)){require(valid_digest(toolchain_),"invalid toolchain digest");}
void Registry::add_pass(Component c,Pass f){add(passes_,std::move(c),std::move(f));}
void Registry::add_validator(Component c,Validator f){add(validators_,std::move(c),std::move(f));}
void Registry::add_guard(Component c,Guard f){add(guards_,std::move(c),std::move(f));}
const Pass& Registry::pass(const Component& c)const{return lookup(passes_,c);}
const Validator& Registry::validator(const Component& c)const{return lookup(validators_,c);}
const Guard& Registry::guard(const Component& c)const{return lookup(guards_,c);}
Execution run(Store& store, const Registry& registry, const Recipe& recipe) {
    prepare(store, registry, recipe);
    Execution result;
    auto& manifest = result.manifest;
    manifest.recipe = recipe;
    auto current = recipe.ir;

    for (std::size_t i = 0; i < recipe.stages.size(); ++i) {
        const auto& stage = recipe.stages[i];
        Step step;
        step.before = step.selected = current;
        step.decision = Decision::Fallback;
        Context context(store, recipe, stage, i);
        const auto begin = std::chrono::steady_clock::now();
        std::size_t input_bytes = 0, candidate_bytes = 0;
        try {
            const auto input = store.get(current);
            input_bytes = input.size();
            context.account(input.size());
            if (!check_guard(context, registry, stage)) {
                step.reason = "guard rejected assumption";
                step.evidence = {Verdict::Unknown, "guard did not hold", 0,
                                 store.put("guard rejected; prior IR retained")};
            } else {
                const auto candidate = registry.pass(stage.pass)(context, input);
                require(context.healthy(), "pass suppressed a context failure");
                candidate_bytes = candidate.size();
                context.account(candidate.size());
                step.candidate = store.put(candidate);
                step.evidence = validate(store, registry, stage, context, input, candidate);
                if (accepted(recipe, step.evidence.verdict)) {
                    step.selected = step.candidate;
                    step.decision = Decision::Accepted;
                    step.reason = "validator accepted under recorded policy";
                } else {
                    step.reason = "insufficient or refuted validation; prior IR retained";
                }
            }
        } catch (const std::exception&) {
            // Exception strings can contain nondeterministic or sensitive data.
            step.decision = Decision::Error;
            step.reason = "pass, guard, validator or resource budget failed; prior IR retained";
            step.selected = step.before;
            step.evidence = {Verdict::Unknown, "execution failure", 0,
                             store.put("execution failed before publication")};
        } catch (...) {
            step.decision = Decision::Error;
            step.reason = "native callback failed; prior IR retained";
            step.selected = step.before;
            step.evidence = {Verdict::Unknown, "native callback failure", 0,
                             store.put("native callback failed before publication")};
        }
        step.inputs = context.reads();
        step.environment = context.environments();
        current = step.selected;
        manifest.steps.push_back(std::move(step));
        const auto elapsed = std::chrono::steady_clock::now() - begin;
        const auto nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed);
        result.measurements.push_back({i, std::uint64_t(nanoseconds.count()), input_bytes, candidate_bytes});
    }
    manifest.output = current;
    verify(store, manifest);
    return result;
}

Replay replay(Store& store, const Registry& registry, const Digest& id) {
    const auto original = load(store, id);
    const auto execution = run(store, registry, original.recipe);
    const auto& local = execution.manifest;
    const auto replayed = save(store, local);
    if (replayed == id) return {true, true, replayed, "canonical manifest, evidence and output bytes reproduced"};
    if (original.recipe.reproducibility == Reproducibility::Bytes)
        return {false, false, replayed, diff(original, local)};

    // Validate the imported output against the local output; this checks only final IR.
    const auto& recipe = original.recipe;
    const auto& stage = recipe.stages.back();
    try {
        Context context(store, recipe, stage, recipe.stages.size() - 1);
        const auto prior = store.get(local.output);
        context.account(prior.size());
        const auto candidate = store.get(original.output);
        context.account(candidate.size());
        if (!check_guard(context, registry, stage))
            return {false, false, replayed, "final comparison guard rejected"};
        const auto evidence = validate(store, registry, stage, context, prior, candidate);
        const auto matched = accepted(recipe, evidence.verdict);
        constexpr std::array verdicts{"unknown", "tested", "bounded", "proven", "refuted"};
        std::string reason = matched ? "final outputs equivalent within validator scope: "
                                     : "final outputs not validated equivalent; validator scope: ";
        reason += evidence.scope;
        reason += "\nverdict: ";
        reason += verdicts[static_cast<unsigned>(evidence.verdict)];
        reason += "; checked: " + std::to_string(evidence.checked) + "; evidence: " + evidence.artifact;
        return {matched, false, replayed, std::move(reason)};
    } catch (...) {
        return {false, false, replayed, "semantic comparison failed"};
    }
}
void RevisionGate::advance(std::uint64_t r){std::lock_guard lock(mu_);require(r>revision_,"revision must increase");revision_=r;expected_.reset();published_.reset();}
void RevisionGate::advance(const Recipe& r){auto key=recipe_id(r);std::lock_guard lock(mu_);require(r.revision>revision_,"revision must increase");revision_=r.revision;expected_=std::move(key);published_.reset();}
bool RevisionGate::publish(const Manifest& manifest) {
    std::lock_guard lock(mu_);
    if (manifest.recipe.revision != revision_) return false;
    auto key = recipe_id(manifest.recipe);
    if (expected_ && *expected_ != key) return false;
    auto digest = hash(encode(manifest));
    // The revision-only overload binds the first valid publication for this revision.
    expected_ = std::move(key);
    published_ = std::move(digest);
    return true;
}
std::optional<Digest> RevisionGate::current()const{std::lock_guard lock(mu_);return published_;}
void Cache::remember(Store& s,const Digest& d){auto m=load(s,d);auto k=recipe_id(m.recipe);std::lock_guard lock(mu_);entries_[k]=d;}
std::optional<Digest> Cache::find(const Store& s,const Recipe& r)const{auto k=recipe_id(r);Digest d;{std::lock_guard lock(mu_);auto p=entries_.find(k);if(p==entries_.end())return {};d=p->second;}try{auto m=load(s,d);if(m.recipe!=r)return {};return d;}catch(...){return {};}}
}
