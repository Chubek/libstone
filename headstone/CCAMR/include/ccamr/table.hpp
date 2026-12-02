#pragma once
/// @file table.hpp
/// @implstring Lua 5.4 table storage: a dense array part for keys 1..n and an
/// insertion-ordered hash part for every other key. Keys are normalised the
/// way Lua normalises them: a float with an exact integer value becomes an
/// integer key, so t[1] and t[1.0] are the same slot; nil and NaN are never
/// valid keys (writing raises). Reading a nil or NaN key returns nil, as in
/// Lua. No metatables or __index/__newindex logic lives here: those are in
/// metamethod.hpp and always operate on raw primitives.
///
/// The table owns its entries with std::vector<Value>; it is a standalone
/// value type, not an `Object`. object.hpp (owner: object model task) embeds a
/// `Table` in its table object, and metamethod.hpp reaches tables through a
/// host interface so this header never includes object.hpp or vm.hpp.
///
/// Iteration order is deterministic but explicitly not part of the Lua
/// contract: array slots 1..array_size in ascending order, then hash entries in
/// insertion order. `next` reports that order so tests and diagnostics are
/// reproducible. Lua promises no order at all.
#include "diagnostic.hpp"
#include "value.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr {

/// @implstring Per-table allocation caps. `diagnostic.hpp` is frozen to its
/// wave-1 owner, so this header declares the effective caps explicitly rather
/// than adding fields to `Limits`. A host that owns a `Limits` may choose
/// values here from `Limits::locals`/`string_bytes`; the table itself only
/// enforces what it is given.
struct TableLimits {
    /// Maximum number of occupied array+hash slots.
    std::size_t max_entries = 1u << 20;
    /// Approximate ceiling on bytes retained by keys, values and slots.
    std::size_t max_bytes = 64u << 20;
};

/// One insertion-ordered hash slot; a nil value denotes a deleted entry.
struct TableEntry {
    Value key;
    Value value;
    std::weak_ptr<char> deleted_string{};

    void discard_dead_key_payload() noexcept {
        if (key.long_string_identity() != nullptr) {
            deleted_string = key.weak_long_string_identity();
            key = Value();
        }
    }

    bool matches_deleted_string(const Value& cursor) const noexcept {
        return key.is_nil() && cursor.long_string_identity() != nullptr &&
               deleted_string.lock().get() == cursor.long_string_identity();
    }
};

namespace table_detail {

/// Lua key normalisation: exact integral floats become integers. NaN and
/// infinities are rejected by float_to_integer and stay floats (then refused
/// by raw_set).
inline Value normalise_key(const Value& key) {
    if (const double* d = key.as_float()) {
        std::int64_t i = 0;
        if (float_to_integer(*d, i)) return Value(i);
    }
    return key;
}

/// Payload estimate beyond the Value already included in slot capacity.
inline std::size_t payload_bytes(const Value& v) noexcept {
    if (const std::string* s = v.as_string()) return s->capacity();
    return 0;
}

inline Error limit_error(Span where, const char* what) {
    return Error(where, what, ErrorCategory::limit);
}

}  // namespace table_detail

/// Non-owning write-barrier hook installed *by the heap* on a table it owns.
///
/// `context` is opaque to `Table`; the installed trampoline is free to record
/// the parent object and the heap. It is notified before every store that leaves
/// a non-nil value in the table, so a mutator cannot forget the barrier (see
/// docs/gc.md "root/barrier contract"). A standalone `Table` has an inactive
/// hook and behaves exactly as before. `Table` copies and moves deliberately do
/// **not** carry the hook: a copy is not the heap object's storage, so it must
/// not be allowed to mark the original table as dirty.
struct TableBarrier {
    void* context = nullptr;
    void (*on_store)(void* context, const Value& value) = nullptr;

    bool active() const noexcept { return on_store != nullptr; }
    void notify(const Value& value) const {
        if (on_store != nullptr) on_store(context, value);
    }
};

/// Lua table storage. Copyable and movable (an independent table), but the
/// internal write-barrier hook is heap-private and is not copied or moved.
class Table {
public:
    explicit Table(TableLimits limits = {}) : limits_(limits) {}

    Table(const Table& other)
        : limits_(other.limits_), metatable_(other.metatable_),
          array_(other.array_), hash_(other.hash_), count_(other.count_) {}
    Table& operator=(const Table& other) {
        if (this != &other) {
            limits_ = other.limits_;
            metatable_ = other.metatable_;
            array_ = other.array_;
            hash_ = other.hash_;
            count_ = other.count_;
            // `barrier_` intentionally untouched: see TableBarrier.
        }
        return *this;
    }
    Table(Table&& other) noexcept
        : limits_(other.limits_), metatable_(std::move(other.metatable_)),
          array_(std::move(other.array_)), hash_(std::move(other.hash_)),
          count_(other.count_) {
        other.limits_ = TableLimits{};
        other.metatable_ = Value();
        other.array_.clear();
        other.hash_.clear();
        other.count_ = 0;
    }
    Table& operator=(Table&& other) noexcept {
        if (this != &other) {
            limits_ = other.limits_;
            metatable_ = std::move(other.metatable_);
            array_ = std::move(other.array_);
            hash_ = std::move(other.hash_);
            count_ = other.count_;
            other.limits_ = TableLimits{};
            other.metatable_ = Value();
            other.array_.clear();
            other.hash_.clear();
            other.count_ = 0;
        }
        return *this;
    }

    /// Heap-private barrier hook. Not part of the Lua-visible table API; the
    /// `GcHeap` installs it when it allocates a table object and clears it when
    /// the object dies (the hook never outlives the table object).
    void set_barrier(TableBarrier barrier) noexcept { barrier_ = barrier; }
    const TableBarrier& barrier() const noexcept { return barrier_; }

    const TableLimits& limits() const noexcept { return limits_; }
    void set_limits(TableLimits limits) noexcept { limits_ = limits; }

    /// Attached metatable (nil or an `Object*` chosen by the host). Raw access
    /// only; `__metatable` protection is enforced by metamethod.hpp.
    const Value& metatable() const noexcept { return metatable_; }
    void set_metatable(Value mt) noexcept {
        metatable_ = std::move(mt);
        // Heap-private hook: lets the owning object apply Lua's `__gc` set-time
        // rule even when a caller installs the metatable through `Table`.
        if (metatable_hook_.on_set != nullptr)
            metatable_hook_.on_set(metatable_hook_.context, metatable_);
    }
    /// Heap-private metatable hook (see set_metatable). Not copied/moved.
    struct MetatableHook {
        void* context = nullptr;
        void (*on_set)(void* context, const Value& metatable) = nullptr;
    };
    void set_metatable_hook(MetatableHook hook) noexcept { metatable_hook_ = hook; }

    /// Dense array-part extent (keys 1..array_size()).
    std::size_t array_size() const noexcept { return array_.size(); }
    /// Number of hash-part entries; does not include array slots.
    std::size_t hash_size() const noexcept { return hash_.size(); }
    /// Number of keys whose current value is not nil.
    std::size_t size() const noexcept { return count_; }
    bool empty() const noexcept { return count_ == 0; }

    void clear() noexcept {
        array_.clear();
        hash_.clear();
        count_ = 0;
    }

    /// Reserve array and hash capacity without changing size()/raw_len().
    void reserve(std::size_t array_slots, std::size_t hash_slots) {
        array_.reserve(array_slots);
        hash_.reserve(hash_slots);
    }

    /// Byte estimate for memory accounting; recomputed on demand.
    std::size_t memory_bytes() const noexcept {
        std::size_t n = sizeof(Table) + array_.capacity() * sizeof(Value) +
                        hash_.capacity() * sizeof(TableEntry);
        for (const Value& v : array_) n += table_detail::payload_bytes(v);
        for (const TableEntry& e : hash_)
            n += table_detail::payload_bytes(e.key) + table_detail::payload_bytes(e.value);
        return n;
    }

    /// Raw read, no metamethods. A nil or NaN key reads as nil.
    /// Integer and float keys are unified; objects compare by identity.
    Value raw_get(const Value& key) const noexcept {
        const Value k = table_detail::normalise_key(key);
        if (const std::int64_t* i = k.as_integer()) return raw_get_int(*i);
        for (const TableEntry& e : hash_)
            if (raw_equal(e.key, k)) return e.value;
        return Value();
    }

    /// Borrow a non-nil string-keyed field without copying its payload.
    const Value* raw_field(std::string_view key) const noexcept {
        for (const TableEntry& e : hash_) {
            const std::string* s = e.key.as_string();
            if (s != nullptr && *s == key && !e.value.is_nil()) return &e.value;
        }
        return nullptr;
    }

    Value raw_get(std::string_view key) const noexcept {
        const Value* field = raw_field(key);
        return field == nullptr ? Value() : *field;
    }

    /// Raw read by integer key (index 1 is the first array slot).
    Value raw_get_int(std::int64_t index) const noexcept {
        if (index >= 1 && static_cast<std::uint64_t>(index) <= array_.size())
            return array_[static_cast<std::size_t>(index - 1)];
        const Value k(index);
        for (const TableEntry& e : hash_)
            if (raw_equal(e.key, k)) return e.value;
        return Value();
    }

    bool raw_has(const Value& key) const noexcept { return !raw_get(key).is_nil(); }
    bool raw_has_int(std::int64_t index) const noexcept {
        return !raw_get_int(index).is_nil();
    }

    /// Raw write. Raises `ccamr::Error` for a nil key ("table index is nil"),
    /// a NaN key ("table index is NaN") or when TableLimits is exceeded.
    /// Writing nil removes the key. Never consults metamethods. When a heap
    /// installed a barrier hook, every store that leaves a non-nil value also
    /// notifies it (automatic write barrier, docs/gc.md).
    void raw_set(const Value& key, Value value, Span where = {}) {
        const Value k = table_detail::normalise_key(key);
        if (k.is_nil()) throw Error(where, "table index is nil");
        if (const double* d = k.as_float())
            if (std::isnan(*d)) throw Error(where, "table index is NaN");
        // A heap can rescan both edges instead of tracing the new value
        // immediately (notably for weak tables).
        if (!value.is_nil()) notify_barrier(value);
        if (const std::int64_t* ip = k.as_integer()) {
            const std::int64_t index = *ip;
            if (index >= 1 &&
                static_cast<std::uint64_t>(index) <= array_.size()) {
                set_array_slot(static_cast<std::size_t>(index - 1), std::move(value));
                return;
            }
            // Extend the dense array only for the next contiguous index.
            if (index >= 1 && static_cast<std::uint64_t>(index) == array_.size() + 1 &&
                !value.is_nil()) {
                check_growth(1, where);
                array_.push_back(std::move(value));
                if (!array_.back().is_nil()) ++count_;
                migrate_from_hash(where);
                return;
            }
        }
        set_hash_entry(k, std::move(value), where);
    }

    /// Convenience for the common integer-indexed write.
    void raw_set_int(std::int64_t index, Value value, Span where = {}) {
        raw_set(Value(index), std::move(value), where);
    }

    /// Length operator `#` without metamethods: a border `n` with t[n] ~= nil
    /// and t[n+1] == nil (or n == 0 when t[1] is absent). With holes any border
    /// is valid and Lua does not promise the largest one.
    std::size_t raw_len(Span where = {}) const {
        if (!array_.empty() && array_.back().is_nil()) {
            std::size_t i = 0, j = array_.size();
            while (j - i > 1) {
                const std::size_t m = i + (j - i) / 2;
                if (array_[m - 1].is_nil()) j = m; else i = m;
            }
            return i;
        }
        std::size_t i = array_.size();
        std::size_t j = i + 1;
        // Bound the exponential probe so a huge sparse key cannot hang it.
        const std::size_t probe_cap = limits_.max_entries + 1;
        while (j <= probe_cap && !raw_get_int(static_cast<std::int64_t>(j)).is_nil()) {
            i = j;
            if (j > probe_cap / 2) break;
            j *= 2;
        }
        if (j <= i) j = i + 1;
        while (j - i > 1) {
            const std::size_t m = i + (j - i) / 2;
            if (raw_get_int(static_cast<std::int64_t>(m)).is_nil()) j = m; else i = m;
        }
        (void)where;
        return i;
    }

    /// Deterministic traversal. Pass a nil key to start; returns false at the
    /// end. A key whose hash entry was erased during traversal is invalid and
    /// raises, matching Lua's restriction on adding/replacing unknown keys.
    bool next(const Value& key, Value& out_key, Value& out_value, Span where = {}) const {
        const Value k = table_detail::normalise_key(key);
        std::size_t start = 0;
        if (!k.is_nil()) {
            if (const std::int64_t* ip = k.as_integer()) {
                const std::int64_t index = *ip;
                if (index >= 1 && static_cast<std::uint64_t>(index) <= array_.size()) {
                    start = static_cast<std::size_t>(index - 1) + 1;
                } else {
                    start = array_.size() + hash_position(k, where) + 1;
                }
            } else {
                start = array_.size() + hash_position(k, where) + 1;
            }
        }
        for (std::size_t i = start; i < array_.size(); ++i) {
            if (!array_[i].is_nil()) {
                out_key = Value(static_cast<std::int64_t>(i + 1));
                out_value = array_[i];
                return true;
            }
        }
        const std::size_t offset = start > array_.size() ? start - array_.size() : 0;
        for (std::size_t i = offset; i < hash_.size(); ++i) {
            if (!hash_[i].value.is_nil()) {
                out_key = hash_[i].key;
                out_value = hash_[i].value;
                return true;
            }
        }
        return false;
    }

    /// Materialise keys in traversal order (used by tests and diagnostics).
    std::vector<Value> keys() const {
        std::vector<Value> out;
        Value k, v;
        while (next(k, k, v)) out.push_back(k);
        return out;
    }

private:
    friend class GcHeap;

    void set_array_slot(std::size_t slot, Value value) {
        const bool was = !array_[slot].is_nil();
        const bool now = !value.is_nil();
        array_[slot] = std::move(value);
        if (was != now) count_ += now ? 1 : std::size_t(-1);
    }

    /// Called after validation and before a non-nil value is stored. The parent
    /// object is known to the heap-side hook (`context`); only the new child is
    /// passed. A standalone table has an inactive hook and pays one branch.
    void notify_barrier(const Value& child) const { barrier_.notify(child); }

    void check_growth(std::size_t extra_slots, Span where) const {
        if (array_.size() + hash_.size() + extra_slots > limits_.max_entries)
            throw table_detail::limit_error(where, "table has too many entries");
    }

    void set_hash_entry(const Value& key, Value value, Span where) {
        TableEntry* deleted = nullptr;
        for (TableEntry& e : hash_) {
            if (e.matches_deleted_string(key)) deleted = &e;
            if (!raw_equal(e.key, key)) continue;
            const bool was = !e.value.is_nil();
            const bool now = !value.is_nil();
            e.value = std::move(value);
            if (was != now) count_ += now ? 1 : std::size_t(-1);
            return;
        }
        if (value.is_nil()) return;  // removing an absent key
        if (deleted != nullptr) {
            deleted->key = key;
            deleted->deleted_string.reset();
            deleted->value = std::move(value);
            ++count_;
            return;
        }
        check_growth(1, where);
        if (memory_bytes() + sizeof(TableEntry) + table_detail::payload_bytes(key) +
                table_detail::payload_bytes(value) > limits_.max_bytes)
            throw table_detail::limit_error(where, "table memory limit exceeded");
        hash_.push_back(TableEntry{key, std::move(value)});
        ++count_;
    }

    /// Move hash entries whose integer key now belongs to the dense array.
    void migrate_from_hash(Span where) {
        for (std::size_t i = 0; i < hash_.size();) {
            const std::int64_t* ip = hash_[i].key.as_integer();
            if (ip != nullptr && *ip >= 1 &&
                static_cast<std::uint64_t>(*ip) <= array_.size()) {
                const std::size_t slot = static_cast<std::size_t>(*ip - 1);
                if (array_[slot].is_nil()) {
                    array_[slot] = std::move(hash_[i].value);
                } else if (!hash_[i].value.is_nil()) {
                    // The newest write already landed in the array slot; the
                    // hash copy is stale and must not be double-counted.
                    --count_;
                }
                hash_.erase(hash_.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            if (hash_[i].value.is_nil()) {
                hash_.erase(hash_.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            (void)where;
            ++i;
        }
    }

    std::size_t hash_position(const Value& key, Span where) const {
        std::size_t deleted = hash_.size();
        for (std::size_t i = 0; i < hash_.size(); ++i) {
            const Value& stored = hash_[i].key;
            if (raw_equal(stored, key)) return i;
            if (hash_[i].matches_deleted_string(key)) deleted = i;
        }
        if (deleted != hash_.size()) return deleted;
        throw Error(where, "invalid key to 'next'");
    }

    TableLimits limits_{};
    Value metatable_{};
    TableBarrier barrier_{};
    MetatableHook metatable_hook_{};
    std::vector<Value> array_;
    std::vector<TableEntry> hash_;
    std::size_t count_ = 0;
};

// ---------------------------------------------------------------------------
// Raw primitives needed by the standard library (no metamethods anywhere).
// ---------------------------------------------------------------------------

/// @implstring Comparator contract for table_sort: return true only when `a`
/// must appear before `b`. It must be a strict weak order: less(a, a) is
/// false, and less(a, b) and less(b, a) cannot both be true. An inconsistent
/// comparator raises "invalid order function for sorting". `user` is passed
/// through unchanged; the callback runs on the VM's thread and may throw
/// `ccamr::Error`.
using TableLessFn = bool (*)(const Value& a, const Value& b, void* user);

/// Default Lua `<`: numbers compare exactly (int/float mixed without double
/// rounding) and strings byte-wise. Incomparable values raise.
inline bool table_default_less(const Value& a, const Value& b, void* user = nullptr) {
    (void)user;
    return value_less(a, b);
}

namespace table_detail {

inline Error bad_order() {
    return Error(Span{}, "invalid order function for sorting");
}

/// Stable merge sort with consistency checks. Stable order is an additive
/// guarantee (Lua's ltablib sort is not documented as stable).
inline void merge_sort_values(std::vector<Value>& v, TableLessFn less, void* user) {
    const std::size_t n = v.size();
    for (const Value& x : v)
        if (less(x, x, user)) throw bad_order();
    std::vector<Value> buffer(n);
    for (std::size_t width = 1; width < n; width *= 2) {
        for (std::size_t lo = 0; lo < n; lo += 2 * width) {
            const std::size_t mid = std::min(lo + width, n);
            const std::size_t hi = std::min(lo + 2 * width, n);
            std::size_t a = lo, b = mid, out = lo;
            while (a < mid && b < hi) {
                const bool ab = less(v[a], v[b], user);
                const bool ba = less(v[b], v[a], user);
                if (ab && ba) throw bad_order();
                if (!ba) buffer[out++] = std::move(v[a++]);  // keep left first on ties
                else buffer[out++] = std::move(v[b++]);
            }
            while (a < mid) buffer[out++] = std::move(v[a++]);
            while (b < hi) buffer[out++] = std::move(v[b++]);
        }
        v.swap(buffer);
    }
    for (std::size_t i = 1; i < n; ++i)
        if (less(v[i], v[i - 1], user)) throw bad_order();
}

inline std::int64_t checked_index(std::int64_t i) {
    if (i <= 0) throw Error(Span{}, "index out of bounds");
    return i;
}

}  // namespace table_detail

/// Sort t[1..#t] with an explicit comparator. Values are read and written with
/// raw access; `#` is the raw border (metamethods are the caller's job).
inline void table_sort(Table& table, TableLessFn less, void* user = nullptr,
                       Span where = {}) {
    if (less == nullptr) throw Error(where, "comparator is null");
    const std::size_t n = table.raw_len(where);
    std::vector<Value> values;
    values.reserve(n);
    for (std::size_t i = 1; i <= n; ++i)
        values.push_back(table.raw_get_int(static_cast<std::int64_t>(i)));
    table_detail::merge_sort_values(values, less, user);
    for (std::size_t i = 1; i <= n; ++i)
        table.raw_set_int(static_cast<std::int64_t>(i), std::move(values[i - 1]), where);
}

/// Sort with Lua's default `<` order.
inline void table_sort(Table& table, Span where = {}) {
    table_sort(table, table_default_less, nullptr, where);
}

/// `table.concat(t [, sep [, i [, j]]])`. `last < 0` means the raw border.
/// Elements must be strings or numbers; the result is bounded by
/// TableLimits::max_bytes.
inline std::string table_concat(const Table& table, std::string_view sep = {},
                                std::int64_t first = 1, std::int64_t last = -1,
                                Span where = {}) {
    if (last < 0) last = static_cast<std::int64_t>(table.raw_len(where));
    std::string out;
    if (first > last) return out;
    if (first < 1) throw Error(where, "index out of bounds");
    for (std::int64_t i = first;; ++i) {
        const Value v = table.raw_get_int(i);
        if (v.is_string()) out += *v.as_string();
        else if (const std::int64_t* n = v.as_integer()) out += num2str(*n);
        else if (const double* d = v.as_float()) out += num2str(*d);
        else
            throw Error(where, "invalid value (at index " + num2str(i) +
                                   ") in table for 'concat'");
        if (out.size() > table.limits().max_bytes)
            throw Error(where, "table.concat result exceeds memory limit",
                        ErrorCategory::limit);
        if (i == last) break;
        out += sep;
    }
    return out;
}

/// `table.insert(t, pos, value)`: shift t[pos..#t] up by one. Position must be
/// in [1, #t+1]; anything else raises "position out of bounds".
inline void table_insert(Table& table, std::int64_t pos, Value value, Span where = {}) {
    const std::int64_t len = static_cast<std::int64_t>(table.raw_len(where));
    if (pos < 1 || pos > len + 1) throw Error(where, "position out of bounds");
    for (std::int64_t i = len; i >= pos; --i)
        table.raw_set_int(i + 1, table.raw_get_int(i), where);
    table.raw_set_int(pos, std::move(value), where);
}

/// `table.insert(t, value)`: append at #t+1.
inline void table_insert(Table& table, Value value, Span where = {}) {
    const std::int64_t len = static_cast<std::int64_t>(table.raw_len(where));
    table.raw_set_int(len + 1, std::move(value), where);
}

/// `table.remove(t [, pos])`. `pos < 0` means the raw border. Mirrors Lua,
/// including allowing pos == #t+1 (which removes the old last element and
/// returns nil).
inline Value table_remove(Table& table, std::int64_t pos = -1, Span where = {}) {
    const std::int64_t len = static_cast<std::int64_t>(table.raw_len(where));
    if (pos < 0) pos = len;
    if (pos != len && (pos < 1 || pos > len + 1))
        throw Error(where, "position out of bounds");
    const Value removed = table.raw_get_int(pos);
    for (std::int64_t i = pos; i < len; ++i)
        table.raw_set_int(i, table.raw_get_int(i + 1), where);
    table.raw_set_int(len < 1 ? 1 : len, Value(), where);
    return removed;
}

/// `table.move(a1, f, e, t [, a2])`: copy the inclusive range [f, e] of `src`
/// to `dst` starting at `t`. Overlap is handled in the Lua direction.
inline void table_move(Table& dst, std::int64_t from, std::int64_t to,
                       std::int64_t target, const Table* src = nullptr,
                       Span where = {}) {
    if (src == nullptr) src = &dst;
    if (from > to) return;  // empty range
    if (from < 1) throw Error(where, "too many elements to move");
    if (target < 1) throw Error(where, "destination wrap around");
    if (to - from > INT64_MAX - target)
        throw Error(where, "destination wrap around");
    const std::int64_t count = to - from + 1;
    if (&dst == src && target > from && target <= to) {
        for (std::int64_t i = count; i >= 1; --i)
            dst.raw_set_int(target + i - 1, src->raw_get_int(from + i - 1), where);
    } else {
        for (std::int64_t i = 0; i < count; ++i)
            dst.raw_set_int(target + i, src->raw_get_int(from + i), where);
    }
}

/// `table.pack(...)`: values 1..n plus the field "n" = n.
inline Table table_pack(const std::vector<Value>& values, TableLimits limits = {}) {
    Table out(limits);
    for (std::size_t i = 0; i < values.size(); ++i)
        out.raw_set_int(static_cast<std::int64_t>(i + 1), values[i]);
    out.raw_set(Value("n"), Value(static_cast<std::int64_t>(values.size())));
    return out;
}

/// `table.unpack(t [, i [, j]])`; `last < 0` means the raw border. The result
/// is bounded by TableLimits::max_entries.
inline std::vector<Value> table_unpack(const Table& table, std::int64_t first = 1,
                                       std::int64_t last = -1, Span where = {}) {
    if (last < 0) last = static_cast<std::int64_t>(table.raw_len(where));
    std::vector<Value> out;
    if (first > last) return out;
    if (first < 1) throw Error(where, "index out of bounds");
    const std::uint64_t count = static_cast<std::uint64_t>(last) -
                                static_cast<std::uint64_t>(first) + 1;
    if (count > table.limits().max_entries)
        throw Error(where, "too many results to unpack", ErrorCategory::limit);
    out.reserve(static_cast<std::size_t>(count));
    for (std::int64_t i = first;; ++i) {
        out.push_back(table.raw_get_int(i));
        if (i == last) break;
    }
    return out;
}

}  // namespace ccamr
