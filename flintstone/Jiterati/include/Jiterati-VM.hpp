/** @file Jiterati-VM.hpp
 *  @brief Synthesize validated stack machines from Lua specifications.
 *
 * This interface does not include Lua headers. Its implementation is available
 * in a Lua-enabled SDK build.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct lua_State;

namespace jiterati::vm {

/** Signed 64-bit machine word. */
using Word = std::int64_t;

/** Default per-invocation budget, in primitive operations. */
inline constexpr std::size_t default_step_limit = 100'000;

/** A compiled VM program, independent of the Lua state that described it. */
class Machine {
public:
    /** Copy a machine; copies share immutable program data. */
    Machine(const Machine&) noexcept = default;
    /** Assign a copy of a machine. */
    Machine& operator=(const Machine&) noexcept = default;

    /** Return the name from the specification. */
    const std::string& name() const noexcept;
    /** Return the number of input words required by run(). */
    std::size_t argument_count() const noexcept;

    /** Execute with a fresh operand stack and zero-initialized locals.
     *  @throws std::invalid_argument if the argument count is wrong.
     *  @throws std::runtime_error if execution traps or runs out of steps.
     */
    Word run(const std::vector<Word>& args = {},
             std::size_t step_limit = default_step_limit) const;

private:
    struct Impl;
    explicit Machine(std::shared_ptr<const Impl> impl);
    std::shared_ptr<const Impl> impl_;

    friend Machine synthesize(lua_State*, int);
};

/** Compile a spec table at a Lua stack index, preserving the stack.
 *  @throws std::invalid_argument if the table or program is invalid.
 */
Machine synthesize(lua_State* state, int index);

/** Evaluate a trusted Lua text chunk returning a spec table in a fresh state
 *  with no standard libraries, then compile it. Lua load and execution errors
 *  throw std::runtime_error; validation errors throw std::invalid_argument.
 */
Machine synthesize_lua(std::string_view source);

/** Load and compile a trusted Lua text file as in synthesize_lua(). */
Machine synthesize_file(const std::string& path);

/** Install the VM bindings in `ljiterati.vm` on the supplied Lua state. */
void register_lua_api(lua_State* state);

} // namespace jiterati::vm
