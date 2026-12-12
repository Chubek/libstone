#include "kernels.hpp"
#include "ccamr/state.hpp"
#include "cephyr/CephyrRuntime.h"
#include <array>
#include <cstdlib>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace {
using ccamr::Value;
using Args = std::span<const Value>;
bool letter(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}
bool identifier(std::string_view s) {
    if (s.empty() || !letter(s.front())) return false;
    for (char c : s) if (!letter(c) && !(c >= '0' && c <= '9')) return false;
    return true;
}
std::string_view string_arg(Args a, std::size_t index) {
    if (index >= a.size() || !a[index].as_string())
        throw std::runtime_error("expected kernel string argument");
    return *a[index].as_string();
}


[[noreturn]] void failure(cephyr_runtime *rt) {
    std::string message = cephyr_rt_error(rt);
    for (auto [from, to] : {std::pair{"CEPHYR_KERNEL_", "TILLY_KERNEL_"},
                            std::pair{"signed integer range", "Tilly integer range"}}) {
        auto pos = message.find(from);
        if (pos != std::string::npos) message.replace(pos, std::string_view(from).size(), to);
    }
    throw std::runtime_error(message);
}
}

namespace tilly_kernels {
struct Session::Impl {
    inline static thread_local Impl *active = nullptr;
    Impl *previous = nullptr;
    std::unique_ptr<cephyr_runtime, decltype(&cephyr_rt_close)> rt{nullptr, cephyr_rt_close};
    std::unordered_map<std::string, const cephyr_module *> aliases;

    static Value load(ccamr::State &, Args args, ccamr::Span) {
        if (!active) throw std::runtime_error("no active kernel session");
        std::string alias(string_arg(args, 0)), name(string_arg(args, 1));
        if (!identifier(alias) || active->aliases.contains(alias) || active->aliases.size() >= 64)
            throw std::runtime_error("invalid, duplicate, or excessive kernel imports");
        if (name.find(char(0)) != std::string::npos) throw std::runtime_error("invalid kernel path");
        if (!name.starts_with("kernels.millstone.") && !active->trusted)
            throw std::runtime_error("native kernel imports require TILLY_ALLOW_NATIVE_KERNELS=1 (trusted C code only)");
        const cephyr_module *module{};
        if (cephyr_rt_import(active->rt.get(), name.c_str(), &module)) failure(active->rt.get());
        active->aliases.emplace(alias, module);
        std::string list;
        for (size_t i = 0; i < cephyr_rt_count(module); ++i) {
            auto op = cephyr_rt_operation(module, i);
            list += std::string(op->name) + ":" + std::to_string(op->argc) + ",";
        }
        return Value(list);
    }
    bool trusted = false;
    static Value call(ccamr::State &, Args args, ccamr::Span) {
        if (!active) throw std::runtime_error("no active kernel session");
        auto module = active->aliases.at(std::string(string_arg(args, 0)));
        auto name = string_arg(args, 1);
        for (size_t i = 0; i < cephyr_rt_count(module); ++i) {
            auto op = cephyr_rt_operation(module, i);
            if (name != op->name) continue;
            if (args.size() != op->argc + 2) throw std::runtime_error("kernel argument count mismatch");
            std::array<cephyr_value, 8> values{};
            for (size_t j = 0; j < op->argc; ++j) {
                if (!args[j+2].is_integer()) throw std::runtime_error("expected integer kernel argument");
                values[j] = {op->args[j], std::get<std::int64_t>(args[j+2].storage())};
            }
            cephyr_value result{};
            if (cephyr_rt_call(active->rt.get(), module, i, values.data(), op->argc, &result))
                failure(active->rt.get());
            return result.kind == CEPHYR_VOID ? Value() : Value(result.value);
        }
        throw std::runtime_error("kernel function is not exported");
    }
};
Session::Session(ccamr::State &state, bool check_only)
    : impl_(std::make_unique<Impl>()) {
    const char *allow = std::getenv("TILLY_ALLOW_NATIVE_KERNELS");
    impl_->trusted = allow && std::string_view(allow) == "1";
    impl_->rt.reset(cephyr_rt_open((check_only ? CEPHYR_RT_CHECK : 0) |
                                   (impl_->trusted ? CEPHYR_RT_NATIVE : 0)));
    if (!impl_->rt) throw std::bad_alloc();
    if (cephyr_rt_configure(impl_->rt.get(), std::getenv("TILLY_KERNEL_PATH"),
                            std::getenv("TILLY_CEPHYR"), std::getenv("TILLY_KERNEL_CC"),
                            std::getenv("TILLY_KERNEL_TIMEOUT"))) failure(impl_->rt.get());
    if (!state.register_function("tilly_kernel_import", Impl::load))
        throw std::runtime_error("cannot register kernel callback tilly_kernel_import");
    if (!state.register_function("tilly_kernel_call", Impl::call)) {
        state.libraries().remove("tilly_kernel_import");
        throw std::runtime_error("cannot register kernel callback tilly_kernel_call");
    }
    impl_->previous = std::exchange(Impl::active, impl_.get());
}
Session::~Session() { Impl::active = impl_->previous; }
}
