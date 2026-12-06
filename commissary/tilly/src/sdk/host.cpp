#include "host.hpp"

#include "internal.hpp"

#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <unordered_map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" {
#include "mulib-markup-tree.h"
#include "mulib-peg.h"
}

namespace {

using Args = std::span<const ccamr::Value>;
using Value = ccamr::Value;

struct PegDeck {
    using Library = std::unique_ptr<tilly_ffi_library_t, decltype(&tilly_ffi_close)>;
    std::unordered_map<std::string, Library> domainlets;
    std::vector<std::unique_ptr<mulib_peg_t, decltype(&mulib_peg_destroy)>> grammars;
    mulib_mkir_tree_t tree{};
    bool tree_live = false;
};

tilly_executor_t *g_host = nullptr;

PegDeck &deck(tilly_executor *executor) {
    auto *state = static_cast<PegDeck *>(executor->host_state);
    if (!state) {
        state = new PegDeck();
        executor->host_state = state;
    }
    return *state;
}

std::string read_file(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    std::ostringstream bytes;
    bytes << in.rdbuf();
    if (in.bad()) throw std::runtime_error("cannot read " + path);
    return bytes.str();
}

const std::string &str(Args args, size_t i) {
    if (i >= args.size() || !args[i].as_string())
        throw std::runtime_error("expected a string");
    return *args[i].as_string();
}

size_t index(Args args, size_t i) {
    if (i >= args.size() || !args[i].is_integer())
        throw std::runtime_error("expected a handle");
    return static_cast<size_t>(std::get<int64_t>(args[i].storage()));
}

tilly_string_t span_of(const std::string &text) {
    return tilly_string_t{text.data(), text.size()};
}

void emit(tilly_executor *executor, const std::string &text) {
    tilly_executor_emit(executor, span_of(text));
}

void report(tilly_executor *executor, const char *code, const std::string &text) {
    tilly_diagnostics_error(tilly_executor_diagnostics(executor), code, tilly_span_t{},
                            "%s", text.c_str());
}

Value domainlet_call(ccamr::State &, Args args, ccamr::Span) {
    const auto &path = str(args, 0);
    const auto &symbol = str(args, 1);
    if (!symbol.starts_with("tilly_domainlet_v1_"))
        throw std::runtime_error("expected a v1 domainlet adapter");
    auto &libraries = deck(g_host).domainlets;
    auto lib = libraries.find(path);
    if (lib == libraries.end()) {
        // An embedded Lua module may outlive its original build directory.
        // Look up its exact (content-addressed) adapter in the SDK search path.
        std::string source = path;
        if (g_host->loader && !std::ifstream(source)) {
            const auto filename = path.substr(path.find_last_of('/') + 1);
            for (const auto &dir : g_host->loader->domainlet_dirs) {
                auto candidate = dir + "/" + filename;
                if (std::ifstream(candidate)) {
                    source = std::move(candidate);
                    break;
                }
            }
        }
        PegDeck::Library library(tilly_ffi_open(source.c_str(), TILLY_FFI_NOW | TILLY_FFI_LOCAL,
                                                g_host->diagnostics), tilly_ffi_close);
        if (!library) throw std::runtime_error("cannot load domainlet adapter: " + path);
        lib = libraries.emplace(path, std::move(library)).first;
    }
    auto invoke = reinterpret_cast<tilly_intrin_fn>(tilly_ffi_symbol(lib->second.get(), symbol.c_str()));
    if (!invoke) throw std::runtime_error("missing domainlet adapter: " + symbol);
    std::vector<tilly_value_t> inputs;
    for (const auto &value : args.subspan(2)) {
        tilly_value_t arg{};
        if (auto n = value.as_integer()) arg = tilly_value_int(*n);
        else if (auto n = value.as_float()) arg = tilly_value_real(*n);
        else if (auto s = value.as_string()) {
            arg.kind = TILLY_VALUE_STRING;
            arg.as.string = span_of(*s);
        } else throw std::runtime_error(symbol + ": expected number or byte string");
        inputs.push_back(arg);
    }
    tilly_value_t result{};
    auto status = invoke(g_host, inputs.data(), inputs.size(), &result, nullptr);
    if (status != TILLY_OK) throw std::runtime_error(symbol + ": " + tilly_status_name(status));
    if (result.kind == TILLY_VALUE_INT) return Value(result.as.integer);
    if (result.kind == TILLY_VALUE_REAL) return Value(result.as.real);
    throw std::runtime_error(symbol + ": invalid adapter result");
}

/* Prefer the Cephyr-validated millstone binding when the runtime carries one;
 * fall back to the statically linked amalgamation otherwise. */
template <class Function>
Function kernel_function(tilly_executor *executor, const char *name) {
    auto *registry = tilly_executor_kernels(executor);
    if (!registry) return nullptr;
    const size_t length = std::strlen(name);
    for (size_t i = 0; i < tilly_kernel_count(registry); ++i) {
        const tilly_kernel_symbol_t *symbol = tilly_kernel_at(registry, i);
        if (symbol && symbol->address && symbol->name.size == length &&
            std::memcmp(symbol->name.data, name, length) == 0) {
            if (std::getenv("TILLY_KERNEL_TRACE"))
                std::fprintf(stderr, "tilly: kernel %s\n", name);
            return reinterpret_cast<Function>(symbol->address);
        }
    }
    return nullptr;
}

template <class Function>
Function choose(Function bound, Function fallback) {
    return bound ? bound : fallback;
}

} // namespace

namespace tilly_host {

void install(ccamr::State &state, tilly_executor *executor) {
    g_host = executor;
    state.register_function("tilly_domainlet_call", domainlet_call);
    state.register_function("tilly_print", [](ccamr::State &, Args args,
                                                       ccamr::Span) -> Value {
        std::string line = str(args, 0);
        line.push_back('\n');
        emit(g_host, line);
        return {};
    });
    state.register_function("file_read", [](ccamr::State &, Args args,
                                           ccamr::Span) -> Value {
        return Value(read_file(str(args, 0)));
    });
    state.register_function("peg_compile", [](ccamr::State &, Args args,
                                                      ccamr::Span) -> Value {
        auto &host = deck(g_host);
        const auto &text = str(args, 0);
        mulib_peg_error_t error{};
        auto compile = choose(kernel_function<decltype(&mulib_peg_compile)>(
                                  g_host, "kernel.peg.compile"),
                              &mulib_peg_compile);
        auto destroy = choose(kernel_function<decltype(&mulib_peg_destroy)>(
                                  g_host, "kernel.peg.destroy"),
                              &mulib_peg_destroy);
        auto grammar = std::unique_ptr<mulib_peg_t, decltype(&mulib_peg_destroy)>(
            compile(text.data(), text.size(), &error), destroy);
        if (!grammar) {
            std::string message = "PEG: ";
            message += error.message ? error.message : "compile failed";
            report(g_host, "tilly.host.peg", message);
            throw std::runtime_error(message);
        }
        host.grammars.push_back(std::move(grammar));
        return Value(static_cast<int64_t>(host.grammars.size() - 1));
    });
    state.register_function("peg_parse", [](ccamr::State &, Args args,
                                                    ccamr::Span) -> Value {
        auto &host = deck(g_host);
        auto *peg = host.grammars.at(index(args, 0)).get();
        const auto &start = str(args, 1);
        const auto &input = str(args, 2);
        mulib_parsec_result_t result{};
        auto free_result = choose(kernel_function<decltype(&mulib_parsec_result_free)>(
                                      g_host, "kernel.parsec.free"),
                                  &mulib_parsec_result_free);
        auto run = choose(kernel_function<decltype(&mulib_peg_run)>(
                              g_host, "kernel.peg.run"),
                          &mulib_peg_run);
        auto rule_name = choose(kernel_function<decltype(&mulib_peg_rule_name)>(
                                    g_host, "kernel.peg.rule_name"),
                                &mulib_peg_rule_name);
        std::unique_ptr<mulib_parsec_result_t, decltype(&mulib_parsec_result_free)> guard(
            &result, free_result);
        int status = run(peg, start.c_str(), input.data(), input.size(), 1, nullptr, &result);
        if (status < 0) throw std::runtime_error("PEG evaluator resource or argument error");
        if (!status) return Value("!" + std::to_string(result.error.offset));
        std::ostringstream out;
        for (size_t i = 0; i < result.count; ++i) {
            const auto &capture = result.captures[i];
            out << rule_name(peg, capture.tag) << ' ' << capture.offset << ' '
                << capture.length << ' ' << capture.first << '\n';
        }
        return Value(out.str());
    });
    state.register_function("markup_node", [](ccamr::State &, Args args,
                                                      ccamr::Span) -> Value {
        auto &host = deck(g_host);
        const auto &tag = str(args, 0);
        const auto &value = str(args, 1);
        const auto kind = tag == "#text"    ? MULIB_MKIR_TEXT
                          : tag == "#document" ? MULIB_MKIR_DOCUMENT
                                               : MULIB_MKIR_ELEMENT;
        size_t id = 0;
        auto add = choose(kernel_function<decltype(&mulib_mkir_tree_add)>(
                              g_host, "kernel.markup.add"),
                          &mulib_mkir_tree_add);
        if (!add(&host.tree, MULIB_MKIR_NONE, kind, tag.c_str(), value.data(),
                 value.size(), MULIB_MKIR_NONE, MULIB_MKIR_NONE, &id))
            throw std::runtime_error("markup allocation failed");
        host.tree_live = true;
        return Value(static_cast<int64_t>(id));
    });
    state.register_function("markup_attach", [](ccamr::State &, Args args,
                                                        ccamr::Span) -> Value {
        auto &host = deck(g_host);
        auto attach = choose(kernel_function<decltype(&mulib_mkir_tree_attach)>(
                                 g_host, "kernel.markup.attach"),
                             &mulib_mkir_tree_attach);
        if (!attach(&host.tree, index(args, 1), index(args, 0)))
            throw std::runtime_error("invalid markup attachment");
        return {};
    });
    state.register_function("markup_attr", [](ccamr::State &, Args args,
                                                      ccamr::Span) -> Value {
        auto &host = deck(g_host);
        auto attr = choose(kernel_function<decltype(&mulib_mkir_tree_attr)>(
                               g_host, "kernel.markup.attr"),
                           &mulib_mkir_tree_attr);
        if (!attr(&host.tree, index(args, 0), str(args, 1).c_str(),
                  str(args, 2).c_str()))
            throw std::runtime_error("invalid attribute");
        return {};
    });
    state.register_function("markup_html", [](ccamr::State &, Args args,
                                                      ccamr::Span) -> Value {
        return Value(take_markup(g_host, index(args, 0)));
    });
}

std::string take_markup(tilly_executor *executor, size_t root) {
    auto &host = deck(g_host);
    static const auto escape = [](std::string_view text) {
        std::string out;
        for (char c : text)
            switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out += c;
            }
        return out;
    };
    std::string out;
    std::function<void(size_t)> render = [&](size_t id) {
        if (id >= host.tree.count) throw std::runtime_error("invalid document handle");
        const auto &node = host.tree.nodes[id];
        if (node.kind == MULIB_MKIR_TEXT) {
            out += escape({node.value, node.value_length});
            return;
        }
        if (node.kind == MULIB_MKIR_ELEMENT) {
            out += '<';
            out += node.name;
            for (size_t i = 0; i < host.tree.attr_count; ++i)
                if (host.tree.attrs[i].owner == id) {
                    out += ' ';
                    out += host.tree.attrs[i].key;
                    out += "=\"";
                    out += escape(host.tree.attrs[i].value);
                    out += '"';
                }
            out += '>';
        }
        for (size_t child = node.first_child; child != MULIB_MKIR_NONE;
             child = host.tree.nodes[child].next)
            render(child);
        if (node.kind == MULIB_MKIR_ELEMENT) {
            out += "</";
            out += node.name;
            out += '>';
        }
    };
    if (host.tree.count != 0) {
        render(root);
    }
    auto free_tree = choose(kernel_function<decltype(&mulib_mkir_tree_free)>(
                                executor, "kernel.markup.free"),
                            &mulib_mkir_tree_free);
    free_tree(&host.tree);
    host.tree_live = false;
    return out;
}

} // namespace tilly_host

extern "C" void tilly_host_release(void *state) {
    delete static_cast<PegDeck *>(state);
}
