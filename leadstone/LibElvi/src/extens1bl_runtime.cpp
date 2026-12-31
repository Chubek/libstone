#include "domhttp/extens1bl_runtime.h"
#include "header_name.h"

#include <extens1bl.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <iterator>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace domhttp {
namespace {

constexpr std::size_t max_calls = 128;
constexpr std::size_t max_string_bytes = 1024 * 1024;
constexpr std::size_t max_lookup_key = 1024;
constexpr std::size_t max_header_name = 128;
constexpr std::size_t max_header_value = 4096;
constexpr std::size_t max_header_bytes = 16 * 1024;

struct LanguageInfo {
    const char* name;
    ex1_language id;
};

LanguageInfo language_info(Extens1blLanguage language) noexcept {
    switch (language) {
    case Extens1blLanguage::ccamr: return {"ccamr", EX1_CCAMR};
    case Extens1blLanguage::lazuli: return {"lazuli", EX1_LAZULI};
    case Extens1blLanguage::xtl: return {"xtl", EX1_XTL};
    }
    return {"", static_cast<ex1_language>(0)};
}

struct CallContext {
    const Request& request;
    Response response;
    std::size_t calls = 0;
    std::size_t request_bytes = 0;
    std::size_t header_bytes = 0;
    bool responded = false;
    bool failed = false;
};

ex1_status fail_callback(ex1_call* call, CallContext& context, const char* message) {
    context.failed = true;
    return ex1_fail(call, message);
}

// SDK dispatch validates the registered argument count and types before entry.
template <auto Handler>
void callback(ex1_call* call, void* user, const ex1_value* args, std::size_t) noexcept {
    auto& context = *static_cast<CallContext*>(user);
    try {
        if (context.failed || context.calls >= max_calls) {
            fail_callback(call, context, "DomHTTP callback budget exhausted or callback failed");
            return;
        }
        ++context.calls;
        if (Handler(call, context, args) != EX1_OK) context.failed = true;
    } catch (...) {
        fail_callback(call, context, "DomHTTP host callback failed");
    }
}

std::string_view string_arg(const ex1_value& arg) {
    return {arg.as.string.data ? arg.as.string.data : "", arg.as.string.size};
}

ex1_status return_string(ex1_call* call, CallContext& context, std::string_view text) {
    if (text.size() > max_string_bytes - context.request_bytes) {
        return fail_callback(call, context, "DomHTTP request data budget exceeded");
    }
    context.request_bytes += text.size();
    ex1_value result{};
    result.type = EX1_STRING;
    result.as.string = {text.data(), text.size()};
    return ex1_return(call, &result);
}

template <auto Member>
ex1_status request_text(ex1_call* call, CallContext& context, const ex1_value*) {
    return return_string(call, context, context.request.*Member);
}

template <auto Lookup>
ex1_status request_lookup(ex1_call* call, CallContext& context, const ex1_value* args) {
    const auto key = string_arg(args[0]);
    if (key.size() > max_lookup_key) {
        return fail_callback(call, context, "DomHTTP request key is too long");
    }
    return return_string(call, context, (context.request.*Lookup)(key).value_or(""));
}

ex1_status request_port(ex1_call* call, CallContext& context, const ex1_value*) {
    ex1_value result{};
    result.type = EX1_I64;
    result.as.i64 = context.request.remote_port;
    return ex1_return(call, &result);
}

ex1_status return_true(ex1_call* call) {
    ex1_value result{};
    result.type = EX1_BOOL;
    result.as.boolean = 1;
    return ex1_return(call, &result);
}

bool valid_header_name(std::string_view name) {
    constexpr std::string_view punctuation = "!#$%&'*+-.^_`|~";
    return !name.empty() && std::all_of(name.begin(), name.end(), [punctuation](char c) {
        const auto lower = detail::fold_header_char(c);
        return (lower >= 'a' && lower <= 'z') || (c >= '0' && c <= '9') ||
               punctuation.find(c) != std::string_view::npos;
    });
}

bool valid_header_value(std::string_view value) {
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return c == '\t' || (c >= 0x20 && c != 0x7f);
    });
}

ex1_status response_header(ex1_call* call, CallContext& context, const ex1_value* args) {
    const auto name = string_arg(args[0]);
    const auto value = string_arg(args[1]);
    if (name.size() > max_header_name || value.size() > max_header_value ||
        !valid_header_name(name) || !valid_header_value(value)) {
        return fail_callback(call, context, "Invalid DomHTTP response header");
    }
    constexpr std::string_view transport_headers[] = {
        "connection", "content-length", "keep-alive", "proxy-authenticate",
        "proxy-authorization", "proxy-connection", "te", "trailer", "transfer-encoding", "upgrade",
    };
    if (std::any_of(std::begin(transport_headers), std::end(transport_headers),
                    [&](std::string_view header) { return detail::header_name_equal(name, header); })) {
        return fail_callback(call, context, "DomHTTP response header is transport-managed");
    }
    const auto bytes = name.size() + value.size();
    if (bytes > max_header_bytes - context.header_bytes) {
        return fail_callback(call, context, "DomHTTP response header budget exceeded");
    }
    context.header_bytes += bytes;
    context.response.set_header(std::string(name), std::string(value));
    return return_true(call);
}

ex1_status respond(ex1_call* call, CallContext& context, const ex1_value* args) {
    const auto status = args[0].as.i64;
    if (context.responded || status < 200 || status > 599) {
        return fail_callback(call, context, "Expected one DomHTTP response with a final HTTP status");
    }
    const auto body = string_arg(args[1]);
    if (body.size() > max_string_bytes) {
        return fail_callback(call, context, "DomHTTP response body is too large");
    }
    context.response.body = body;
    context.response.status = static_cast<int>(status);
    context.responded = true;
    return return_true(call);
}

bool register_callbacks(ex1_registry* registry, CallContext& context) {
    static constexpr ex1_type text[] = {EX1_STRING};
    static constexpr ex1_type two_strings[] = {EX1_STRING, EX1_STRING};
    static constexpr ex1_type status_body[] = {EX1_I64, EX1_STRING};
    const ex1_function functions[] = {
        {"http.request_method", nullptr, 0, EX1_STRING, callback<request_text<&Request::method>>, &context},
        {"http.request_path", nullptr, 0, EX1_STRING, callback<request_text<&Request::path>>, &context},
        {"http.request_body", nullptr, 0, EX1_STRING, callback<request_text<&Request::body>>, &context},
        {"http.request_header", text, 1, EX1_STRING, callback<request_lookup<&Request::header>>, &context},
        {"http.request_query", text, 1, EX1_STRING, callback<request_lookup<&Request::query>>, &context},
        {"http.request_param", text, 1, EX1_STRING, callback<request_lookup<&Request::param>>, &context},
        {"http.request_remote_addr", nullptr, 0, EX1_STRING, callback<request_text<&Request::remote_addr>>, &context},
        {"http.request_remote_port", nullptr, 0, EX1_I64, callback<request_port>, &context},
        {"http.response_header", two_strings, 2, EX1_BOOL, callback<response_header>, &context},
        {"http.respond", status_body, 2, EX1_BOOL, callback<respond>, &context},
    };
    for (const auto& function : functions) {
        if (ex1_register(registry, &function) != EX1_OK) {
            spdlog::error("Cannot register DomHTTP Extens1bl callback '{}': {}",
                          function.name, ex1_registry_error(registry));
            return false;
        }
    }
    return true;
}

} // namespace

struct Extens1blRuntime::Impl {
    std::mutex mutex;
    std::unordered_map<std::string, std::shared_ptr<const std::string>> programs;
};

Extens1blRuntime::Extens1blRuntime(Extens1blLanguage language)
    : language_(language), impl_(std::make_unique<Impl>()) {}

Extens1blRuntime::~Extens1blRuntime() = default;

std::string Extens1blRuntime::name() const {
    return language_info(language_).name;
}

bool Extens1blRuntime::available() const noexcept {
    return ex1_available(language_info(language_).id) != 0;
}

bool Extens1blRuntime::load_program(std::string_view name, std::string_view source) {
    if (!available() || name.empty() || source.empty() ||
        source.size() > max_source_size || source.find('\0') != std::string_view::npos) {
        return false;
    }
    auto program = std::make_shared<const std::string>(source);
    std::lock_guard lock(impl_->mutex);
    impl_->programs.insert_or_assign(std::string(name), std::move(program));
    return true;
}

bool Extens1blRuntime::has_program(std::string_view name) const {
    std::lock_guard lock(impl_->mutex);
    return impl_->programs.find(std::string(name)) != impl_->programs.end();
}

std::optional<Response> Extens1blRuntime::execute(std::string_view name, const Request& req) {
    std::shared_ptr<const std::string> source;
    {
        std::lock_guard lock(impl_->mutex);
        const auto program = impl_->programs.find(std::string(name));
        if (program == impl_->programs.end()) return std::nullopt;
        source = program->second;
    }

    CallContext context{req, Response::text("")};
    std::unique_ptr<ex1_registry, decltype(&ex1_registry_free)> registry(
        ex1_registry_new(), ex1_registry_free);
    if (!registry || !register_callbacks(registry.get(), context)) {
        return Response::error(500, "Internal script error");
    }

    const auto language = language_info(language_);
    ex1_session* raw = nullptr;
    const auto open_status = ex1_open(registry.get(), language.id, &raw);
    if (open_status != EX1_OK) {
        spdlog::error("Cannot open '{}' Extens1bl session: {}", language.name, ex1_status_name(open_status));
        return Response::error(500, "Internal script error");
    }
    std::unique_ptr<ex1_session, decltype(&ex1_close)> session(raw, ex1_close);
    ex1_value result{};
    const auto status = ex1_eval(session.get(), source->data(), source->size(), &result);
    if (status != EX1_OK || context.failed || !context.responded) {
        // Avoid logging interpreter error strings, which may contain request data.
        const auto* detail = status != EX1_OK ? ex1_status_name(status)
                            : context.failed ? "host callback failed" : "no response produced";
        spdlog::error("Extens1bl '{}' program '{}' failed: {}", language.name, name, detail);
        return Response::error(500, "Internal script error");
    }
    return std::move(context.response);
}

} // namespace domhttp
