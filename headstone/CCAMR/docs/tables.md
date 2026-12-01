# Tables, metatables and metamethods

Status: **implemented and tested for completion phase 3** by the table/metamethod
task (`include/ccamr/table.hpp`, `include/ccamr/metamethod.hpp`,
`tests/table_test.cpp`). This layer is deliberately independent of `vm.hpp`,
`stdlib.hpp` and `object.hpp`: tables are a standalone value type and
metamethod dispatch runs through an abstract host. Nothing here claims full Lua
5.4 conformance; the gaps are listed below.

## Table storage (`table.hpp`)

`ccamr::Table` owns its entries in `std::vector<Value>`:

* **array part** – dense slots for keys `1 .. array_size()`;
* **hash part** – every other key, kept in insertion order.

`raw_get`/`raw_get_int`/`raw_set`/`raw_set_int`/`raw_has`/`raw_len` never
consult a metatable. `size()` counts non-nil values, `array_size()` and
`hash_size()` expose the two parts, `clear()` empties both, `reserve()` only
grows capacity, and `memory_bytes()` is an approximate accounting value.

### Key rules

Keys are normalised exactly like Lua's `luaH_newkey`:

* an integer key `i >= 1` in the dense range is an array slot;
* a float with an exact `lua_Integer` value becomes that integer, so `t[1]` and
  `t[1.0]` are the same slot, and `t[-0.0]` is `t[0]`;
* nil is not a valid key: reading returns nil, writing raises
  `table index is nil`;
* NaN is not a valid key: reading returns nil, writing raises
  `table index is NaN`;
* booleans, strings and objects compare with `raw_equal` (objects by identity,
  strings by bytes);
* non-integral floats and out-of-range floats stay float keys and live in the
  hash part.

Writing nil removes a key. Deleting an array slot leaves a nil hole in the
array part; the array extent is not shrunk.

### Array/hash transitions

Writing `i == array_size() + 1` extends the array by one slot and migrates hash
entries whose integer key is now inside the array. Any other integer key goes
to the hash part. A hashed key can therefore stay hashed while the array grows
around it; it migrates when the array reaches its index. This is simpler than
Lua's count-based `luaH_resize` heuristics but produces the same lookup
results; it can differ from Lua in array/hash placement and therefore in
`#` when the table has holes (Lua permits any border there).

### Length (`#`, raw)

`raw_len()` implements Lua's `luaH_getn` border search: if the last array slot
is nil it binary-searches the array, otherwise it probes the hash part with
exponential + binary search. With holes any border is legal, so the returned
number is a border, not necessarily the largest key. A sparse `t[1000] = 1` on
an empty table has raw length 0, matching Lua.

### Iteration

`next(key, out_key, out_value)` uses a deterministic order: array slots
`1 .. array_size()` ascending, then hash entries in insertion order. Lua
promises no order whatsoever; this order is an additive test/diagnostic
guarantee only. Updating an existing key preserves its position. Starting a
`next` traversal from a key that is not present raises `invalid key to
'next'`; erasing a hash entry during traversal likewise invalidates the
traversal (array-slot deletion is fine because the slot position remains).
`keys()` materialises the same order.

### Limits and accounting

`TableLimits` bounds `max_entries` (array + hash slots) and an approximate
`max_bytes` (slots plus string payloads). Both raise `ccamr::Error` with
`ErrorCategory::limit`. `diagnostic.hpp` is frozen to its wave-1 owner, so the
caps live in `TableLimits` rather than in new `Limits` fields; a state owner can
derive them from `Limits`/`StateOptions` when constructing tables. `Table` also
stores an opaque metatable `Value` (`metatable()` / `set_metatable()`), which is
raw storage only.

## Raw primitives

All primitives use raw access; none invokes a metamethod. Metamethod-aware
`table.*` library functions (for example `#` with `__len`) are the standard
library's job.

```cpp
using TableLessFn = bool (*)(const Value& a, const Value& b, void* user);
bool table_default_less(const Value& a, const Value& b, void* user = nullptr);

void        table_sort(Table&, TableLessFn, void* user = nullptr, Span = {});
void        table_sort(Table&, Span = {});
std::string table_concat(const Table&, std::string_view sep = {},
                         std::int64_t first = 1, std::int64_t last = -1, Span = {});
void        table_insert(Table&, std::int64_t pos, Value, Span = {});
void        table_insert(Table&, Value, Span = {});
Value       table_remove(Table&, std::int64_t pos = -1, Span = {});
void        table_move(Table& dst, std::int64_t from, std::int64_t to,
                       std::int64_t target, const Table* src = nullptr, Span = {});
Table       table_pack(const std::vector<Value>&, TableLimits = {});
std::vector<Value> table_unpack(const Table&, std::int64_t first = 1,
                                std::int64_t last = -1, Span = {});
```

* `last < 0` (and a negative `remove` position) means the raw border.
* `table_sort` reads `t[1..#t]`, sorts a copy and writes it back. Components
  must be pairwise comparable. The comparator must be a strict weak order;
  `less(x, x)` or `less(a, b) && less(b, a)` raises
  `invalid order function for sorting`, as does an adjacent inversion. The
  sort is **stable** (an additive guarantee; Lua does not document stability).
* `table_concat` accepts strings and numbers only and raises on anything else
  (`invalid value (at index N) in table for 'concat'`), with the result capped
  by `TableLimits::max_bytes`.
* `table_insert` accepts positions `1 .. #t+1`; `table_remove` follows Lua and
  also accepts `#t+1` (removes the old last element). `table_move` handles
  overlapping ranges in the Lua direction and checks destination wrap-around.
* `table_pack` adds the `"n"` field; `table_unpack` is capped by
  `TableLimits::max_entries`.

## Metamethods (`metamethod.hpp`)

`MetamethodHost` is the seam. Only `call` is pure; the defaults cover a host
whose tables are `ccamr::Table` values and which stores metatables in
`Table::metatable()`:

```cpp
struct MetamethodHost {
    virtual Value call(const Value& fn, std::span<const Value> args, Span) = 0;
    virtual Table* as_table(const Value&);              // nullptr if not a table
    virtual Value raw_metatable(const Value&);          // nil if none
    virtual bool raw_set_metatable(const Value&, const Value&);
    virtual bool is_callable(const Value&) const;       // function/Lua C function only
    virtual std::string object_identity(const Value&) const;
};
```

`is_callable` must mean "callable without metatables", i.e. an actual function.
It must **not** report true for a table with `__call`: `__index`/`__newindex`
only invoke the metamethod when its value is a function, otherwise they chain
through it. The real object model implements `as_table` from its kind tag and
embeds a `Table` in each table object.

`MetaEvent` is the complete Lua 5.4 inventory: `__index`, `__newindex`, the
arithmetic/bitwise events, `__unm`, `__bnot`, `__concat`, `__len`, `__eq`,
`__lt`, `__le`, `__call`, `__tostring`, `__name`, `__metatable`, `__pairs`, and
the hooks `__close`, `__gc`, `__mode`. CCAMR extends it with `__arrow` for `->`;
the [typing library](typing.md) also uses Lua's `__bor` and `__band` for type
terms. `metamethod_name(MetaEvent)` spells these events.

### Dispatch rules

| operation | entry point | rule |
|---|---|---|
| read | `metamethod_get(host,obj,key,where,max)` | raw hit first; then `__index` on the object. Function → `fn(obj,key)`; other value → repeat on it. Non-table without `__index` raises. |
| write | `metamethod_set(host,obj,key,value,...)` | existing raw key writes directly; missing key uses `__newindex` (function `fn(obj,key,val)` or chain). |
| arithmetic | `metamethod_arith(host,ArithOp,a,b,where)` | raw numeric/string-coercible path first (Lua does not call metamethods there); otherwise `__op` on `a`, then `b`, called with `(a,b)`. Unary op gets `(a,a)`. |
| bitwise | same | raw only when both operands are exact integers; no string coercion; otherwise metamethod, else `number has no integer representation` / operand error. |
| concat | `metamethod_concat` | raw for strings/numbers; else `__concat` on `a` then `b`, `(a,b)`. |
| length | `metamethod_len` | strings use byte length; tables/others use `__len`; a table's fallback is the raw border; other types without `__len` raise. |
| equality | `metamethod_equal` | raw equality first (same table pointer is equal without a call). `__eq` is consulted only for table/table or userdata/userdata pairs, and only after raw inequality. |
| order | `metamethod_less`, `metamethod_less_equal` | raw numbers/strings first. `<` uses `__lt` on `a` then `b` only. `<=` uses `__le` on `a` then `b`; if absent it evaluates `not (b < a)` using `__lt` on `b` then `a`. Lua 5.4 has no `__lt`→`__le` fallback. |
| call | `metamethod_call(host,value,span,where)` | raw-callable value is called directly; otherwise `__call` is called with the value prepended to the argument list. |
| tostring | `metamethod_tostring` | `__tostring` result must be a string; otherwise primitives use Lua formatting and objects use `object_identity`. |
| type name | `metamethod_type_name` | string `__name`, else `Value::type()`. |
| metatable | `metamethod_get_metatable` / `metamethod_set_metatable` | a non-nil `__metatable` field is returned by get and protects against set (set returns false; the caller raises `cannot change a protected metatable`). |
| pairs | `metamethod_pairs` | returns the raw `__pairs` value (or nil); the VM/base library performs `next` fallback and result packing. |

`__index`/`__newindex` and all lookup chains are bounded by
`metamethod_chain_limit` (2000, Lua's `MAXTAGLOOP`) and raise
`'__index' chain too long; possible loop` (likewise for `__newindex`) instead
of looping forever. Error text honours a string `__name`.

### Declared hooks

* `metamethod_raw(host, value, event)` – generic raw lookup, including
  `MetaEvent::gc`/`close`/`mode`; the GC should normally use this to enqueue
  finalizers instead of running them during collection.
* `metamethod_weak_mode(host, value) -> WeakMode { keys, values }` – reads a
  string `__mode` field (`k`, `v`; unknown characters ignored).
* `metamethod_gc(host, value)` – direct `__gc(value)` call; returns false when
  absent.
* `metamethod_close(host, value, error)` – direct `__close(value, error)` call;
  returns false when absent.

## Tested behaviour

`tests/table_test.cpp` covers array/hash growth and migration, integer/float
key unification, negative zero, NaN/nil key rejection, sparse and holed length
borders, deterministic iteration and invalid `next` keys, entry/memory limits,
`concat`/`insert`/`remove`/`move`/`sort` (including invalid comparator
detection) and `pack`/`unpack`, plus a stub `MetamethodHost` that proves
inheritance through `__index`, `__newindex` redirection and function calls,
`__metatable` protection, left-then-right lookup and operand order for every
binary family, unary duplicate operands, `__eq` raw-first/class rules,
`__lt`/`__le` fallbacks, `__len`, `__call` argument prepending, `__tostring`,
`__name` diagnostics, `__pairs`, and the `__gc`/`__close`/`__mode` hooks.

```sh
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    tests/table_test.cpp -o /tmp/table_test && /tmp/table_test
# table tests passed
```

## Gaps / not implemented here

* No linked runtime or object ownership: `Table` does not allocate `Object`s,
  does not own keys/values beyond its `Value`s, and GC integration (rooting,
  write barriers, weak clearing, finalizer order) belongs to `gc.hpp`.
* No standard-library registration (`table.insert` as a Lua function, argument
  checking, multiple results) and no VM opcode integration; this layer exposes
  primitives and dispatch entry points only.
* Userdata, functions and threads are opaque `Object*` values to this layer;
  only the host knows their type. `__eq` distinguishes table from non-table but
  cannot distinguish two different userdata classes without an object model.
* `table.concat`/`table.sort` use the raw border, not `__len`; the library
  wrapper must resolve `#` first if it wants Lua's exact behaviour.
* Deterministic iteration order and stable sort are intentional deviations
  from unspecified Lua behaviour; neither changes lookup semantics.
* Array/hash placement differs from Lua's resize heuristics (lookup results do
  not), so `#` can return a different valid border for tables with holes.
* Error message text is Lua-like but not byte-identical; source spans are
  propagated where callers pass one.
* No `__ipairs` (removed in Lua 5.4), no sandbox or capability claim.
