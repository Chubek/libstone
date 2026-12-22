#include <postscript/interpreter.hpp>
#include <postscript/session.hpp>
#include <ccamr/bytecode.hpp>
#include "operator_internal.hpp"
#include "session_internal.hpp"
#include <utility>

namespace quoinstone::postscript {
namespace {
#include "modules.inc"

struct BundledOperators {
    OperatorCatalog catalog;
    std::string registration;
};

const BundledOperators& bundled_operators() {
    static const auto builtins = [] {
        std::vector<OperatorInfo> entries;
        std::string registration;
        for (const auto* source : modules) {
            auto info = detail::parse_operator(source);
            detail::append_operator_registration(registration, info.name, source);
            entries.push_back(std::move(info));
        }
        return BundledOperators{detail::make_operator_catalog(std::move(entries)),
                                std::move(registration)};
    }();
    return builtins;
}

std::string bootstrap(const OperatorRegistry* operators) {
    std::string code = "local new = (function()\n";
    code += runtime;
    code += "\nend)()\nlocal scan = (function()\n";
    code += scanner;
    code += "\nend)()\nlocal install_execution = (function()\n";
    code += execution;
    code += "\nend)()\nlocal numeric_service = (function()\n";
    code += numeric;
    code += "\nend)()\nlocal install_graphics = (function()\n";
    code += graphics;
    code += "\nend)()\nlocal new_font_resources = (function()\n";
    code += font_resources;
    code += "\nend)()\nlocal install_composite_fonts = (function()\n";
    code += composite_fonts;
    code += "\nend)()\nlocal install_streams = (function()\n";
    code += streams;
    code += "\nend)()\nlocal install_save_restore = (function()\n";
    code += save_restore;
    code += "\nend)()\nlocal encode_page = (function()\n";
    code += output;
    code += "\nend)()\nlocal make_session = (function()\n";
    code += session_driver;
    code += "\nend)()\nlocal vm = new(ps_limit)\n";
    code += "vm.font_resources = new_font_resources(vm, ps_resource_catalog, ps_type1_font)\n";
    code += "install_composite_fonts(vm)\n";
    code += "install_graphics(vm)\n";
    code += "install_execution(vm, scan, ps_execution_step_limit)\n";
    code += "numeric_service.install(vm, scan)\n";
    code += "install_streams(vm, ps_flate_open, ps_flate_process)\n";
    code += "install_save_restore(vm)\n";
    code += "vm.output_metadata = vm.dictionary_new(0)\n";
    const auto& builtins = bundled_operators();
    code += builtins.registration;
    if (operators)
        detail::append_operator_registrations(code, *operators, builtins.catalog);
    code += R"PS(
vm.systemdict.writable = true
assert(vm.dictionary_put(vm.systemdict, "true", true))
assert(vm.dictionary_put(vm.systemdict, "false", false))
assert(vm.dictionary_put(vm.systemdict, "null", vm.null))
assert(vm.dictionary_put(vm.systemdict, "systemdict", vm.systemdict))
vm.systemdict.writable = false
assert(vm.dictionary_put(vm.userdict, "userdict", vm.userdict))
return make_session(vm, encode_page, ps_emit_page, ps_emit_stdout)
)PS";
    return code;
}
} // namespace

namespace detail {

ccamr::Program make_session_program(const OperatorRegistry* operators) {
    // The parser counts locals across all closures in the trusted bundle,
    // including the independently validated operator modules.
    ccamr::Limits limits;
    limits.locals = 8192;
    return ccamr::compile(bootstrap(operators), limits);
}

const ccamr::Program& builtin_session_program() {
    static const auto program = make_session_program(nullptr);
    return program;
}

} // namespace detail

const OperatorCatalog& builtin_operator_catalog() {
    return bundled_operators().catalog;
}

std::vector<std::string> builtin_operator_names() {
    std::vector<std::string> names;
    const auto& entries = builtin_operator_catalog().entries();
    names.reserve(entries.size());
    for (const auto& entry : entries)
        names.push_back(entry.name);
    return names;
}

Result evaluate(std::string_view source, std::size_t stack_limit) {
    return Session({stack_limit, nullptr, nullptr}).evaluate(source);
}
} // namespace quoinstone::postscript
