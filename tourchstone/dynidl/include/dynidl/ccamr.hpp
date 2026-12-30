#pragma once
// Optional trusted-native bridge. The Import must not outlive its State; Lua
// closures used after Import destruction fail rather than retaining native code.
#include <ccamr/ccamr.hpp>
#include <dynidl/krnidl.hpp>
#include <limits>
#include <map>
#include <mutex>
#include <variant>

namespace ccamr::krnidl {
using F0 = std::function<int()>;
using F1 = std::function<int(int)>;
using F2 = std::function<int(int, int)>;
using U1 = std::function<unsigned int(unsigned int)>;
using Function = std::variant<F0, F1, F2, U1>;
using Functions = std::map<std::string, Function>;

inline std::mutex registry_mutex;
inline std::map<State*, std::shared_ptr<const Functions>> registry;

inline Value dispatch(State& state, std::span<const Value> args, Span where) {
    std::shared_ptr<const Functions> functions;
    {
        std::lock_guard lock(registry_mutex);
        auto it = registry.find(&state);
        if (it != registry.end()) functions = it->second;
    }
    if (!functions) throw Error(where, "KrnIDL import is not active");
    if (args.empty() || !args[0].as_string())
        throw Error(where, "KrnIDL function name required");
    auto it = functions->find(*args[0].as_string());
    if (it == functions->end()) throw Error(where, "unknown KrnIDL function");
    const auto kind = it->second.index();
    const auto arity = kind == 3 ? 1 : kind;
    if (args.size() != arity + 1) throw Error(where, "KrnIDL argument count mismatch");
    int values[2]{};
    if (kind == 3) {
        const auto* n = args[1].as_integer();
        if (!n || *n < 0 || static_cast<std::uint64_t>(*n) > std::numeric_limits<unsigned int>::max())
            throw Error(where, "KrnIDL argument must be an in-range unsigned C int");
        return Value(static_cast<std::int64_t>(std::get<U1>(it->second)(static_cast<unsigned int>(*n))));
    }
    for (std::size_t i = 0; i < arity; ++i) {
        const auto* n = args[i + 1].as_integer();
        if (!n || *n < std::numeric_limits<int>::min() || *n > std::numeric_limits<int>::max())
            throw Error(where, "KrnIDL argument must be an in-range C int");
        values[i] = static_cast<int>(*n);
    }
    int result = 0;
    if (arity == 0) result = std::get<F0>(it->second)();
    else if (arity == 1) result = std::get<F1>(it->second)(values[0]);
    else result = std::get<F2>(it->second)(values[0], values[1]);
    return Value(static_cast<std::int64_t>(result));
}

class Import {
    State* state_;
    std::string prelude_;
public:
    Import(const Import&) = delete;
    Import& operator=(const Import&) = delete;

    // Load only trusted, stable paths. Loading executes native constructors;
    // metadata validation does not make native functions safe or prevent UB.
    Import(State& state, const std::filesystem::path& path, bool trusted)
        : state_(&state) {
        namespace dyn = tourchstone::dynidl;
        auto library = dyn::Library::load(path, trusted);
        auto functions = std::make_shared<Functions>();
        std::string source = "local krnidl = {";
        for (const auto& f : library.interface().data().at("functions")) {
            const auto name = f.at("name").get<std::string>();
            const auto& params = f.at("parameters");
            auto valid_int = [](const auto& t) {
                return dyn::scalar<int>(t) && t.contains("unsigned") &&
                       t.at("unsigned") == false;
            };
            auto valid_unsigned = [](const auto& t) {
                return dyn::scalar<unsigned int>(t) && t.contains("unsigned") &&
                       t.at("unsigned") == true;
            };
            if (f.value("call_abi", std::string{}) == "c-default" &&
                std::numeric_limits<unsigned int>::digits <= 63 &&
                valid_unsigned(f.at("return_type")) && params.size() == 1 &&
                valid_unsigned(params.at(0).at("type"))) {
                functions->emplace(name, library.function<unsigned int, unsigned int>(name));
                source += "[\"" + name + "\"]=function(...) return __krnidl_call(\"" +
                          name + "\", ...) end,";
                continue;
            }
            if (std::numeric_limits<int>::digits > 63 ||
                f.value("call_abi", std::string{}) != "c-default" ||
                !valid_int(f.at("return_type")) || params.size() > 2)
                throw dyn::Error("unsupported CCAMR KrnIDL signature: " + name);
            for (const auto& p : params)
                if (!valid_int(p.at("type")))
                    throw dyn::Error("unsupported CCAMR KrnIDL signature: " + name);
            if (params.size() == 0) functions->emplace(name, library.function<int>(name));
            else if (params.size() == 1) functions->emplace(name, library.function<int, int>(name));
            else functions->emplace(name, library.function<int, int, int>(name));
            // Interface validates names as C identifiers; quote as Lua string
            // keys to avoid reserved words being parsed as identifiers.
            source += "[\"" + name + "\"]=function(...) return __krnidl_call(\"" +
                      name + "\", ...) end,";
        }
        source += "}\n";
        std::lock_guard lock(registry_mutex);
        if (registry.count(&state)) throw dyn::Error("CCAMR State already has a KrnIDL import");
        const auto* existing = state.find_function("__krnidl_call");
        if (existing && *existing != &dispatch)
            throw dyn::Error("CCAMR KrnIDL dispatcher name already in use");
        if (!existing && !state.register_function("__krnidl_call", &dispatch))
            throw dyn::Error("cannot register CCAMR KrnIDL dispatcher");
        prelude_ = std::move(source);
        registry.emplace(&state, functions);
    }
    // Prepend to each chunk, so closures are created in that chunk's own VM.
    const std::string& prelude() const noexcept { return prelude_; }
    ~Import() {
        std::lock_guard lock(registry_mutex);
        registry.erase(state_);
    }
};
} // namespace ccamr::krnidl
