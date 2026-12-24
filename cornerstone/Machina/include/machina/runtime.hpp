#pragma once
#include <cstdint>
#include <cstddef>
#include <limits>
#include <cstring>

namespace machina {
using Word = std::uint64_t;
enum class Status : std::uint32_t { Running, Halted, Trapped, Yielded };
enum class Error : std::uint32_t {
    None, StackUnderflow, StackOverflow, Bounds, DivideByZero,
    Requirement, ExplicitTrap, BadPC, BadEffect, Internal
};
struct Fault { Error code; };
// Stable data-only ABI between host and native modules.
struct State {
    Word* stack{};
    Word* slots{};
    Word* memory{};
    std::uint64_t sp{}, stack_cap{}, slot_cap{}, memory_cap{};
    std::uint64_t pc{}, steps{}, result{};
    Status status{Status::Running};
    Error error{Error::None};
};
inline Word pop(State& s) {
    if (!s.sp) throw Fault{Error::StackUnderflow};
    return s.stack[--s.sp];
}
inline Word peek(State& s) {
    if (!s.sp) throw Fault{Error::StackUnderflow};
    return s.stack[s.sp-1];
}
inline void push(State& s, Word v) {
    if (s.sp >= s.stack_cap) throw Fault{Error::StackOverflow};
    s.stack[s.sp++] = v;
}
inline Word get_slot(State& s, Word i) {
    if(i >= s.slot_cap) throw Fault{Error::Bounds};
    return s.slots[i];
}
inline void set_slot(State& s, Word i, Word v) {
    if(i >= s.slot_cap) throw Fault{Error::Bounds};
    s.slots[i]=v;
}
inline Word get_mem(State& s, Word i) {
    if(i >= s.memory_cap) throw Fault{Error::Bounds};
    return s.memory[i];
}
inline void set_mem(State& s, Word i, Word v) {
    if(i >= s.memory_cap) throw Fault{Error::Bounds};
    s.memory[i]=v;
}
inline std::int64_t signed_word(Word v) {
    std::int64_t x; std::memcpy(&x,&v,sizeof x); return x;
}
inline Word div_word(Word a, Word b) {
    if (!b) throw Fault{Error::DivideByZero};
    if (a == (Word{1}<<63) && b == ~Word{0}) return a;
    return static_cast<Word>(signed_word(a)/signed_word(b));
}
inline Word rem_word(Word a, Word b) {
    if (!b) throw Fault{Error::DivideByZero};
    if (a == (Word{1}<<63) && b == ~Word{0}) return 0;
    return static_cast<Word>(signed_word(a)%signed_word(b));
}
inline Word ashr(Word a, Word b) {
    unsigned n=static_cast<unsigned>(b&63);
    if(!n) return a;
    return (a>>n) | ((a>>63) ? (~Word{0}<<(64-n)) : 0);
}
inline bool begin_step(State& s, std::uint64_t count, std::uint64_t& budget) {
    if(s.status != Status::Running) return false;
    if(!budget) { s.status=Status::Yielded; return false; }
    if(s.pc>=count) {s.status=Status::Trapped;s.error=Error::BadPC;return false;}
    --budget; ++s.steps; return true;
}
inline void check_effect(State& s, Word before, Word take, Word give) {
    if(before<take || s.sp!=before-take+give) throw Fault{Error::BadEffect};
}
inline void start_effect(State& s, Word take, Word give) {
    if(s.sp>s.stack_cap) throw Fault{Error::StackOverflow};
    if(s.sp<take) throw Fault{Error::StackUnderflow};
    if(give>s.stack_cap-(s.sp-take)) throw Fault{Error::StackOverflow};
}
inline void fail(State& s, Error e) {s.status=Status::Trapped;s.error=e;}
}
