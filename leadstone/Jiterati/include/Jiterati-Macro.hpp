#pragma once

// -----------------------------------------------------------------------------
// Jiterati-Macro.hpp
//
// Lua macro interface for Jiterati.
// -----------------------------------------------------------------------------
//
// Expected dependencies:
//   - Jiterati.hpp
//   - sol2 (vendored in third_party/)
//   - Lua headers/libraries
//
// Notes:
//   - It mirrors the header-only style used by Jiterati.hpp.
//   - Macros are intended to be authored in Lua and exposed through ljiterati.
// -----------------------------------------------------------------------------

#include "Jiterati.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <sol/sol.hpp>

namespace jiterati {

// -----------------------------------------------------------------------------
// Forward declarations
// -----------------------------------------------------------------------------

class Macro;
class MacroRegistry;
class LuaRuntime;

// -----------------------------------------------------------------------------
// Macro
// -----------------------------------------------------------------------------

/**
 * @brief Represents a Lua-defined Jiterati macro.
 *
 * A macro is typically created from Lua via:
 *   ljiterati.macro.new("Name")
 *
 * and then populated with callbacks such as:
 *   main, init, cleanup
 */
class Macro {
public:
    using MainFn = std::function<void()>;
    using InitFn = std::function<void()>;
    using CleanupFn = std::function<void()>;

    Macro() = default;
    explicit Macro(std::string name);

    const std::string& name() const noexcept;
    void set_name(std::string name);

    bool valid() const noexcept;

    void set_init(InitFn fn);
    void set_main(MainFn fn);
    void set_cleanup(CleanupFn fn);

    void init();
    void main();
    void cleanup();

private:
    std::string name_;
    InitFn init_;
    MainFn main_;
    CleanupFn cleanup_;
};

// -----------------------------------------------------------------------------
// MacroRegistry
// -----------------------------------------------------------------------------

/**
 * @brief Stores and resolves macros by name.
 */
class MacroRegistry {
public:
    MacroRegistry() = default;

    bool has(std::string_view name) const;
    Macro* find(std::string_view name);
    const Macro* find(std::string_view name) const;

    Macro& emplace(std::string name);
    void add(Macro macro);
    void remove(std::string_view name);
    void clear();

    std::size_t size() const noexcept;

private:
    std::unordered_map<std::string, Macro> macros_;
};

// -----------------------------------------------------------------------------
// LuaRuntime
// -----------------------------------------------------------------------------

/**
 * @brief Owns or borrows a Lua state and exposes the ljiterati API.
 *
 * This is the bridge layer between sol2 and the Jiterati macro system.
 */
class LuaRuntime {
public:
    LuaRuntime();
    explicit LuaRuntime(sol::state& lua);

    sol::state& state();
    const sol::state& state() const;

    MacroRegistry& registry();
    const MacroRegistry& registry() const;

    void open_libraries();
    /** Register ljiterati globals on this runtime's Lua state. */
    void bind_api();

    void load_file(const std::string& path);
    void run_string(const std::string& code);

private:
    // NOTE: owned_lua_ precedes lua_ so the owning state is constructed
    // before the non-owning pointer observes it (declaration order governs
    // initialization regardless of the constructor init-list order).
    std::unique_ptr<sol::state> owned_lua_;
    sol::state* lua_ = nullptr;
    std::shared_ptr<MacroRegistry> registry_ = std::make_shared<MacroRegistry>();
};

// -----------------------------------------------------------------------------
// Lua binding helpers
// -----------------------------------------------------------------------------

/**
 * @brief Registers the ljiterati module into a Lua state.
 *
 * `ljiterati.ir.build(name, return_type, parameter_types, emit)` builds one
 * function and calls `emit` with its SSA parameter handles. Instructions use
 * a stack local to the current build; each block boundary requires an empty
 * stack. The function owns its IR and is returned only after a successful
 * build. C++ hosts may also supply a borrowed `Function*` directly to a graph
 * query, provided the function lives until the query completes.
 *
 * `ljiterati.graph.cfg(fn)`, `dfg(fn)` and `pdg(fn)` return independent Lua
 * snapshots. Each has a `kind`, a `name`, and 1-based `nodes` and `edges`
 * arrays; edge `from` and `to` fields index `nodes`. CFG nodes are basic
 * blocks; DFG and PDG nodes are parameters, instructions and constants.
 * SSA edges include operand position and, for phi, the incoming block.
 * PDG additionally records branch-dependent instructions and conservative
 * memory ordering edges between potentially aliasing accesses.
 *
 * @param lua Lua state.
 * @param registry Registry; it must outlive the installed bindings.
 */
void register_ljiterati(sol::state& lua, MacroRegistry& registry);

/**
 * @brief Registers macro-related helpers and constructors.
 *
 * `macro.new(name)` returns a callback table; `macro.get(name)` looks up the
 * latest table, or returns nil. `macro.run(macro_or_name, ...)` and
 * `M.run(...)` send arguments to `main` and return its results. Optional `init`
 * and `cleanup` take no arguments; cleanup also runs if main raises after
 * successful initialization.
 *
 * @param lua Lua state.
 * @param registry Registry; it must outlive the installed bindings.
 */
void register_macro_api(sol::state& lua, MacroRegistry& registry);

// -----------------------------------------------------------------------------
// Convenience API
// -----------------------------------------------------------------------------

/**
 * @brief Creates a macro object from C++.
 */
Macro make_macro(std::string name);

/**
 * @brief Loads and executes a Lua macro script.
 */
void load_macro_script(LuaRuntime& runtime, const std::string& path);

/**
 * @brief Executes a Lua string as a macro script.
 */
void execute_macro_script(LuaRuntime& runtime, const std::string& code);

} // namespace jiterati

/** @brief Native Lua 5.4 loader for `require("ljiterati")`. */
extern "C"
#if defined(_WIN32) && defined(JITERATI_LUA_MODULE)
__declspec(dllexport)
#endif
int luaopen_ljiterati(lua_State* state);

// -----------------------------------------------------------------------------
// Implementation
// -----------------------------------------------------------------------------

namespace jiterati {

// Macro -----------------------------------------------------------------------

inline Macro::Macro(std::string name)
    : name_(std::move(name)) {}

inline const std::string& Macro::name() const noexcept {
    return name_;
}

inline void Macro::set_name(std::string name) {
    name_ = std::move(name);
}

inline bool Macro::valid() const noexcept {
    return !name_.empty();
}

inline void Macro::set_init(InitFn fn) {
    init_ = std::move(fn);
}

inline void Macro::set_main(MainFn fn) {
    main_ = std::move(fn);
}

inline void Macro::set_cleanup(CleanupFn fn) {
    cleanup_ = std::move(fn);
}

inline void Macro::init() {
    if (init_) init_();
}

inline void Macro::main() {
    if (main_) main_();
}

inline void Macro::cleanup() {
    if (cleanup_) cleanup_();
}

// MacroRegistry ---------------------------------------------------------------

inline bool MacroRegistry::has(std::string_view name) const {
    return macros_.find(std::string(name)) != macros_.end();
}

inline Macro* MacroRegistry::find(std::string_view name) {
    auto it = macros_.find(std::string(name));
    return it == macros_.end() ? nullptr : &it->second;
}

inline const Macro* MacroRegistry::find(std::string_view name) const {
    auto it = macros_.find(std::string(name));
    return it == macros_.end() ? nullptr : &it->second;
}

inline Macro& MacroRegistry::emplace(std::string name) {
    return macros_.try_emplace(name, name).first->second;
}

inline void MacroRegistry::add(Macro macro) {
    macros_.insert_or_assign(macro.name(), std::move(macro));
}

inline void MacroRegistry::remove(std::string_view name) {
    macros_.erase(std::string(name));
}

inline void MacroRegistry::clear() {
    macros_.clear();
}

inline std::size_t MacroRegistry::size() const noexcept {
    return macros_.size();
}

// LuaRuntime ------------------------------------------------------------------

inline LuaRuntime::LuaRuntime()
    : owned_lua_(std::make_unique<sol::state>()),
      lua_(owned_lua_.get()) {}

inline LuaRuntime::LuaRuntime(sol::state& lua)
    : lua_(&lua) {}

inline sol::state& LuaRuntime::state() {
    return *lua_;
}

inline const sol::state& LuaRuntime::state() const {
    return *lua_;
}

inline MacroRegistry& LuaRuntime::registry() {
    return *registry_;
}

inline const MacroRegistry& LuaRuntime::registry() const {
    return *registry_;
}

inline void LuaRuntime::open_libraries() {
    if (!lua_) return;
    lua_->open_libraries(sol::lib::base,
                         sol::lib::package,
                         sol::lib::string,
                         sol::lib::table,
                         sol::lib::math,
                         sol::lib::os,
                         sol::lib::debug);
}

inline void LuaRuntime::load_file(const std::string& path) {
    if (!lua_) return;
    lua_->script_file(path);
}

inline void LuaRuntime::run_string(const std::string& code) {
    if (!lua_) return;
    lua_->script(code);
}

// Helpers ---------------------------------------------------------------------

inline Macro make_macro(std::string name) {
    return Macro(std::move(name));
}

inline void load_macro_script(LuaRuntime& runtime, const std::string& path) {
    runtime.load_file(path);
}

inline void execute_macro_script(LuaRuntime& runtime, const std::string& code) {
    runtime.run_string(code);
}

} // namespace jiterati

