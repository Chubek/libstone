/** @file Jiterati-Trace.hpp
 *  @brief SDK for recording and compiling S-expression interpreter transitions.
 */
#pragma once

#include "Jiterati-BE.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace jiterati::trace {

/** A parsed atom or list. Atoms are unquoted; semicolons start comments. */
struct SExpr {
    bool is_list = false;
    std::string atom;
    std::vector<SExpr> items;
    std::size_t offset = 0;
};

/** Parse exactly one expression; malformed input throws std::invalid_argument. */
SExpr parse(std::string_view source);

enum class BinaryOp { Add, Sub, Mul, And, Or, Xor, Equal, UnsignedLess, SignedLess };

/** Opaque 64-bit value. Use it only within the interpreter step that obtained it. */
class Word {
    friend class Context;
    Word(std::uint64_t value, std::size_t id) : value_(value), id_(id) {}
    std::uint64_t value_;
    std::size_t id_;
};

/** Traced interpreter primitives. Arithmetic wraps modulo 2^64. */
class Context {
public:
    Word constant(std::uint64_t value);
    Word load(Word index);
    Word load(std::size_t index) { return load(constant(index)); }
    void store(Word index, Word value);
    void store(std::size_t index, Word value) { store(constant(index), value); }
    Word binary(BinaryOp op, Word left, Word right);
    /** Observe a branch and record the path predicate as a guard. */
    bool test(Word value);
    /** Observe an exact value, e.g. a computed control location, with a guard. */
    std::uint64_t specialize(Word value);

private:
    friend class Session;
    struct Recording;
    Context(std::vector<std::uint64_t>& state, Recording* recording)
        : state_(state), recording_(recording) {}
    std::vector<std::uint64_t>& state_;
    Recording* recording_;
};

/** Result of one interpreter transition. On halt, frame slot zero is the result. */
struct Control {
    std::size_t next = 0;
    bool halt = false;
};

/** An SDK interpreter must keep mutable guest state in Context, and report
 *  data-dependent host control via test()/specialize(). A step must have no
 *  external side effects; an out-of-bounds frame access traps. */
class Machine {
public:
    virtual ~Machine() = default;
    virtual std::vector<std::uint64_t> initialize(
        std::vector<std::uint64_t> const& arguments) const = 0;
    virtual Control step(std::size_t pc, Context& context) const = 0;
};

/** Registry of S-expression semantics. Provides "gmachine" and "cesk". */
class SDK {
public:
    using Factory = std::function<std::unique_ptr<Machine>(SExpr const&)>;
    SDK();
    void register_semantics(std::string name, Factory factory);
    std::unique_ptr<Machine> load(std::string_view name, std::string_view source) const;

private:
    std::unordered_map<std::string, Factory> factories_;
};

struct Options {
    std::size_t hot_threshold = 3;    ///< Zero disables tracing.
    std::size_t max_trace_steps = 32;
    std::size_t max_traces = 64;
    std::size_t max_steps = 100000;
};

struct Stats {
    std::size_t interpreter_steps = 0;
    std::size_t recorded = 0;
    std::size_t trace_hits = 0;
    std::size_t side_exits = 0;
    std::size_t native_traces = 0;
    std::size_t native_hits = 0;
};

/** Profiles one immutable guest program across runs. When supplied, host_backend
 *  must produce callable code using the host C ABI. Rejected traces use the
 *  portable trace executor, and failed guards resume in the interpreter.
 *  A session is not thread-safe. */
class Session {
public:
    Session(std::unique_ptr<Machine> machine, Options options = {},
            std::unique_ptr<Backend> host_backend = {});
    ~Session();
    Session(Session&&) noexcept;
    Session& operator=(Session&&) noexcept;

    std::uint64_t run(std::vector<std::uint64_t> const& arguments = {});
    Stats const& stats() const;
    /** Emit a recorded trace using the supplied BE. */
    std::string emit_assembly(std::size_t pc, Backend& backend) const;
    /** Why the host backend declined a particular trace, or an empty string. */
    std::string native_diagnostic(std::size_t pc) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace jiterati::trace
