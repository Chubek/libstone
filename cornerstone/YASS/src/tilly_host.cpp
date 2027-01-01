#include <yass/sdk.hpp>
#include <extens1bl.h>
#include <cstdint>
#include <iostream>
#include <iomanip>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
using Registry = std::unique_ptr<ex1_registry, decltype(&ex1_registry_free)>;
using Session = std::unique_ptr<ex1_session, decltype(&ex1_close)>;
using Action = void (yass::Job::*)();

struct Pipeline {
    yass::Job& job;
    unsigned next = 0;
};
struct Phase {
    Pipeline& pipeline;
    unsigned index;
    Action action;
};
void return_integer(ex1_call* call, std::int64_t n) {
    ex1_value v{};
    v.type = EX1_I64;
    v.as.i64 = n;
    if (ex1_return(call, &v) != EX1_OK)
        throw std::runtime_error("Extens1bl rejected native result");
}
void invoke(ex1_call* call, void* context, const ex1_value*, size_t argc) {
    auto& p = *static_cast<Phase*>(context);
    try {
        if (argc || p.index != p.pipeline.next)
            throw std::runtime_error("invalid YASS phase invocation or phase order");
        // The last callback requests publication. Do NOT publish until the
        // entire Tilly evaluation, including its typed result, has succeeded.
        if (p.action) (p.pipeline.job.*p.action)();
        ++p.pipeline.next;
        return_integer(call, 1);
    } catch (const std::exception& e) {
        ex1_fail(call, e.what());
    } catch (...) {
        ex1_fail(call, "unknown native exception");
    }
}
void require_equal(ex1_call* call, void*, const ex1_value* args, size_t argc) {
    try {
        if (argc != 2 || args[0].type != EX1_I64 || args[1].type != EX1_I64)
            throw std::runtime_error("yass.require_equal expects two i64 values");
        if (args[0].as.i64 != args[1].as.i64)
            throw std::runtime_error("YASS pipeline assertion failed: " +
                std::to_string(args[0].as.i64) + " != " + std::to_string(args[1].as.i64));
        return_integer(call, 1);
    } catch (const std::exception& e) {
        ex1_fail(call, e.what());
    } catch (...) {
        ex1_fail(call, "unknown native exception");
    }
}
Registry make_registry() {
    if (!ex1_available(EX1_TILLY))
        throw std::runtime_error("Extens1bl must be built with Tilly enabled");
    Registry registry(ex1_registry_new(), ex1_registry_free);
    if (!registry) throw std::runtime_error("registry allocation failed");
    return registry;
}
void register_function(ex1_registry* registry, const ex1_function& f) {
    const auto status = ex1_register(registry, &f);
    if (status != EX1_OK) {
        const auto* error = ex1_registry_error(registry);
        throw std::runtime_error(std::string("cannot register ") + f.name + ": " +
            (error && *error ? error : ex1_status_name(status)));
    }
}
template<class Consumer>
auto evaluate(ex1_registry* registry, const std::string& code, const char* type, Consumer consume) {
    ex1_session* raw = nullptr;
    auto status = ex1_open(registry, EX1_TILLY, &raw);
    Session session(raw, ex1_close);
    if (status != EX1_OK)
        throw std::runtime_error(std::string("cannot open Tilly: ") + ex1_status_name(status));
    const ex1_tree* value = nullptr;
    status = ex1_eval_tree(session.get(), code.data(), code.size(), type, &value);
    if (status != EX1_OK) {
        const auto* error = ex1_error(session.get());
        throw std::runtime_error(error && *error ? error : ex1_status_name(status));
    }
    if (!value) throw std::runtime_error("Tilly evaluation did not supply a result");
    return consume(value->value);
}
std::int64_t evaluate_integer(ex1_registry* registry,const std::string& code) {
    return evaluate(registry,code,"i64",[](const ex1_value& v){
        if(v.type!=EX1_I64)throw std::runtime_error("expected i64 result");
        return v.as.i64;
    });
}
void generate(const char* input, const char* output, const std::string& path,
              const char* ccamr_profile) {
    yass::Job job("generate", input, output);
    if (ccamr_profile) job.set_ccamr_profile(ccamr_profile);
    Pipeline pipeline{job};
    Phase phases[] = {{pipeline, 0, &yass::Job::parse},
        {pipeline, 1, &yass::Job::synthesize}, {pipeline, 2, &yass::Job::verify},
        {pipeline, 3, nullptr}};
    const char* names[] = {"yass.parse", "yass.synthesize", "yass.verify", "yass.emit"};
    auto registry = make_registry();
    for (unsigned i = 0; i < 4; ++i)
        register_function(registry.get(), {names[i], nullptr, 0, EX1_I64, invoke, &phases[i]});
    static const ex1_type params[] = {EX1_I64, EX1_I64};
    register_function(registry.get(), {"yass.require_equal", params, 2, EX1_I64, require_equal, nullptr});
    const auto result = evaluate_integer(registry.get(), yass::read_text(path, 1024 * 1024));
    if (pipeline.next != 4 || result != 1)
        throw std::runtime_error("Tilly pipeline did not complete successfully (expected four phases and result 1)");
    job.emit();
}
void usage() {
    std::cerr << "usage: yass generate INPUT.yass OUTPUT_DIR [--pipeline PROGRAM.tly] [--ccamr-profile FILE]\n"
                 "       yass kernel PROGRAM.tly [--result i64|f64|string|bool|nil]\n";
}
}
int main(int argc, char** argv) {
    try {
        if ((argc == 3 || (argc == 5 && std::string_view(argv[3]) == "--result")) && std::string_view(argv[1]) == "kernel") {
            // The Tilly SDK handles catalog resolution, KernCC, DynLOAD and
            // typed native dispatch. No direct header invocation/fallback.
            auto registry = make_registry();
            const auto code = yass::read_text(argv[2], 1024 * 1024);
            const char* type=argc==5?argv[4]:"i64";
            const std::string_view kind(type);
            if(kind!="i64"&&kind!="f64"&&kind!="string"&&kind!="bool"&&kind!="nil"){
                usage();return 2;
            }
            evaluate(registry.get(),code,type,[](const ex1_value& v){
                switch(v.type){
                case EX1_I64: std::cout<<v.as.i64;break;
                case EX1_F64: std::cout<<std::setprecision(std::numeric_limits<double>::max_digits10)<<v.as.f64;break;
                case EX1_STRING: std::cout.write(v.as.string.data,v.as.string.size);break;
                case EX1_BOOL: std::cout<<(v.as.boolean?"true":"false");break;
                case EX1_NIL: std::cout<<"nil";break;
                default: throw std::runtime_error("unsupported scalar kernel result");
                }
                std::cout<<'\n';return 0;
            });
            return 0;
        }
        if (argc>=4 && argc<=8 && argc%2==0 && std::string_view(argv[1])=="generate") {
            const char* pipeline = nullptr;
            const char* ccamr_profile = nullptr;
            for (int i=4; i<argc; i+=2) {
                const std::string_view flag(argv[i]);
                if (flag=="--pipeline" && !pipeline) pipeline=argv[i+1];
                else if (flag=="--ccamr-profile" && !ccamr_profile) ccamr_profile=argv[i+1];
                else { usage(); return 2; }
            }
            generate(argv[2], argv[3], pipeline ? pipeline : yass::home() + "/tilly/Pipeline.tly",
                     ccamr_profile);
            return 0;
        }
        usage();
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "YASS: " << e.what() << '\n';
        return 1;
    }
}
