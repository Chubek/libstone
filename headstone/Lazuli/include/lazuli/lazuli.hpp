#ifndef LAZULI_HPP_INCLUDED
#define LAZULI_HPP_INCLUDED
// The VM-only consumer surface. All definitions are inline/header-only.
// REPLGen and the optional MLVM provider are separate consumer headers.
#include "generated.hpp"
#include "ast.hpp"
#include "frontend.hpp"
#include "value.hpp"
#include "runtime.hpp"
#include "core.hpp"
#include "stdlib.hpp"
#include "stdlib_services.hpp"
#include "stdlib_extra.hpp"
#include "numeric.hpp"
#include "host_io.hpp"
#include "bytecode.hpp"
#include "vm.hpp"
#include <new>
namespace lazuli {
inline Registry make_registry() {
    Registry registry;
    install_core(registry);
    install_stdlib(registry);
    install_services(registry);
    install_extra_stdlib(registry);
    install_numeric(registry);
    install_host_io(registry);
    return registry;
}
inline std::unique_ptr<Interpreter> make_interpreter(Options options={}) {
    return std::make_unique<Interpreter>(make_registry(),std::move(options));
}
enum class EvalStatus { Ok, SyntaxError, Incomplete, RuntimeError, OutOfMemory, HostError };
struct EvalResult {
    EvalStatus status{EvalStatus::Ok};
    Value value;
    Span span{};
    std::string exception_class, message;
    bool ok()const noexcept{return status==EvalStatus::Ok;}
};
class Session {
    std::unique_ptr<Interpreter> engine_;
public:
    explicit Session(Options options={}):engine_(make_interpreter(std::move(options))){}
    Interpreter& engine() noexcept{return *engine_;}
    const Interpreter& engine()const noexcept{return *engine_;}
    EvalResult eval(std::string_view text) {
        try{return {EvalStatus::Ok,engine_->eval(text),{}, {}, {}};}
        catch(const ParseError& e){return {e.incomplete?EvalStatus::Incomplete:EvalStatus::SyntaxError,{},e.span,"SyntaxError",e.what()};}
        catch(const BytecodeError& e){return {EvalStatus::SyntaxError,{},e.span,"SyntaxError",e.what()};}
        catch(const Error& e){return {EvalStatus::RuntimeError,{}, {},e.ruby_class,e.what()};}
        catch(const std::bad_alloc&){return {EvalStatus::OutOfMemory,{},{},"NoMemoryError","allocation failed"};}
        catch(const std::exception& e){return {EvalStatus::HostError,{},{},"RuntimeError",e.what()};}
    }
};
}
#endif
