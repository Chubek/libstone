#include "internal.hpp"
#include "ccamr_values.hpp"
#include <tilly/TillyEmbed.hpp>
#include <exception>
namespace ex1 { namespace {
// Lua tables cannot hold nil members. Reject rather than silently deleting
// them on the Tilly boundary; nil scalar arguments/results remain supported.
void require_representable(const Value& v) {
    for (const auto& item : v.items) {
        if (item.type == EX1_NIL) fail(EX1_TYPE, "nil collection member is not representable in Tilly");
        require_representable(item);
    }
}
class Host final : public tilly::EmbeddedHost {
    const Registry& registry_;
    const Schema* schema_;
public:
    Value value;
    bool finished = false;
    std::exception_ptr error;
    Host(const Registry& r, const Schema* schema) : registry_(r), schema_(schema) {}
    ccamr::Value invoke(ccamr::State& state, std::string_view op,
                        std::span<const ccamr::Value> args) override {
        if (op == "list") {
            if (!args.empty()) fail(EX1_TYPE,"catalogue takes no arguments");
            return ccamr_values::encode(state,catalogue(registry_));
        }
        if (args.empty() || !args.front().as_string()) fail(EX1_TYPE,"expected extension name");
        auto& name = *args.front().as_string();
        if (op == "signature") {
            if (args.size() != 1) fail(EX1_TYPE,"signature takes one name");
            return ccamr_values::encode(state,signature(registry_,name));
        }
        if (op != "call") fail(EX1_INVALID,"unknown Tilly host operation");
        auto& fn = lookup(registry_,name,args.size()-1);
        std::vector<Value> decoded; Budget budget;
        for (size_t i=1;i<args.size();++i)
            decoded.push_back(ccamr_values::decode(args[i],&fn.params[i-1],budget));
        auto result = ex1::invoke(fn,EX1_TILLY,decoded);
        require_representable(result);
        return ccamr_values::encode(state,result);
    }
    void result(ccamr::State&, const ccamr::Value& v) override {
        if (finished) fail(EX1_SCRIPT,"multiple Tilly results");
        finished = true;
        try { Budget budget; value = ccamr_values::decode(v,schema_,budget); }
        catch (...) { error = std::current_exception(); }
    }
};
class Tilly final : public Backend {
    const Registry& registry_;
public:
    explicit Tilly(const Registry& r) : registry_(r) {}
    Value eval(std::string_view source,const Schema* schema) override {
        Host host(registry_,schema);
        std::string diagnostic;
        auto status = tilly::run_embedded(source,host,diagnostic);
        if (status != TILLY_OK) fail(status==TILLY_LIMIT?EX1_LIMIT:status==TILLY_OUT_OF_MEMORY?EX1_MEMORY:EX1_SCRIPT,diagnostic);
        if (!host.finished) fail(EX1_SCRIPT,"Tilly did not return an embedded value");
        if (host.error) std::rethrow_exception(host.error);
        return std::move(host.value);
    }
};
}
std::unique_ptr<Backend> make_tilly(const Registry& r) { return std::make_unique<Tilly>(r); }
}
