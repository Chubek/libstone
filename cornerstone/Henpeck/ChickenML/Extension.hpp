#pragma once
#include "Replay.hpp"
#include "../SDK/Plugin.hpp"

namespace Henpeck::ChickenML {
using PlanProducer=std::function<std::optional<std::string>(const GoalSnapshot&)>;
// Language-independent metalanguage embedding seam. A process, interpreter
// callback or other producer returns a plan, never theorems. Registry then
// checks the resulting certificate with the original goal and axiom policy.
inline void register_plan_producer(sdk::Registry& registry,std::string name,PlanProducer producer){
    proof::require(bool(producer),"missing ChickenML plan producer");
    registry.add(std::move(name),HENPECK_PLUGIN_PROVER,
        [producer=std::move(producer)](const sdk::Request& request)->std::optional<std::string>{
            proof::require(request.role==sdk::Role::Prover&&request.theory,"ChickenML requires proof request");
            auto plan=producer(snapshot(request.goal));
            if(!plan)return {};
            auto cert=replay(*request.theory,request.goal,*plan,request.policy,request.limits);
            if(!cert)return {};
            return proof::serialize(*cert,request.limits);
        });
}
} // namespace Henpeck::ChickenML

#if defined(__unix__) || defined(__APPLE__)
#include "Host.hpp"
namespace Henpeck::ChickenML {
inline void register_script(sdk::Registry& registry,std::string name,Module module){
    register_plan_producer(registry,std::move(name),[module=std::move(module)](const GoalSnapshot& goal){
        return detail::plan(module,goal);
    });
}
inline void register_filter(sdk::Registry& registry,std::string name,Module module){
    registry.add(std::move(name),HENPECK_PLUGIN_FILTER,[module=std::move(module)](const sdk::Request& request)->std::optional<std::string>{
        proof::require(request.role==sdk::Role::Filter,"ChickenML filter request expected");
        return detail::run(module,"--filter-stdin",request.presentation,std::min<std::size_t>(request.limits.bytes,4000000));
    });
}
} // namespace Henpeck::ChickenML
#endif
