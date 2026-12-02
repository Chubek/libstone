#pragma once
/// @file callframe.hpp
/// @implstring Explicit call frames for the reference interpreter. A frame owns
/// a fixed slot file (`Prototype::num_slots`), its varargs, its shared upvalue
/// cells and the destination where its results must be written in the caller.
/// Captured locals use cells that refer to frame slots while open. Closing a
/// scope copies their values into the cells, where they remain shared with
/// every closure that captured them. Frames are heap-owned so tail calls can reuse a frame and
/// coroutines can suspend without a host C stack. A frame also carries what
/// `debug.getinfo` and `error`'s level argument need: the call-site name, the
/// call span, whether a native call entered it, and whether a tail call replaced
/// it. See docs/vm.md.
#include "bytecode.hpp"
#include "object.hpp"
#include "state.hpp"
#include "value.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ccamr {

/// Interpreter-side prototype descriptor. `object.hpp` forward-declares this
/// type as the borrowed target of `FunctionObject::prototype`; completing it
/// here keeps a function value self-describing without a VM lookup table.
/// `bytecode` indexes `Program::functions`; `native` is non-null exactly for a
/// host function value.
struct FunctionPrototype {
    std::uint32_t bytecode = kNoParent;
    NativeFn native = nullptr;
    const char* name = nullptr;
    std::shared_ptr<const Program> owned_program{};
    std::string registered_name{};

    bool is_native() const noexcept { return native != nullptr; }
};

/// Where a returning frame writes its results. `count == kOpen` means "all
/// results must be kept in the caller's open list" (a tail of multi-results).
struct CallFrame;  // defined below
struct ResultSink {
    enum class Adjustment { none, truth, negated_truth };
    CallFrame* frame = nullptr;         ///< null for the chunk entry frame
    std::vector<Value>* collect = nullptr;  ///< non-null for a nested call
    std::uint32_t base = 0;
    std::uint32_t count = 0;  ///< kOpen for an open result list
    bool discard = false;
    Adjustment adjustment = Adjustment::none;
    bool iterator_triple = false;
};

/// One interpreter activation record.
struct CallFrame {
    const Prototype* proto = nullptr;
    const Program* program = nullptr;
    std::uint32_t proto_index = kNoParent;
    std::uint32_t pc = 0;
    std::uint32_t previous_hook_pc = kNoParent;
    bool tracing_instruction = false;
    std::vector<Value> slots{};
    std::vector<Value> varargs{};
    /// Slots captured by at least one closure and still open.
    std::unordered_map<std::uint32_t, std::shared_ptr<UpvalueCell>> open;
    /// Slots marked `TBC`, in ascending order. `__close` runs in reverse.
    std::vector<std::uint32_t> to_be_closed{};
    /// The closure value this frame is executing (kept as a GC root).
    Value closure{};
    /// Open result list produced by the previous CALL/VARARG with kOpen.
    std::vector<Value> open_values{};
    std::uint32_t open_base = 0;
    bool has_open = false;
    ResultSink sink{};
    /// Call-site span and a stable label for tracebacks.
    Span call_span{};
    std::string label{};
    diagnostic_detail::Name call_name{};
    /// True when this frame was entered from a native (C) call, so `error`'s
    /// level walking inserts a source-less level at that boundary.
    bool native_caller = false;
    /// True when the frame was entered by a tail call: Lua's `CIST_TAIL` marks
    /// the replacing frame, which `debug.getinfo` reports as `istailcall`.
    bool tail_call = false;
    bool returning_from_native_tail = false;
    bool closing_instruction = false;  ///< revisit an instruction after its closer returns
    bool unwinding = false;  ///< run remaining closers instead of executing bytecode
    /// Name the native call used to reach this frame when it was entered from a
    /// native (C) boundary. That boundary is one level of Lua's stack, and Lua
    /// takes its `name`/`namewhat` from the calling instruction, which is the
    /// same name this native call carried.
    diagnostic_detail::Name native_caller_name{};
    Value native_caller_function{};

    ~CallFrame() { close_from(0, true); }

    /// Read a slot, which is also the storage for any open upvalue.
    Value read_slot(std::uint32_t index) const {
        return index < slots.size() ? slots[index] : Value();
    }
    void write_slot(std::uint32_t index, Value value) {
        if (index < slots.size()) slots[index] = std::move(value);
    }
    /// Capture slot `index`: reuse the existing cell or create one.
    std::shared_ptr<UpvalueCell> capture(std::uint32_t index) {
        auto it = open.find(index);
        if (it != open.end()) return it->second;
        auto cell = std::make_shared<UpvalueCell>();
        if (index < slots.size()) cell->open_slot = &slots[index];
        open.emplace(index, cell);
        return cell;
    }
    /// Close open upvalues at or above `first`; cells survive with their value.
    void close_upvalues(std::uint32_t first, bool discard_slots = false) {
        for (auto it = open.begin(); it != open.end();) {
            if (it->first >= first) {
                it->second->close(discard_slots);
                it = open.erase(it);
            } else {
                ++it;
            }
        }
    }
    void close_from(std::uint32_t first, bool discard_slots = false) {
        close_upvalues(first, discard_slots);
        to_be_closed.erase(
            std::remove_if(to_be_closed.begin(), to_be_closed.end(),
                           [&](std::uint32_t slot) { return slot >= first; }),
            to_be_closed.end());
    }
    bool valid_pc() const noexcept { return proto != nullptr && pc < proto->code.size(); }
};

}  // namespace ccamr
