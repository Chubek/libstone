#include <archcompute/dag.hpp>
#ifdef ARCHCOMPUTE_LIBEVT
#include <libevt/evt.h>
#endif
#include <algorithm>
#include <chrono>
#include <cstring>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <thread>
using namespace archcompute;
struct ac_engine {Engine engine;};
struct ac_program {Program program;};
struct ac_plan {Plan plan;};
struct ac_result {Result result;};
struct ac_dag_job {
    DagJobV3 job;
    const std::thread::id owner = std::this_thread::get_id();
};
namespace {
thread_local std::string error;
template<class F> auto guard(F&& f,decltype(f()) fallback) noexcept -> decltype(f()){
    try{error.clear();return f();}
    catch(const std::exception& e){try{error=e.what();}catch(...){}}
    catch(...){try{error="unknown ArchCompute error";}catch(...){}}
    return fallback;
}
void require(bool v,const char* s){if(!v)throw std::invalid_argument(s);}
template<class T> void version(const T* t){require(t&&t->struct_size>=sizeof(T)&&t->abi_version==AC_ABI_VERSION,"incompatible ABI structure");}
Options opts(const ac_options* o){
    Options v;if(!o)return v;version(o);
    require((o->parallel==0||o->parallel==1)&&(o->use_profiles==0||o->use_profiles==1)&&(o->integer_proofs==0||o->integer_proofs==1)&&(o->synth_selection==0||o->synth_selection==1),"invalid option booleans");
    v.tile_words=o->tile_words;v.max_live_bytes=o->max_live_bytes;v.parallel=o->parallel;v.use_profiles=o->use_profiles;v.integer_proofs=o->integer_proofs;v.synth_selection=o->synth_selection;if(o->only_resource)v.only_resource=o->only_resource;
    if(o->choose){
        auto fn=o->choose;auto user=o->choose_user;
        v.choose=[fn,user](std::size_t node,std::size_t offset,Type type,Op op,std::span<const PlacementCandidate> candidates){
            std::vector<ac_placement_candidate> raw;for(auto& c:candidates)raw.push_back({c.resource.c_str(),c.count,c.score});
            int i=fn(user,node,offset,type,op,raw.data(),raw.size());
            if(i<0)throw std::runtime_error("placement hook rejected candidates");
            return static_cast<std::size_t>(i);
        };
    }return v;
}
Resource from_c(const ac_resource* r){
    version(r);require(r->id&&r->domain&&r->label,"missing resource strings");
    Resource v{r->id,r->domain,r->label,r->kind,r->access,r->type_mask,r->op_mask,r->memory_bytes,r->max_words,r->latency_ns,r->ns_per_word,r->transfer_ns_per_word};
    validate_resource(v);return v;
}
ac_resource to_c(const Resource& r){
    return {sizeof(ac_resource),AC_ABI_VERSION,r.id.c_str(),r.domain.c_str(),r.label.c_str(),r.kind,r.access,r.type_mask,r.op_mask,r.memory_bytes,r.max_words,r.latency_ns,r.ns_per_word,r.transfer_ns_per_word};
}
struct Owner{
    void* user{};ac_execute_fn execute{};ac_release_fn release{};bool owned{};
    ~Owner(){if(owned&&release)release(user);}
};
auto output_at(const ac_result* r,size_t i){
    require(r&&i<r->result.outputs.size(),"result index");return std::next(r->result.outputs.begin(),static_cast<std::ptrdiff_t>(i));
}
Bindings copy_bindings(const Program& program, const ac_binding* input, size_t count) {
    Bindings bindings;
    for (size_t i = 0; i < count; ++i) {
        const auto& binding = input[i];
        require(binding.name && binding.words && binding.count, "invalid binding");
        const auto node = std::find_if(program.nodes.begin(), program.nodes.end(), [&](const auto& candidate) {
            return candidate.op == AC_INPUT && candidate.name == binding.name;
        });
        require(node != program.nodes.end() && node->count == binding.count &&
                !bindings.count(binding.name), "binding name/extent mismatch");
        bindings.emplace(binding.name, Words(binding.words, binding.words + binding.count));
    }
    return bindings;
}
void require_dag_job_owner(const ac_dag_job* job) {
    require(job, "null DAG job");
    require(job->owner == std::this_thread::get_id(), "DAG job owner thread required");
}
bool dag_job_ready(const ac_dag_job* job) {
    require_dag_job_owner(job);
    require(job->job.completion.valid(), "DAG job result already consumed");
    return job->job.completion.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}
#ifdef ARCHCOMPUTE_LIBEVT
void check_dag_evt(int status) {
    if (status != EVT_OK) throw std::runtime_error(std::string("LibEvt: ") + evt_strerror(status));
}
#endif
}
extern "C" {
uint32_t ac_abi_version(void){return AC_ABI_VERSION;}
const char* ac_last_error(void){return error.c_str();}
void ac_options_init(ac_options* p){if(p){Options o;*p={sizeof(ac_options),AC_ABI_VERSION,o.tile_words,o.max_live_bytes,o.parallel,o.use_profiles,o.integer_proofs,o.synth_selection,nullptr,nullptr,nullptr};}}
ac_engine* ac_engine_create(void){return guard([](){return new ac_engine;},static_cast<ac_engine*>(nullptr));}
void ac_engine_free(ac_engine* e){delete e;}
int ac_engine_add_cpu(ac_engine* e,int simd){return guard([&](){require(e&&(simd==0||simd==1),"invalid CPU provider");e->engine.add(simd?simd_cpu():scalar_cpu());return 0;},-1);}
int ac_engine_add_parallel_cpu(ac_engine* e,unsigned threads){return guard([&](){require(e,"null engine");e->engine.add(parallel_cpu(threads));return 0;},-1);}
int ac_engine_register(ac_engine* e,const ac_provider* p){
    return guard([&](){require(e,"null engine");version(p);require(p->execute,"missing provider callback");
        auto r=from_c(&p->resource);auto owner=std::make_shared<Owner>();
        owner->user=p->user;owner->execute=p->execute;owner->release=p->release;
        e->engine.add({std::move(r),[owner](Type t,Op op,std::span<const Word> a,std::span<const Word> b,std::span<Word> out){
            char msg[512]{};auto status=owner->execute(owner->user,t,op,a.size(),a.data(),b.empty()?nullptr:b.data(),out.data(),msg,sizeof(msg));msg[sizeof(msg)-1]=0;
            if(status)throw std::runtime_error(std::string("provider failed: ")+msg);
        }});owner->owned=true;return 0;},-1);
}
int ac_engine_discover_opencl(ac_engine* e,size_t* added){return guard([&](){require(e&&added,"null discovery argument");*added=0;require(opencl_available(),"OpenCL support not built");auto p=opencl_devices();auto n=p.size();e->engine.add_many(std::move(p));*added=n;return 0;},-1);}
int ac_opencl_available(void){return opencl_available();}
int ac_engine_discover_vulkan(ac_engine* e,size_t* added){return guard([&](){require(e&&added,"null discovery argument");*added=0;require(vulkan_available(),"Vulkan support not built");auto p=vulkan_devices();auto n=p.size();e->engine.add_many(std::move(p));*added=n;return 0;},-1);}
int ac_vulkan_available(void){return vulkan_available();}
int ac_engine_discover_cuda(ac_engine* e,size_t* added){return guard([&](){require(e&&added,"null discovery argument");*added=0;require(cuda_available(),"CUDA support not built");auto p=cuda_devices();auto n=p.size();e->engine.add_many(std::move(p));*added=n;return 0;},-1);}
int ac_cuda_available(void){return cuda_available();}
int ac_ipc_available(void){return ipc_available();}
int ac_engine_add_virtual(ac_engine* e,const ac_resource* r){return guard([&](){require(e,"null engine");e->engine.add(virtual_device(from_c(r)));return 0;},-1);}
int ac_engine_add_kernel_device(ac_engine* e,const ac_resource* r,const char* path){return guard([&](){require(e&&path,"null device argument");e->engine.add(kernel_device(from_c(r),path));return 0;},-1);}
int ac_engine_add_ipc(ac_engine* e,const ac_resource* r,int rd,int wr,int timeout){return guard([&](){require(e,"null engine");e->engine.add(ipc_provider(from_c(r),rd,wr,timeout));return 0;},-1);}
int ac_ipc_serve_cpu(int rd,int wr,int simd,size_t max_requests,int timeout){return guard([&](){require(simd==0||simd==1,"invalid CPU mode");ipc_serve(rd,wr,simd?simd_cpu():scalar_cpu(),max_requests,timeout);return 0;},-1);}
size_t ac_engine_resource_count(const ac_engine* e){return guard([&](){require(e,"null engine");return e->engine.resource_count();},size_t{0});}
int ac_engine_resource(const ac_engine* e,size_t i,ac_resource* out){return guard([&](){require(e&&out,"null resource argument");*out=to_c(e->engine.resource(i));return 0;},-1);}
ac_program* ac_program_parse(const char* s,size_t n){return guard([&](){require(s,"null source");return new ac_program{parse_program({s,n})};},static_cast<ac_program*>(nullptr));}
void ac_program_free(ac_program* p){delete p;}
ac_plan* ac_engine_plan(ac_engine* e,const ac_program* p,const ac_options* o){return guard([&](){require(e&&p,"null plan argument");return new ac_plan{e->engine.plan(p->program,opts(o))};},static_cast<ac_plan*>(nullptr));}
void ac_plan_free(ac_plan* p){delete p;}
size_t ac_plan_tile_count(const ac_plan* p){return guard([&](){require(p,"null plan");return p->plan.tiles.size();},size_t{0});}
int ac_plan_tile(const ac_plan* p,size_t i,ac_tile* out){return guard([&](){require(p&&out,"null tile argument");auto& t=p->plan.tiles.at(i);*out={t.node,t.offset,t.count,t.resource.c_str(),t.estimated_ns};return 0;},-1);}
const char* ac_plan_tile_proof(const ac_plan* p,size_t i){return guard([&](){require(p,"null plan");return p->plan.tiles.at(i).proof.c_str();},static_cast<const char*>(nullptr));}
const char* ac_plan_selection_proof(const ac_plan* p,size_t i){return guard([&](){require(p,"null plan");return p->plan.tiles.at(i).selection_proof.c_str();},static_cast<const char*>(nullptr));}
size_t ac_plan_score_count(const ac_plan* p,size_t i){return guard([&](){require(p,"null plan");return p->plan.tiles.at(i).candidate_scores.size();},size_t{0});}
int ac_plan_score(const ac_plan* p,size_t i,size_t j,const char** resource,uint64_t* score){return guard([&](){require(p&&resource&&score,"null score argument");auto& v=p->plan.tiles.at(i).candidate_scores.at(j);*resource=v.first.c_str();*score=v.second;return 0;},-1);}
int ac_engine_verify_plan(ac_engine* e,const ac_program* p,const ac_plan* plan,const ac_options* o){return guard([&](){require(e&&p&&plan,"null verify argument");e->engine.verify(p->program,plan->plan,opts(o));return 0;},-1);}
ac_result* ac_engine_run(ac_engine* e,const ac_program* p,const ac_plan* plan,const ac_binding* b,size_t n,const ac_options* o){
    return guard([&](){
        require(e&&p&&plan&&(!n||b)&&n<=4096,"invalid execution arguments");auto options=opts(o);e->engine.verify(p->program,plan->plan,options);
        return new ac_result{e->engine.run(p->program,plan->plan,copy_bindings(p->program,b,n),options)};
    },static_cast<ac_result*>(nullptr));
}
void ac_result_free(ac_result* r){delete r;}
size_t ac_result_count(const ac_result* r){return guard([&](){require(r,"null result");return r->result.outputs.size();},size_t{0});}
const char* ac_result_name(const ac_result* r,size_t i){return guard([&](){return output_at(r,i)->first.c_str();},static_cast<const char*>(nullptr));}
const uint32_t* ac_result_words(const ac_result* r,size_t i,size_t* n,ac_type* t){return guard([&](){require(n&&t,"null result metadata");auto& v=output_at(r,i)->second;*n=v.words.size();*t=v.type;return v.words.data();},static_cast<const uint32_t*>(nullptr));}
size_t ac_result_sample_count(const ac_result* r){return guard([&](){require(r,"null result");return r->result.samples.size();},size_t{0});}
int ac_result_sample(const ac_result* r,size_t i,ac_sample* out){return guard([&](){require(r&&out,"null sample argument");auto& s=r->result.samples.at(i);*out={s.node,s.offset,s.count,s.resource.c_str(),s.elapsed_ns};return 0;},-1);}
int ac_engine_save_profiles(ac_engine* e,const char* d){return guard([&](){require(e&&d,"null profile argument");e->engine.save_profiles(d);return 0;},-1);}
int ac_engine_load_profiles(ac_engine* e,const char* d){return guard([&](){require(e&&d,"null profile argument");e->engine.load_profiles(d);return 0;},-1);}

int ac_dag_available(void) { return dag_available_v3(); }
#ifdef ARCHCOMPUTE_LIBEVT
ac_dag_loop* ac_dag_loop_create(unsigned workers, size_t max_pending) {
    return guard([&]() -> ac_dag_loop* {
        auto options = evt_default_options(EVT_NATIVE);
        if (workers) options.worker_count = workers;
        if (max_pending) options.max_pending = max_pending;
        ac_dag_loop* loop{};
        check_dag_evt(evt_loop_new_ex(&options, &loop));
        return loop;
    }, static_cast<ac_dag_loop*>(nullptr));
}
int ac_dag_loop_pump(ac_dag_loop* loop, int wait) {
    return guard([&] {
        require(wait == 0 || wait == 1, "invalid DAG pump mode");
        check_dag_evt(evt_run(loop, wait ? EVT_RUN_ONCE : EVT_RUN_NOWAIT));
        return 0;
    }, -1);
}
int ac_dag_loop_free(ac_dag_loop* loop) {
    return guard([&] {
        if (!loop) return 0;
        evt_stats pending{};
        check_dag_evt(evt_get_stats(loop, &pending));
        require(!pending.timers_and_posts && !pending.work, "DAG loop has pending work; pump it before freeing");
        check_dag_evt(evt_loop_free(loop));
        return 0;
    }, -1);
}
ac_dag_job* ac_engine_submit_dag(ac_engine* engine, ac_dag_loop* loop, const ac_program* program,
    const ac_plan* plan, const ac_binding* input, size_t count, const ac_options* options) {
    return guard([&]() -> ac_dag_job* {
        require(engine && loop && program && plan && (!count || input) && count <= 4096,
                "invalid DAG submission arguments");
        evt_stats stats{};
        check_dag_evt(evt_get_stats(loop, &stats)); // Reject submission off the loop's owner thread.
        const auto execution = opts(options);
        engine->engine.verify(program->program, plan->plan, execution);
        return new ac_dag_job{engine->engine.submit_dag_v3(loop, program->program, plan->plan,
            copy_bindings(program->program, input, count), execution)};
    }, static_cast<ac_dag_job*>(nullptr));
}
#else
ac_dag_loop* ac_dag_loop_create(unsigned, size_t) {
    return guard([]() -> ac_dag_loop* { throw std::runtime_error("LibEvt DAG support not built"); },
                 static_cast<ac_dag_loop*>(nullptr));
}
int ac_dag_loop_pump(ac_dag_loop*, int) {
    return guard([]() -> int { throw std::runtime_error("LibEvt DAG support not built"); }, -1);
}
int ac_dag_loop_free(ac_dag_loop* loop) {
    return guard([&] {
        require(!loop, "LibEvt DAG support not built");
        return 0;
    }, -1);
}
ac_dag_job* ac_engine_submit_dag(ac_engine*, ac_dag_loop*, const ac_program*,
    const ac_plan*, const ac_binding*, size_t, const ac_options*) {
    return guard([]() -> ac_dag_job* { throw std::runtime_error("LibEvt DAG support not built"); },
                 static_cast<ac_dag_job*>(nullptr));
}
#endif
int ac_dag_job_cancel(ac_dag_job* job) {
    return guard([&] {
        require(job, "null DAG job");
        job->job.cancel();
        return 0;
    }, -1);
}
int ac_dag_job_poll(const ac_dag_job* job) {
    return guard([&]() -> int { return dag_job_ready(job) ? AC_DAG_READY : AC_DAG_PENDING; }, -1);
}
int ac_dag_job_take_result(ac_dag_job* job, ac_result** out) {
    return guard([&]() -> int {
        require(out, "null DAG result output");
        *out = nullptr;
        if (!dag_job_ready(job)) return AC_DAG_PENDING;
        try {
            auto result = std::make_unique<ac_result>();
            result->result = job->job.completion.get();
            *out = result.release();
            return AC_DAG_READY;
        } catch (const DagCancelledV3&) {
            return AC_DAG_CANCELLED;
        }
    }, -1);
}
int ac_dag_job_free(ac_dag_job* job) {
    return guard([&] {
        if (!job) return 0;
        require_dag_job_owner(job);
        job->job.cancel();
        delete job;
        return 0;
    }, -1);
}

const ac_api* ac_get_api(uint32_t version){static const ac_api api{
    sizeof(ac_api),AC_ABI_VERSION,ac_engine_create,ac_engine_free,ac_engine_register,
    ac_program_parse,ac_program_free,ac_engine_plan,ac_plan_free,ac_engine_run,
    ac_result_free,ac_last_error,ac_options_init,ac_engine_add_cpu,
    ac_engine_add_parallel_cpu,ac_engine_discover_opencl,ac_opencl_available,
    ac_ipc_available,ac_engine_add_virtual,ac_engine_add_kernel_device,
    ac_engine_add_ipc,ac_ipc_serve_cpu,ac_engine_resource_count,ac_engine_resource,
    ac_plan_tile_count,ac_plan_tile,ac_plan_tile_proof,ac_plan_selection_proof,
    ac_plan_score_count,ac_plan_score,ac_engine_verify_plan,ac_result_count,
    ac_result_name,ac_result_words,ac_result_sample_count,ac_result_sample,
    ac_engine_save_profiles,ac_engine_load_profiles,ac_engine_discover_vulkan,
    ac_vulkan_available,ac_dag_available,ac_dag_loop_create,ac_dag_loop_pump,ac_dag_loop_free,
    ac_engine_submit_dag,ac_dag_job_cancel,ac_dag_job_poll,ac_dag_job_take_result,ac_dag_job_free,
    ac_engine_discover_cuda,ac_cuda_available};
    return version==AC_ABI_VERSION?&api:nullptr;}
}
