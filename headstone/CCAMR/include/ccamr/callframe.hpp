#pragma once
/// @file callframe.hpp
/// @implstring Explicit call frames for the reference interpreter. A frame owns
/// a fixed slot file (`Prototype::num_slots`), its varargs, its shared upvalue
/// cells and the destination where its results must be written in the caller.
/// Captured locals use cells: every write to an open slot is mirrored into the
/// cell, and while a slot is open reads come from the cell. Closing a scope
/// (`CLOSE`, `TBC` unwinding or frame return) simply drops the slot->cell map;
/// the cell keeps the last value and remains shared with every closure that
/// captured it. Frames are heap-owned so tail calls can reuse a frame and
/// coroutines can suspend without a host C stack. See docs/vm.md.
#include "bytecode.hpp"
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

/// One shared upvalue cell. Addresses are stable because cells are heap owned;
/// the interpreter registers `&value` as a GC root while the machine exists.
struct UpvalueCell {
    Value value{};
};

/// Interpreter-side prototype descriptor. `object.hpp` forward-declares this
/// type as the borrowed target of `FunctionObject::prototype`; completing it
/// here keeps a function value self-describing without a VM lookup table.
/// `bytecode` indexes `Program::functions`; `native` is non-null exactly for a
/// host function value.
struct FunctionPrototype {
    std::uint32_t bytecode = kNoParent;
    NativeFn native = nullptr;
    const char* name = nullptr;

    bool is_native() const noexcept { return native != nullptr; }
};

/// Where a returning frame writes its results. `count == kOpen` means "all
/// results must be kept in the caller's open list" (a tail of multi-results).
struct CallFrame;  // defined below
struct ResultSink {
    CallFrame* frame = nullptr;         ///< null for the chunk entry frame
    std::vector<Value>* collect = nullptr;  ///< non-null for a nested call
    std::uint32_t base = 0;
    std::uint32_t count = 0;  ///< kOpen for an open result list
    bool discard = false;
};

/// One interpreter activation record.
struct CallFrame {
    const Prototype* proto = nullptr;
    std::uint32_t proto_index = kNoParent;
    std::uint32_t pc = 0;
    std::vector<Value> slots{};
    std::vector<Value> varargs{};
    std::vector<std::shared_ptr<UpvalueCell>> upvalues{};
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
    /// True when this frame was entered from a native (C) call, so `error`'s
    /// level walking inserts a source-less level at that boundary.
    bool native_caller = false;

    /// Read a slot, honouring an open upvalue cell.
    Value read_slot(std::uint32_t index) const {
        auto it = open.find(index);
        if (it != open.end()) return it->second->value;
        return index < slots.size() ? slots[index] : Value();
    }
    /// Write a slot and mirror it into an open cell.
    void write_slot(std::uint32_t index, Value value) {
        if (index < slots.size()) slots[index] = value;
        auto it = open.find(index);
        if (it != open.end()) it->second->value = std::move(value);
    }
    /// Capture slot `index`: reuse the existing cell or create one.
    std::shared_ptr<UpvalueCell> capture(std::uint32_t index) {
        auto it = open.find(index);
        if (it != open.end()) return it->second;
        auto cell = std::make_shared<UpvalueCell>();
        cell->value = index < slots.size() ? slots[index] : Value();
        open.emplace(index, cell);
        return cell;
    }
    /// Close open upvalues at or above `first`; cells survive with their value.
    void close_from(std::uint32_t first) {
        for (auto it = open.begin(); it != open.end();) {
            if (it->first >= first)
                it = open.erase(it);
            else
                ++it;
        }
        to_be_closed.erase(
            std::remove_if(to_be_closed.begin(), to_be_closed.end(),
                           [&](std::uint32_t slot) { return slot >= first; }),
            to_be_closed.end());
    }
    bool valid_pc() const noexcept { return proto != nullptr && pc < proto->code.size(); }
};

}  // namespace ccamr
