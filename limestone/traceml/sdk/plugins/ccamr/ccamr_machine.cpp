#include <traceml/sdk.h>

#include "frontend.hpp"

#include <charconv>
#include <sstream>
#include <string_view>

namespace {
namespace front = limestone::traceml::ccamr_frontend;
namespace cesk = limestone::traceml::cesk_theta;
using Sv = std::string_view;

struct Request {
    std::string entry;
    front::Bindings greens, blues, reds;
    cesk::ExecutionOptions options;
    Sv source;
};

template<class T>
T number(Sv s) {
    T value{};
    const auto r = std::from_chars(s.data(), s.data() + s.size(), value);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size())
        throw std::invalid_argument("invalid numeric binding or option");
    return value;
}

Request parse(Sv input) {
    constexpr Sv header = "ccamr-machine 1\n";
    constexpr Sv separator = "\n\n";
    if (!input.starts_with(header)) throw std::invalid_argument("expected ccamr-machine 1 header");
    input.remove_prefix(header.size());
    const auto boundary = input.find(separator);
    if (boundary == Sv::npos) throw std::invalid_argument("missing blank line before CCAMR source");
    Request r;
    r.source = input.substr(boundary + separator.size());
    std::istringstream headers{std::string(input.substr(0, boundary))};
    bool hot_given = false;
    for (std::string line; std::getline(headers, line);) {
        std::istringstream words(line);
        std::string kind, name, value, extra;
        if (!(words >> kind >> name)) throw std::invalid_argument("expected directive and argument");
        if (kind == "entry") {
            if (!r.entry.empty() || (words >> extra)) throw std::invalid_argument("duplicate or malformed entry");
            r.entry = std::move(name);
        } else if (kind == "hot") {
            if (hot_given || (words >> extra)) throw std::invalid_argument("duplicate or malformed hot directive");
            r.options.hot_threshold = number<size_t>(name);
            hot_given = true;
        } else {
            auto* dest = kind == "green" ? &r.greens : kind == "blue" ? &r.blues : kind == "red" ? &r.reds : nullptr;
            if (!dest || !(words >> value) || (words >> extra)) throw std::invalid_argument("malformed staged binding");
            if (!dest->emplace(name, number<cesk::Cell>(value)).second) throw std::invalid_argument("duplicate staged binding");
        }
    }
    if (r.entry.empty()) throw std::invalid_argument("missing entry name");
    return r;
}

int32_t write(const traceml_sdk_sink_v1* sink, Sv s) {
    if (!sink || !sink->write) return TRACEML_SDK_FAILED;
    return sink->write(sink->ctx, reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

int32_t status(limestone::Error::Code code) {
    using Code = limestone::Error::Code;
    switch (code) {
        case Code::Parse: case Code::InvalidArgument: case Code::Conflict: case Code::NotFound:
            return TRACEML_SDK_INVALID_INPUT;
        case Code::Unsupported: return TRACEML_SDK_UNSUPPORTED;
        case Code::Timeout: case Code::Interrupted: case Code::ResourceLimit: return TRACEML_SDK_LIMIT;
        default: return TRACEML_SDK_FAILED;
    }
}

template<bool Execute>
int32_t run(const uint8_t* input, size_t size,
            const traceml_sdk_sink_v1* out, const traceml_sdk_sink_v1* diag) {
    try {
        if (size > 1024*1024) return TRACEML_SDK_LIMIT;
        if (size != 0 && !input) return TRACEML_SDK_INVALID_INPUT;
        auto r = parse(size ? Sv(reinterpret_cast<const char*>(input), size) : Sv{});
        auto bindings = r.greens;
        for (const auto& [name, value] : r.blues)
            if (!bindings.emplace(name, value).second) throw std::invalid_argument("conflicting green/blue bindings: " + name);
        auto compiled = front::lower(r.source, r.entry, bindings);
        if (!compiled) {
            (void)write(diag, compiled.error().message);
            return status(compiled.error().code);
        }
        const auto& module = compiled.value();
        for (const auto& p : module.parameters) {
            if ((p.role == front::Role::Green && !r.greens.contains(p.name)) ||
                (p.role == front::Role::Blue && !r.blues.contains(p.name)) ||
                (p.role != front::Role::Red && r.reds.contains(p.name)))
                throw std::invalid_argument("supplied binding does not match declared stage: " + p.name);
        }
        if constexpr (Execute) {
            const auto result = front::execute(module, r.reds, r.options);
            if (!result) {
                (void)write(diag, result.error().message);
                return status(result.error().code);
            }
            const auto& x = result.value();
            if (x.suspended || x.state.stack.size() != 1) return TRACEML_SDK_FAILED;
            std::string output =
                "result=" + (module.returns_boolean ? std::string(x.state.stack.back() ? "true" : "false")
                                                    : std::to_string(x.state.stack.back()))
                + "\niterations=" + std::to_string(x.completed_trace_iterations)
                + "\nside_exits=" + std::to_string(x.side_exits.size()) + "\n";
            return write(out, output);
        } else {
            if (!r.reds.empty()) throw std::invalid_argument("listing does not use red inputs");
            return write(out, front::print(module));
        }
    } catch (const std::invalid_argument& e) {
        (void)write(diag, e.what());
        return TRACEML_SDK_INVALID_INPUT;
    } catch (...) {
        (void)write(diag, "CCAMR machine adapter failed");
        return TRACEML_SDK_FAILED;
    }
}

constexpr const char* request_format = "traceml.ccamr.machine-request.v1";
constexpr traceml_sdk_capability_v1 capabilities[]{
    {sizeof(traceml_sdk_capability_v1), TRACEML_SDK_FRONTEND, "ccamr.lower", request_format,
     "text.cesk-theta.listing.v1", run<false>},
    {sizeof(traceml_sdk_capability_v1), TRACEML_SDK_MACHINE, "ccamr.run", request_format,
     "text.ccamr.machine-result.v1", run<true>}
};
constexpr traceml_sdk_plugin_v1 plugin{
    TRACEML_SDK_ABI_V1, sizeof(traceml_sdk_plugin_v1), "ccamr-machine", std::size(capabilities), capabilities
};
} // namespace

extern "C" TRACEML_SDK_EXPORT const traceml_sdk_plugin_v1* traceml_sdk_query_v1(void) { return &plugin; }
