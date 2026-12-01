/// @file gc_test.cpp
/// @implstring Deterministic object-model and garbage-collector tests. No VM:
/// every scenario drives GcHeap directly with explicit roots and barriers.
#include "ccamr/gc.hpp"
#include "ccamr/object.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,        \
                         __LINE__, #condition);                                 \
            ++failures;                                                         \
        }                                                                       \
    } while (0)

using ccamr::Error;
using ccamr::ErrorCategory;
using ccamr::GcHeap;
using ccamr::GcLimits;
using ccamr::GcRoot;
using ccamr::GcRootScope;
using ccamr::GcStringPin;
using ccamr::GcWeakHandle;
using ccamr::MetaEvent;
using ccamr::MetamethodHost;
using ccamr::Object;
using ccamr::ObjectKind;
using ccamr::Span;
using ccamr::TableObject;
using ccamr::UserdataObject;
using ccamr::Value;

/// Deterministic host used only to observe `__gc` calls. `__gc` values are the
/// string "finalize"; the host records the object argument in call order and
/// can optionally resurrect it into a host-owned root slot.
struct FinalizerHost final : MetamethodHost {
    /// Allocation order of each finalized object. Only sequences are retained:
    /// a bare Value to a collected object would dangle (see docs/gc.md).
    std::vector<std::uint64_t> finalized;
    Value* resurrection_slot = nullptr;

    Value call(const Value& fn, std::span<const Value> args, Span) override {
        const std::string* name = fn.as_string();
        if (name == nullptr || *name != "finalize")
            throw Error(Span{}, "unexpected metamethod call");
        if (!args.empty() && args[0].as_object() != nullptr) {
            finalized.push_back(args[0].as_object()->sequence());
            if (resurrection_slot != nullptr) *resurrection_slot = args[0];
        }
        return Value();
    }
    ccamr::Table* as_table(const Value& value) override { return ccamr::table_of(value); }
    Value raw_metatable(const Value& value) override {
        Object* object = value.as_object();
        return object == nullptr ? Value() : object->metatable();
    }
};

Value weak_table(GcHeap& heap, const char* mode) {
    TableObject* metatable = heap.allocate_table();
    metatable->table.raw_set(Value("__mode"), Value(mode));
    TableObject* table = heap.allocate_table();
    table->table.set_metatable(Value(metatable));
    return Value(table);
}

/// A userdata with a metatable whose __gc is the host-recognised marker.
Value finalizable_userdata(GcHeap& heap) {
    TableObject* metatable = heap.allocate_table();
    metatable->table.raw_set(Value("__gc"), Value("finalize"));
    UserdataObject* userdata = heap.allocate_userdata(sizeof(int));
    userdata->set_metatable(Value(metatable));
    return Value(userdata);
}


/// A table whose metatable has the host-recognised __gc marker; unlike
/// userdata a table can hold references, so it can reach other finalizables.
Value finalizable_table(GcHeap& heap) {
    TableObject* metatable = heap.allocate_table();
    metatable->table.raw_set(Value("__gc"), Value("finalize"));
    TableObject* table = heap.allocate_table();
    table->table.set_metatable(Value(metatable));
    return Value(table);
}

void test_object_views() {
    GcHeap heap;
    Value table = heap.make_table();
    Value function = heap.make_function();
    Value userdata = heap.make_userdata(16);
    Value thread = heap.make_thread(nullptr);
    CHECK(std::strcmp(table.type(), "table") == 0);
    CHECK(std::strcmp(function.type(), "function") == 0);
    CHECK(std::strcmp(userdata.type(), "userdata") == 0);
    CHECK(std::strcmp(thread.type(), "thread") == 0);
    CHECK(ccamr::is_table(table));
    CHECK(ccamr::is_function(function));
    CHECK(ccamr::is_userdata(userdata));
    CHECK(ccamr::is_thread(thread));
    CHECK(ccamr::as_table_object(table) != nullptr);
    CHECK(ccamr::table_of(table) == &ccamr::as_table_object(table)->table);
    CHECK(!ccamr::is_table(function));
    CHECK(ccamr::as_userdata_object(userdata)->size() == 16);
    CHECK(ccamr::as_userdata_object(userdata)->as<int>() != nullptr);
    struct Big { char bytes[32]; };
    CHECK(ccamr::as_userdata_object(userdata)->as<Big>() == nullptr);
    CHECK(ccamr::as_thread_object(thread)->coroutine == nullptr);
    CHECK(table.as_object()->kind() == ObjectKind::table);
    CHECK(Value().type()[0] == 'n');
}

void test_reachable_retention() {
    GcHeap heap;
    Value root = heap.make_table();
    TableObject* a = ccamr::as_table_object(root);
    Value child = heap.make_table();
    a->table.raw_set(Value(1), child);
    a->table.raw_set(Value("mt"), heap.make_table());
    ccamr::GcRoot hold(heap, root);
    heap.collect();
    CHECK(heap.object_count() == 3);
    CHECK(!ccamr::as_table_object(root)->table.raw_get(Value(1)).is_nil());
    CHECK(heap.stats().collections == 1);
}

void test_cycle_collection() {
    GcHeap heap;
    Value a = heap.make_table();
    Value b = heap.make_table();
    ccamr::as_table_object(a)->table.raw_set(Value(1), b);
    ccamr::as_table_object(b)->table.raw_set(Value(1), a);
    heap.collect();
    CHECK(heap.object_count() == 0);
    CHECK(heap.stats().objects_freed == 2);
    CHECK(heap.bytes_used() == 0);

    // Self-cycle, rooted: retained.
    Value self = heap.make_table();
    ccamr::as_table_object(self)->table.raw_set(Value(1), self);
    ccamr::GcRoot hold(heap, self);
    heap.collect();
    CHECK(heap.object_count() == 1);
}

void test_weak_values() {
    GcHeap heap;
    Value weak = weak_table(heap, "v");
    GcRoot hold(heap, weak);
    Value victim = heap.make_table();
    ccamr::as_table_object(weak)->table.raw_set(Value(1), victim);
    CHECK(!ccamr::as_table_object(weak)->table.raw_get(Value(1)).is_nil());
    heap.collect();
    CHECK(ccamr::as_table_object(weak)->table.raw_get(Value(1)).is_nil());
    CHECK(heap.object_count() == 2);  // weak table + its metatable
    CHECK(heap.stats().weak_entries_cleared == 1);
}

void test_weak_keys() {
    GcHeap heap;
    Value weak = weak_table(heap, "k");
    GcRoot hold(heap, weak);
    Value key = heap.make_table();
    ccamr::as_table_object(weak)->table.raw_set(key, Value(42));
    heap.collect();
    CHECK(ccamr::as_table_object(weak)->table.raw_get(key).is_nil());
    CHECK(heap.object_count() == 2);
}

void test_weak_both() {
    GcHeap heap;
    Value weak = weak_table(heap, "kv");
    GcRoot hold(heap, weak);
    Value key = heap.make_table();
    Value value = heap.make_userdata(4);
    ccamr::as_table_object(weak)->table.raw_set(key, value);
    heap.collect();
    CHECK(ccamr::as_table_object(weak)->table.raw_get(key).is_nil());
    CHECK(heap.object_count() == 2);
}

void test_mutated_weak_table_during_marking() {
    GcHeap heap;
    GcRoot weak(heap, weak_table(heap, "kv"));
    GcRoot strong(heap, heap.make_table());
    const Value key = heap.make_table();
    const Value victim = heap.make_table();
    const Value retain_key = heap.make_table();
    GcWeakHandle weak_key(heap, key);
    GcWeakHandle weak_value(heap, victim);
    GcWeakHandle strong_key(heap, retain_key);
    heap.step(0);
    for (int i = 0; i < 10 && !weak.value().as_object()->marked(); ++i) heap.step(1);
    CHECK(weak.value().as_object()->marked() && strong.value().as_object()->marked());
    ccamr::table_of(weak.value())->raw_set(key, victim);
    ccamr::table_of(strong.value())->raw_set(retain_key, Value(true));
    heap.finish();
    CHECK(weak_key.expired() && weak_value.expired());
    CHECK(!strong_key.expired());
}

void test_nursery_collects_only_young_objects() {
    GcHeap heap;
    GcRoot strong(heap, heap.make_table());
    GcRoot weak(heap, weak_table(heap, "v"));
    GcRoot old(heap, heap.make_table());
    GcWeakHandle old_handle(heap, old.value());
    ccamr::table_of(weak.value())->raw_set(Value(1), old.value());
    heap.set_mode(ccamr::GcMode::generational);
    old.set(Value());

    GcWeakHandle young(heap, heap.make_table());
    ccamr::table_of(weak.value())->raw_set(Value(2), young.value());
    GcWeakHandle child(heap, heap.make_table());
    ccamr::table_of(strong.value())->raw_set(Value(1), child.value());
    CHECK(!heap.control_step(0));
    CHECK(heap.stats().minor_collections == 1);
    CHECK(heap.stats().sweep_work == 2);
    CHECK(!old_handle.expired() && young.expired() && !child.expired());

    // Two nursery survivals promote the reachable object.
    heap.control_step(0);
    ccamr::table_of(strong.value())->raw_set(Value(1), Value());
    heap.control_step(0);
    CHECK(!child.expired());
    heap.collect();
    CHECK(child.expired() && old_handle.expired());
    CHECK(ccamr::table_of(weak.value())->empty());

    GcRoot major_victim(heap, heap.make_table());
    GcWeakHandle major_handle(heap, major_victim.value());
    heap.collect();
    major_victim.set(Value());
    heap.set_generational_tuning(1, 4);
    heap.make_userdata(4096);
    const std::size_t minors = heap.stats().minor_collections;
    heap.control_step(1024);
    CHECK(major_handle.expired());
    CHECK(heap.stats().minor_collections == minors);
}

void test_ephemeron() {
    // A weak-key table keeps its value only while the key is reachable.
    GcHeap heap;
    Value weak = weak_table(heap, "k");
    GcRoot hold_weak(heap, weak);
    Value key = heap.make_table();
    Value value = heap.make_table();
    GcRoot hold_key(heap, key);
    ccamr::as_table_object(weak)->table.raw_set(key, value);
    heap.collect();
    CHECK(!ccamr::as_table_object(weak)->table.raw_get(key).is_nil());
    CHECK(heap.object_count() == 4);  // weak + mt + key + value
    // Drop the only strong reference to the key: next cycle clears the entry and
    // the value becomes unreachable.
    hold_key.set(Value());
    heap.collect();
    CHECK(ccamr::as_table_object(weak)->table.raw_get(key).is_nil());
    CHECK(heap.object_count() == 2);
}

void test_ephemeron_chain() {
    // Ephemeron values can themselves be keys of other ephemerons: the fixpoint
    // must iterate, not stop after one pass.
    GcHeap heap;
    Value first = weak_table(heap, "k");
    Value second = weak_table(heap, "k");
    GcRoot hold_first(heap, first);
    GcRoot hold_second(heap, second);
    Value key = heap.make_table();
    Value middle = heap.make_table();
    Value leaf = heap.make_table();
    GcRoot hold_key(heap, key);
    ccamr::as_table_object(first)->table.raw_set(key, middle);
    ccamr::as_table_object(second)->table.raw_set(middle, leaf);
    heap.collect();
    CHECK(!ccamr::as_table_object(first)->table.raw_get(key).is_nil());
    CHECK(!ccamr::as_table_object(second)->table.raw_get(middle).is_nil());
    hold_key.set(Value());
    heap.collect();
    CHECK(ccamr::as_table_object(first)->table.raw_get(key).is_nil());
    CHECK(ccamr::as_table_object(second)->table.raw_get(middle).is_nil());
    CHECK(heap.object_count() == 4);  // two weak tables + their metatables
}

void test_function_upvalues() {
    GcHeap heap;
    Value closure = heap.make_function();
    ccamr::as_function_object(closure)->upvalues.push_back(heap.make_table());
    GcRoot hold(heap, closure);
    heap.collect();
    CHECK(heap.object_count() == 2);
    hold.set(Value());
    heap.collect();
    CHECK(heap.object_count() == 0);
}


void test_finalizer_order_and_once() {
    GcHeap heap;
    FinalizerHost host;
    heap.set_metamethod_host(&host);
    Value first = finalizable_userdata(heap);
    Value second = finalizable_userdata(heap);
    Value third = finalizable_userdata(heap);
    heap.collect();
    CHECK(host.finalized.size() == 3);
    // Draining is LIFO (reverse enqueue order), a documented determinism rule.
    CHECK(host.finalized[0] == third.as_object()->sequence());
    CHECK(host.finalized[1] == second.as_object()->sequence());
    CHECK(host.finalized[2] == first.as_object()->sequence());
    CHECK(heap.stats().finalizers_run == 3);
    CHECK(heap.pending_finalizer_count() == 0);
    // Resurrected for the finalizer, so they survive the cycle that ran it.
    CHECK(heap.object_count() == 6);  // 3 userdata + 3 metatables
    heap.collect();
    CHECK(heap.object_count() == 0);
    CHECK(host.finalized.size() == 3);  // at most once
    CHECK(heap.stats().finalizers_run == 3);
}


void test_finalizer_candidates_are_chosen_together() {
    GcHeap heap;
    FinalizerHost host;
    heap.set_metamethod_host(&host);
    Value outer = finalizable_table(heap);
    Value inner = finalizable_userdata(heap);
    ccamr::as_table_object(outer)->table.raw_set(Value(1), inner);
    const std::uint64_t outer_sequence = outer.as_object()->sequence();
    const std::uint64_t inner_sequence = inner.as_object()->sequence();
    heap.collect();
    // Both were unreachable before the collector rescued the finalizer graph.
    CHECK(host.finalized.size() == 2);
    CHECK(host.finalized[0] == inner_sequence);
    CHECK(host.finalized[1] == outer_sequence);
}

void test_finalizer_without_host_stays_pending() {
    GcHeap heap;
    Value object = finalizable_userdata(heap);
    (void)object;
    heap.collect();
    CHECK(heap.has_pending_finalizers());
    CHECK(heap.object_count() == 2);
    FinalizerHost host;
    CHECK(heap.run_finalizers(host) == 1);
    CHECK(host.finalized.size() == 1);
    CHECK(!heap.has_pending_finalizers());
}

void test_close_finalizes_pending_before_reachable() {
    GcHeap heap;
    FinalizerHost host;
    const auto pending = finalizable_userdata(heap).as_object()->sequence();
    GcRoot older(heap, finalizable_table(heap));
    GcRoot newer(heap, finalizable_userdata(heap));
    heap.collect();
    CHECK(heap.pending_finalizer_count() == 1);
    heap.step(1);  // close need not finish a partially traced collection
    heap.finalize_at_close(host);
    heap.finalize_at_close(host);
    const std::vector<std::uint64_t> expected{
        pending, newer.value().as_object()->sequence(), older.value().as_object()->sequence()
    };
    CHECK(host.finalized == expected);
}

void test_finalizer_resurrection() {
    GcHeap heap;
    FinalizerHost host;
    heap.set_metamethod_host(&host);
    GcRoot saved(heap, Value());
    host.resurrection_slot = &saved.value();
    Value object = finalizable_userdata(heap);
    heap.collect();
    CHECK(saved.value().as_object() == object.as_object());
    CHECK(host.finalized.size() == 1);
    // The finalizer stored the object in a root: it must survive and must not
    // be finalized a second time.
    heap.collect();
    CHECK(saved.value().as_object() == object.as_object());
    CHECK(host.finalized.size() == 1);
    saved.set(Value());
    heap.collect();
    CHECK(heap.object_count() == 0);
    CHECK(host.finalized.size() == 1);
}

void test_write_barrier_incremental() {
    GcHeap heap;
    Value weak = weak_table(heap, "v");
    GcRoot hold_weak(heap, weak);
    Value parent = heap.make_table();
    GcRoot hold_parent(heap, parent);
    Value child = heap.make_table();
    ccamr::as_table_object(weak)->table.raw_set(Value(1), child);
    CHECK(heap.step(0));  // start incremental marking
    for (int i = 0; i < 64 && !parent.as_object()->marked(); ++i) heap.step(1);
    CHECK(parent.as_object()->marked());
    // Mutator stores the only strong reference after the parent was marked.
    ccamr::as_table_object(parent)->table.raw_set(Value(1), child);
    ccamr::gc_write_barrier(heap, parent, child);
    for (int i = 0; i < 256 && heap.collecting(); ++i) heap.step(1);
    CHECK(!heap.collecting());
    CHECK(!ccamr::as_table_object(weak)->table.raw_get(Value(1)).is_nil());
    CHECK(heap.object_count() == 4);  // weak + mt + parent + child
    ccamr::as_table_object(parent)->table.raw_set(Value(1), Value());
    heap.collect();
    CHECK(heap.object_count() == 3);
}

void test_automatic_table_barrier() {
    // The heap installs the barrier on every table it owns, so a plain
    // `Table::raw_set` during incremental marking must keep the child alive
    // without the mutator calling gc_write_barrier.
    GcHeap heap;
    Value weak = weak_table(heap, "v");
    GcRoot hold_weak(heap, weak);
    Value parent = heap.make_table();
    GcRoot hold_parent(heap, parent);
    Value child = heap.make_table();
    ccamr::as_table_object(weak)->table.raw_set(Value(1), child);
    CHECK(heap.step(0));
    for (int i = 0; i < 64 && !parent.as_object()->marked(); ++i) heap.step(1);
    CHECK(parent.as_object()->marked());
    // No explicit barrier call anywhere: the store itself shades the child.
    ccamr::as_table_object(parent)->table.raw_set(Value(1), child);
    for (int i = 0; i < 512 && heap.collecting(); ++i) heap.step(1);
    CHECK(!heap.collecting());
    CHECK(!ccamr::as_table_object(weak)->table.raw_get(Value(1)).is_nil());
    CHECK(heap.object_count() == 4);
    // Array extension and the table.* helpers go through the same hook.
    Value other = heap.make_table();
    ccamr::as_table_object(parent)->table.raw_set_int(2, other);
    ccamr::table_insert(ccamr::as_table_object(parent)->table, other);
    heap.collect();
    CHECK(heap.object_count() == 5);
    // The metamethod-aware store path ends in `Table::raw_set`, so it is
    // barriered too (no `__newindex` here: a plain raw assignment).
    FinalizerHost host;
    Value target = heap.make_table();
    GcRoot hold_target(heap, target);
    Value late_child = heap.make_table();
    CHECK(heap.step(0));
    for (int i = 0; i < 64 && !target.as_object()->marked(); ++i) heap.step(1);
    ccamr::metamethod_set(host, target, Value("k"), late_child);
    for (int i = 0; i < 512 && heap.collecting(); ++i) heap.step(1);
    CHECK(!heap.collecting());
    CHECK(!ccamr::as_table_object(target)->table.raw_get(Value("k")).is_nil());
    // Standalone tables (never owned by a heap) have no hook and stay cheap.
    ccamr::Table bare;
    bare.raw_set(Value(1), Value(2));
    CHECK(!bare.barrier().active());
    CHECK(bare.raw_get_int(1).as_integer() != nullptr);
}

void test_root_scopes() {
    // Simulated VM frames / coroutine stacks: ranges are traced without
    // registering each slot individually.
    GcHeap heap;
    std::vector<Value> frame = {heap.make_table(), heap.make_table()};
    {
        GcRootScope scope(heap, frame.data(), frame.size());
        CHECK(scope.depth() == 1);
        CHECK(heap.root_range_count() == 1);
        CHECK(heap.rooted_slots() == 2);
        heap.collect();
        CHECK(heap.object_count() == 2);
        // A stack growth re-points the range instead of leaking the old one.
        frame.push_back(heap.make_table());
        scope.set(frame);
        CHECK(heap.rooted_slots() == 3);
        heap.collect();
        CHECK(heap.object_count() == 3);
        // Nested frame range.
        std::vector<Value> inner = {heap.make_table()};
        const auto id = scope.push(inner.data(), inner.size());
        CHECK(heap.root_range_count() == 2);
        heap.collect();
        CHECK(heap.object_count() == 4);
        CHECK(scope.pop(id));  // out-of-order release is allowed
        CHECK(!scope.pop(id));
        heap.collect();
        CHECK(heap.object_count() == 3);
    }
    CHECK(heap.root_range_count() == 0);
    CHECK(heap.rooted_slots() == 0);
    frame.clear();
    heap.collect();
    CHECK(heap.object_count() == 0);

    // Two "coroutines" whose stacks are traced concurrently, released in a
    // different order than they were created.
    std::vector<Value> stack_a = {heap.make_table()};
    std::vector<Value> stack_b = {heap.make_table(), heap.make_table()};
    const auto a = heap.push_root_range(stack_a.data(), stack_a.size());
    const auto b = heap.push_root_range(stack_b.data(), stack_b.size());
    heap.collect();
    CHECK(heap.object_count() == 3);
    CHECK(heap.pop_root_range(b));
    heap.collect();
    CHECK(heap.object_count() == 1);
    CHECK(heap.pop_root_range(a));
    heap.collect();
    CHECK(heap.object_count() == 0);

    // The range budget is explicit.
    GcLimits limits;
    limits.max_root_ranges = 1;
    GcHeap bounded(limits);
    std::vector<Value> slots(1);
    GcRootScope scope(bounded, slots.data(), slots.size());
    bool threw = false;
    try {
        bounded.push_root_range(slots.data(), slots.size());
    } catch (const Error& error) {
        threw = error.category() == ErrorCategory::limit;
    }
    CHECK(threw);
}

void test_incremental_sweep() {
    // Sweeping is incremental: object_count() only ever shrinks while the sweep
    // advances and stays exact when the cycle completes.
    GcHeap heap;
    Value keep = heap.make_table();
    GcRoot hold(heap, keep);
    const std::size_t live = 1;
    for (int i = 0; i < 40; ++i) (void)heap.make_userdata(16);
    CHECK(heap.object_count() == 41);
    std::size_t seen = heap.object_count();
    bool saw_sweeping = false;
    std::size_t steps = 0;
    CHECK(heap.step(0));
    while (heap.collecting() && steps < 10000) {
        heap.step(4);
        ++steps;
        if (heap.sweeping()) {
            saw_sweeping = true;
            CHECK(heap.object_count() <= seen);  // monotone, never resurrects
            seen = heap.object_count();
        }
    }
    CHECK(saw_sweeping);
    CHECK(!heap.collecting());
    CHECK(heap.object_count() == live);
    CHECK(heap.stats().collections == 1);
    CHECK(heap.stats().sweep_work == 41);
    CHECK(heap.stats().objects_freed == 40);
    // Allocation during the sweep must survive the running cycle.
    CHECK(heap.step(2));  // start a new cycle; only `keep` is live
    Value created = heap.make_table();
    for (int i = 0; i < 512 && heap.collecting(); ++i) heap.step(2);
    CHECK(!heap.collecting());
    CHECK(heap.object_count() == 2);
    CHECK(created.as_object()->sequence() != 0);
}

void test_string_policy_and_collection() {
    GcHeap heap;
    CHECK(heap.string_intern_policy() == ccamr::StringInternPolicy::retained);
    const std::string* kept = heap.intern("stable");
    CHECK(kept != nullptr);
    heap.collect();
    CHECK(heap.intern("stable") == kept);  // retained policy: never collected
    CHECK(heap.stats().strings_collected == 0);

    heap.set_string_intern_policy(ccamr::StringInternPolicy::collected);
    const std::string* unpinned = heap.intern("temporary");
    CHECK(unpinned != nullptr);
    CHECK(heap.interned_count() == 2);
    {
        GcStringPin pin(heap, "pinned");
        CHECK(static_cast<bool>(pin));
        CHECK(*pin == "pinned");
        CHECK(heap.interned_pins() == 1);
        heap.collect();
        // The unpinned entry is gone ("temporary"), the pinned one survives.
        CHECK(heap.interned_count() == 1);
        CHECK(heap.interned_bytes() == 6);
        CHECK(heap.stats().strings_collected >= 1);
        CHECK(heap.intern("pinned") == pin.get());
        CHECK(heap.interned_count() == 1);
    }
    CHECK(heap.interned_pins() == 0);
    heap.collect();
    CHECK(heap.interned_count() == 0);  // unpinned pin target is collected
    heap.set_string_intern_policy(ccamr::StringInternPolicy::disabled);
    CHECK(heap.intern("stable") == nullptr);
    CHECK(heap.interned_count() == 0);
    CHECK(heap.interned_bytes() == 0);
}

void test_weak_handles() {
    GcHeap heap;
    Value first = heap.make_table();
    Value second = heap.make_table();
    GcWeakHandle handle(heap, first);
    CHECK(handle.get() == first.as_object());
    CHECK(!handle.expired());
    CHECK(handle.value().as_object() == first.as_object());
    CHECK(heap.weak_handle_count() == 1);
    {
        GcWeakHandle other(heap, second);
        CHECK(heap.weak_handle_count() == 2);
        heap.collect();
        CHECK(handle.get() == nullptr);   // unreachable: swept
        CHECK(other.get() == nullptr);
        CHECK(handle.expired());
    }
    CHECK(heap.weak_handle_count() == 1);

    // Rooted object survives; handle keeps observing it, no reference count.
    Value rooted = heap.make_table();
    GcRoot hold(heap, rooted);
    handle.reset(heap, rooted);
    heap.collect();
    CHECK(handle.get() == rooted.as_object());
    CHECK(heap.object_count() == 1);
    hold.set(Value());
    heap.collect();
    CHECK(handle.get() == nullptr);
    // Moving a handle re-registers its slot.
    GcWeakHandle moved(std::move(handle));
    CHECK(moved.expired());

    // A handle that outlives its heap reads as expired instead of dangling.
    GcWeakHandle survivor;
    {
        GcHeap short_lived;
        Value value = short_lived.make_table();
        survivor.reset(short_lived, value);
        CHECK(!survivor.expired());
    }
    CHECK(survivor.expired());
    CHECK(survivor.get() == nullptr);
    CHECK(survivor.heap() == nullptr);

    // Userdata handles (including the file-handle payloads from task-3) are
    // ordinary objects: an unrooted one expires exactly like a table.
    {
        Value userdata = heap.make_userdata(64);
        GcWeakHandle userdata_handle(heap, userdata);
        CHECK(!userdata_handle.expired());
        CHECK(userdata_handle.get() == userdata.as_object());
        heap.collect();
        CHECK(userdata_handle.expired());
    }

    GcLimits limits;
    limits.max_weak_handles = 1;
    GcHeap bounded(limits);
    Value a = bounded.make_table();
    Value b = bounded.make_table();
    GcWeakHandle one(bounded, a);
    bool threw = false;
    try {
        GcWeakHandle two(bounded, b);
    } catch (const Error& error) {
        threw = error.category() == ErrorCategory::limit;
    }
    CHECK(threw);
}

/// Minimal state stand-in documenting the integration seam: the templated
/// `gc_control` reaches the heap through `gc_heap_of(state)` found by ADL.
struct FakeState {
    GcHeap heap;
};

GcHeap& gc_heap_of(FakeState& state) { return state.heap; }
const GcHeap& gc_heap_of(const FakeState& state) { return state.heap; }

void test_gc_control() {
    FakeState state;
    GcHeap& heap = state.heap;
    std::vector<Value> no_args;
    Value count = ccamr::gc_control(state, "count", no_args, Span{});
    CHECK(count.as_float() != nullptr);
    CHECK(*count.as_float() == 0.0);
    CHECK(ccamr::gc_control(state, "isrunning", no_args, Span{}).truthy());
    CHECK(!ccamr::gc_control(state, "stop", no_args, Span{}).is_nil());
    CHECK(!heap.running());
    CHECK(!ccamr::gc_control(state, "isrunning", no_args, Span{}).truthy());
    CHECK(!ccamr::gc_control(state, "restart", no_args, Span{}).is_nil());
    CHECK(heap.running());

    // collect
    (void)heap.make_userdata(32);
    count = ccamr::gc_control(state, "count", no_args, Span{});
    CHECK(*count.as_float() > 0.0);
    CHECK(ccamr::gc_control(state, "collect", no_args, Span{}).as_integer() != nullptr);
    CHECK(heap.object_count() == 0);
    CHECK(*ccamr::gc_control(state, "count", no_args, Span{}).as_float() == 0.0);

    // step returns true once the cycle finished
    Value keep = heap.make_table();
    GcRoot hold(heap, keep);
    for (int i = 0; i < 8; ++i) (void)heap.make_userdata(8);
    std::vector<Value> step_args{Value(static_cast<std::int64_t>(1))};
    bool finished = false;
    for (int i = 0; i < 1000 && !finished; ++i)
        finished = ccamr::gc_control(state, "step", step_args, Span{}).truthy();
    CHECK(finished);
    CHECK(heap.object_count() == 1);

    // Automatic-policy tuning is real: the setters change the safepoint trigger
    // and the per-safepoint work budget and return the previous value.
    CHECK(heap.set_pause(150) == 200);
    CHECK(heap.pause() == 150);
    CHECK(heap.set_stepmul(300) == 100);
    CHECK(heap.stepmul() == 300);
    CHECK(heap.set_stepsize(7) == 13);
    CHECK(heap.stepsize() == 7);
    std::vector<Value> tune{Value(static_cast<std::int64_t>(250)),
                            Value(static_cast<std::int64_t>(400)),
                            Value(static_cast<std::int64_t>(9))};
    CHECK(ccamr::raw_equal(ccamr::gc_control(state, "incremental", tune, Span{}),
                           Value("incremental")));
    CHECK(heap.pause() == 248);
    CHECK(heap.stepmul() == 400);
    CHECK(heap.stepsize() == 9);
    // Zero means "leave that knob alone", exactly as in Lua 5.4.
    std::vector<Value> zero{Value(static_cast<std::int64_t>(0))};
    CHECK(ccamr::raw_equal(ccamr::gc_control(state, "incremental", zero, Span{}),
                           Value("incremental")));
    CHECK(heap.pause() == 248);

    CHECK(ccamr::raw_equal(ccamr::gc_control(state, "generational", no_args, Span{}),
                           Value("incremental")));
    CHECK(heap.mode() == ccamr::GcMode::generational);
    CHECK(ccamr::raw_equal(ccamr::gc_control(state, "incremental", no_args, Span{}),
                           Value("generational")));
    bool invalid = false;
    try {
        (void)ccamr::gc_control(state, "definitely-not-an-option", no_args, Span{});
    } catch (const Error& error) {
        invalid = std::string(error.what()).find("invalid option") != std::string::npos;
    }
    CHECK(invalid);
    const FakeState& view = state;
    CHECK(gc_heap_of(view).object_count() == heap.object_count());
    // Collecting while stopped is explicit control and still allowed.
    heap.set_stopped(true);
    CHECK(ccamr::gc_control(state, "collect", no_args, Span{}).as_integer() != nullptr);
    CHECK(heap.object_count() == 1);
}

/// The automatic (safepoint) policy honours `pause`/`stepmul`/`stepsize`:
/// the trigger is computed from the live bytes of the last completed cycle and
/// one safepoint spends a bounded amount of work before the mutator resumes.
void test_gc_tuning() {
    GcHeap heap;
    CHECK(heap.pause() == 200);
    CHECK(heap.stepmul() == 100);
    CHECK(heap.stepsize() == 13);
    CHECK(heap.safepoint_work() == 1);
    CHECK(heap.collection_trigger_bytes() == heap.limits().allocation_threshold);

    Value keep = heap.make_table();
    GcRoot hold(heap, keep);
    heap.collect();
    const std::size_t live = heap.bytes_at_last_collection();
    CHECK(live == heap.bytes_used());
    auto pause_trigger = [](std::size_t bytes, int pause) {
        pause -= 100;
        return (bytes / 100u) * static_cast<std::size_t>(pause) +
               ((bytes % 100u) * static_cast<std::size_t>(pause)) / 100u;
    };
    CHECK(heap.collection_trigger_bytes() ==
          std::max<std::size_t>(heap.limits().allocation_threshold,
                                pause_trigger(live, heap.pause())));
    // A larger pause makes the next cycle start later, never earlier.
    heap.set_pause(1000);
    CHECK(heap.collection_trigger_bytes() ==
          std::max<std::size_t>(heap.limits().allocation_threshold,
                                pause_trigger(live, 1000)));
    heap.set_stepmul(0);
    heap.set_stepsize(0);
    CHECK(heap.safepoint_work() == 1);

    // Enough garbage pushes the heap past the trigger; the first safepoint
    // *starts* an incremental cycle and leaves the rest to later safepoints
    // instead of stopping the world.
    std::vector<Value> garbage;
    for (int i = 0; i < 64; ++i) garbage.push_back(heap.make_userdata(4096));
    CHECK(heap.bytes_since_collection() >= heap.collection_trigger_bytes());
    garbage.clear();
    const std::size_t before = heap.object_count();
    CHECK(before == 65);
    CHECK(heap.safepoint());
    CHECK(heap.collecting());
    CHECK(heap.object_count() == before);  // the sweep has not started yet
    // With stepmul 0 one safepoint is exactly one work unit: bounded, slow and
    // deterministic, and the cycle still finishes after a finite number of calls.
    std::size_t calls = 0;
    while (heap.collecting() && calls < 10000) {
        (void)heap.safepoint();
        ++calls;
    }
    CHECK(!heap.collecting());
    CHECK(calls > 1);
    CHECK(heap.object_count() == 1);
    CHECK(heap.stats().collections == 2);

    // `stop` suspends the automatic policy only; explicit steps still work.
    heap.set_stopped(true);
    for (int i = 0; i < 8; ++i) (void)heap.make_userdata(64);
    CHECK(!heap.safepoint());
    CHECK(!heap.collecting());
    heap.set_stopped(false);
    CHECK(heap.tuning().pause == 1000);
}

/// `collectgarbage('count')` must be derived from the same byte counter as the
/// heap, including table growth and string payloads that were added after the
/// table was allocated. Allocation deltas are forced and checked exactly.
void test_exact_memory_accounting() {
    GcHeap heap;
    std::vector<Value> no_args;
    GcRoot hold(heap, heap.make_table());
    TableObject* table = ccamr::as_table_object(hold.value());
    CHECK(table != nullptr);

    // Empty table: the counter is exactly the object's current size.
    const std::size_t empty = heap.recount_bytes();
    CHECK(empty == table->memory_bytes());
    CHECK(heap.bytes_used() == empty);
    Value count = ccamr::gc_control_heap(heap, "count", no_args, Span{});
    CHECK(count.as_float() != nullptr);
    CHECK(*count.as_float() == static_cast<double>(empty) / 1024.0);

    // A large string stored in the table is charged by memory_bytes() and by
    // the recounted counter, even though it arrived after allocation.
    const std::string text(4096, 'x');
    table->table.raw_set(Value("payload"), Value(text));
    const std::size_t with_string = heap.recount_bytes();
    CHECK(with_string > empty);
    CHECK(with_string == table->memory_bytes());
    count = ccamr::gc_control_heap(heap, "count", no_args, Span{});
    CHECK(*count.as_float() == static_cast<double>(with_string) / 1024.0);

    // Forced userdata delta: the charged counter grows by exactly this object.
    const std::size_t before = heap.recount_bytes();
    UserdataObject* userdata = heap.allocate_userdata(2048);
    const std::size_t charged = userdata->accounted_bytes();
    CHECK(charged >= 2048);
    CHECK(heap.bytes_used() == before + charged);
    CHECK(heap.recount_bytes() == before + userdata->memory_bytes());
    CHECK(*ccamr::gc_control_heap(heap, "count", no_args, Span{}).as_float() ==
          static_cast<double>(heap.bytes_used()) / 1024.0);

    // The intern pool is heap memory too, but is reported separately.
    const std::size_t interned_before = heap.interned_bytes();
    CHECK(heap.intern("a moderately sized interned name") != nullptr);
    CHECK(heap.interned_bytes() > interned_before);
    const double pool_count = *ccamr::gc_control_heap(heap, "count", no_args, Span{}).as_float();
    CHECK(pool_count == static_cast<double>(heap.bytes_used() + heap.interned_bytes()) / 1024.0);
}

/// The incremental step policy is bounded: one `step(work)` never scans more
/// than `work` grey objects during propagation or `work` objects during sweep.
void test_bounded_incremental_steps() {
    GcHeap heap;
    Value keep = heap.make_table();
    GcRoot hold(heap, keep);
    for (int i = 0; i < 64; ++i) (void)heap.make_userdata(8);

    const std::size_t objects = heap.object_count();
    std::size_t steps = 0;
    std::size_t swept_before = heap.stats().sweep_work;
    std::size_t marked_before = 0;
    for (const Value& value : heap.live_objects())
        if (value.as_object() != nullptr && value.as_object()->marked()) ++marked_before;

    CHECK(heap.step(0));  // start only: no object is scanned or freed
    CHECK(heap.phase() != ccamr::GcPhase::idle);
    CHECK(heap.stats().sweep_work == swept_before);

    while (heap.collecting() && steps < 10000) {
        const bool running = heap.step(1);
        ++steps;
        // Marking: at most one additional object can become black.
        std::size_t marked = 0;
        for (const Value& value : heap.live_objects())
            if (value.as_object() != nullptr && value.as_object()->marked()) ++marked;
        const std::size_t newly_marked = marked > marked_before ? marked - marked_before : 0;
        CHECK(newly_marked <= 1);
        marked_before = marked;
        // Sweeping: at most one object can be visited by this step.
        const std::size_t swept = heap.stats().sweep_work;
        CHECK(swept >= swept_before);
        CHECK(swept - swept_before <= 1);
        swept_before = swept;
        if (!running) break;
    }
    CHECK(!heap.collecting());
    CHECK(steps <= objects + 8);  // bounded number of calls for the whole cycle
    CHECK(heap.object_count() == 1);
}

void test_gc_set_time_rule() {
    GcHeap heap;
    FinalizerHost host;
    heap.set_metamethod_host(&host);

    // 1. `__gc` present when the metatable is installed: finalizable.
    Value armed = finalizable_table(heap);
    // 2. `__gc` added to the metatable *after* it was installed: not finalizable.
    TableObject* late_mt = heap.allocate_table();
    TableObject* late = heap.allocate_table();
    late->table.set_metatable(Value(late_mt));
    late_mt->table.raw_set(Value("__gc"), Value("finalize"));
    // 3. Removing the field leaves the object registered, but there is no
    // callback when the collector resolves the current field.
    TableObject* gone_mt = heap.allocate_table();
    gone_mt->table.raw_set(Value("__gc"), Value("finalize"));
    TableObject* sticky = heap.allocate_table();
    sticky->table.set_metatable(Value(gone_mt));
    gone_mt->table.raw_set(Value("__gc"), Value());
    const std::uint64_t armed_seq = armed.as_object()->sequence();
    CHECK(sticky->finalizable());
    heap.collect();
    CHECK(host.finalized.size() == 1);
    CHECK(host.finalized[0] == armed_seq);
    heap.collect();
    CHECK(host.finalized.size() == 1);  // no automatic re-registration
    heap.collect();
    CHECK(heap.object_count() == 0);    // late table + its metatable swept
}

/// Host whose `__gc` throws on demand: the collector must consume the call,
/// keep at-most-once, and leave the rest of the queue pending.
struct ThrowingFinalizerHost final : MetamethodHost {
    std::size_t calls = 0;
    bool throw_once = false;
    Value call(const Value& fn, std::span<const Value>, Span) override {
        const std::string* name = fn.as_string();
        if (name == nullptr || *name != "finalize")
            throw Error(Span{}, "unexpected metamethod call");
        ++calls;
        if (throw_once) {
            throw_once = false;
            throw Error(Span{}, "finalizer failed");
        }
        return Value();
    }
    ccamr::Table* as_table(const Value& value) override { return ccamr::table_of(value); }
    Value raw_metatable(const Value& value) override {
        Object* object = value.as_object();
        return object == nullptr ? Value() : object->metatable();
    }
};

void test_throwing_finalizer() {
    GcHeap heap;
    ThrowingFinalizerHost host;
    heap.set_metamethod_host(&host);
    (void)finalizable_userdata(heap);
    (void)finalizable_userdata(heap);
    host.throw_once = true;
    bool threw = false;
    try {
        heap.collect();
    } catch (const Error& error) {
        threw = std::string(error.what()) == "finalizer failed";
    }
    CHECK(threw);
    CHECK(host.calls == 1);
    CHECK(heap.pending_finalizer_count() == 1);
    // The remaining finalizer still runs, and nothing is finalized twice.
    heap.collect();
    CHECK(host.calls == 2);
    CHECK(heap.pending_finalizer_count() == 0);
    heap.collect();
    CHECK(host.calls == 2);
    CHECK(heap.stats().finalizers_run == 2);
}

void test_ephemeron_value_reachable_elsewhere() {
    // A weak-key entry whose value is also strongly reachable must not be
    // cleared, and clearing must not depend on iteration order.
    GcHeap heap;
    Value weak = weak_table(heap, "k");
    GcRoot hold_weak(heap, weak);
    Value key = heap.make_table();
    Value value = heap.make_table();
    GcRoot hold_key(heap, key);
    GcRoot hold_value(heap, value);
    ccamr::as_table_object(weak)->table.raw_set(key, value);
    heap.collect();
    CHECK(heap.object_count() == 4);  // weak + its metatable + key + value
    CHECK(!ccamr::as_table_object(weak)->table.raw_get(key).is_nil());
}

void test_memory_limits() {
    GcLimits object_limits;
    object_limits.max_objects = 2;
    GcHeap heap(object_limits);
    heap.make_table();
    heap.make_table();
    bool threw = false;
    try {
        heap.make_table();
    } catch (const Error& error) {
        threw = error.category() == ErrorCategory::limit;
    }
    CHECK(threw);
    CHECK(heap.object_count() == 2);
    heap.collect();  // no roots: everything is freed
    CHECK(heap.object_count() == 0);
    CHECK(heap.make_table().as_object() != nullptr);

    GcLimits byte_limits;
    byte_limits.max_bytes = 256;
    GcHeap small(byte_limits);
    threw = false;
    try {
        small.make_userdata(4096);
    } catch (const Error& error) {
        threw = error.category() == ErrorCategory::limit;
    }
    CHECK(threw);
    CHECK(small.object_count() == 0);
    CHECK(small.bytes_used() == 0);
}

void test_mark_limit_retry() {
    GcLimits limits;
    limits.max_mark_work = 1;
    GcHeap heap(limits);
    GcRoot parent(heap, heap.make_table());
    GcWeakHandle child(heap, heap.make_table());
    ccamr::table_of(parent.value())->raw_set(Value(1), child.value());
    bool threw = false;
    try {
        heap.collect();
    } catch (const Error& error) {
        threw = error.category() == ErrorCategory::limit;
    }
    CHECK(threw && !heap.collecting());
    limits.max_mark_work = 64;
    heap.set_limits(limits);
    heap.collect();
    CHECK(!child.expired() && heap.object_count() == 2);
}

void test_root_registry() {
    GcHeap heap;
    Value slot = heap.make_table();
    heap.register_root(&slot);
    heap.register_root(&slot);  // duplicate is a no-op
    CHECK(heap.root_count() == 1);
    heap.collect();
    CHECK(heap.object_count() == 1);
    CHECK(heap.unregister_root(&slot));
    CHECK(!heap.unregister_root(&slot));
    CHECK(heap.root_count() == 0);
    heap.collect();
    CHECK(heap.object_count() == 0);

    Value array[2] = {heap.make_table(), heap.make_table()};
    heap.register_roots(array, 2);
    CHECK(heap.root_count() == 2);
    heap.collect();
    CHECK(heap.object_count() == 2);
    heap.unregister_roots(array, 2);
    heap.collect();
    CHECK(heap.object_count() == 0);

    {
        GcRoot guard(heap, heap.make_table());
        heap.collect();
        CHECK(heap.object_count() == 1);
        CHECK(heap.root_count() == 1);
        GcRoot moved(std::move(guard));
        heap.collect();
        CHECK(heap.object_count() == 1);
    }
    heap.collect();
    CHECK(heap.object_count() == 0);
}

void test_intern_hook() {
    GcHeap heap;
    const std::string* first = heap.intern("alpha");
    const std::string* again = heap.intern(std::string("alpha"));
    CHECK(first != nullptr && first == again);
    CHECK(*first == "alpha");
    CHECK(heap.interned_count() == 1);
    CHECK(heap.interned_bytes() == 5);
    GcLimits limits;
    limits.max_interned = 2;
    GcHeap bounded(limits);
    CHECK(bounded.intern("one") != nullptr);
    CHECK(bounded.intern("two") != nullptr);
    CHECK(bounded.intern("three") == nullptr);
    CHECK(bounded.interned_count() == 2);
}

struct ScenarioResult {
    std::vector<std::uint64_t> finalizer_sequences;
    std::size_t freed = 0;
    std::size_t weak_cleared = 0;
    std::size_t collections = 0;
    std::size_t objects = 0;
};

ScenarioResult run_scenario() {
    GcHeap heap;
    FinalizerHost host;
    heap.set_metamethod_host(&host);
    Value retained = heap.make_table();
    GcRoot hold(heap, retained);
    for (int i = 0; i < 4; ++i) {
        Value cycle = heap.make_table();
        ccamr::as_table_object(cycle)->table.raw_set(Value(1), cycle);
        ccamr::as_table_object(retained)->table.raw_set(Value(i + 1), cycle);
    }
    Value weak = weak_table(heap, "kv");
    ccamr::as_table_object(retained)->table.raw_set(Value("weak"), weak);
    for (int i = 0; i < 3; ++i)
        ccamr::as_table_object(weak)->table.raw_set(heap.make_table(), heap.make_table());
    Value doomed = finalizable_userdata(heap);
    (void)doomed;
    heap.collect();
    heap.collect();
    ScenarioResult result;
    result.finalizer_sequences = host.finalized;
    result.freed = heap.stats().objects_freed;
    result.weak_cleared = heap.stats().weak_entries_cleared;
    result.collections = heap.stats().collections;
    result.objects = heap.object_count();
    return result;
}

void test_determinism() {
    const ScenarioResult first = run_scenario();
    for (int run = 0; run < 3; ++run) {
        const ScenarioResult next = run_scenario();
        CHECK(next.finalizer_sequences == first.finalizer_sequences);
        CHECK(next.freed == first.freed);
        CHECK(next.weak_cleared == first.weak_cleared);
        CHECK(next.collections == first.collections);
        CHECK(next.objects == first.objects);
    }
    CHECK(first.weak_cleared == 3);  // three kv entries whose both sides die
    CHECK(first.objects == 7);       // retained + 4 cycle tables + weak + its mt
}

}  // namespace

int main() {
    test_object_views();
    test_reachable_retention();
    test_cycle_collection();
    test_weak_values();
    test_weak_keys();
    test_weak_both();
    test_mutated_weak_table_during_marking();
    test_nursery_collects_only_young_objects();
    test_ephemeron();
    test_ephemeron_chain();
    test_function_upvalues();
    test_finalizer_order_and_once();
    test_finalizer_candidates_are_chosen_together();
    test_finalizer_without_host_stays_pending();
    test_close_finalizes_pending_before_reachable();
    test_finalizer_resurrection();
    test_write_barrier_incremental();
    test_automatic_table_barrier();
    test_root_scopes();
    test_incremental_sweep();
    test_string_policy_and_collection();
    test_weak_handles();
    test_exact_memory_accounting();
    test_gc_tuning();
    test_bounded_incremental_steps();
    test_gc_control();
    test_gc_set_time_rule();
    test_throwing_finalizer();
    test_ephemeron_value_reachable_elsewhere();
    test_memory_limits();
    test_mark_limit_retry();
    test_root_registry();
    test_intern_hook();
    test_determinism();
    if (failures != 0) {
        std::fprintf(stderr, "gc tests failed: %d\n", failures);
        return 1;
    }
    std::printf("gc tests passed\n");
    return 0;
}
