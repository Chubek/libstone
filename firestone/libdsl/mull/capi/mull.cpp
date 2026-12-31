#ifdef MULL_WITH_TILLY
#include "../native/tilly/Native.hpp"
#endif
#include "mull.h"
#include "../stdlib/Stdlib.hpp"
#include <atomic>
#include <cstdio>

using mull::Error;
using mull::Value;

struct mull_vm {
    mull::Runtime runtime{std::vector<std::filesystem::path>{}};
    std::map<mull_value, Value> handles;
    char error[2048]{};
    size_t callbacks = 0;

    mull_vm() { mull::stdlib::install(runtime);
#ifdef MULL_WITH_TILLY
        mull::tilly::install(runtime);
#endif
    }

    void fail(const char *message) noexcept {
        std::snprintf(error, sizeof error, "%s", message ? message : "MuLL error");
    }

    mull_value keep(Value value) {
        // Process-wide IDs prevent accidental cross-VM lookup or stale reuse.
        static std::atomic<mull_value> next{1};
        auto id = next.load(std::memory_order_relaxed);
        do {
            if (!id) throw Error("handle space exhausted");
        } while (!next.compare_exchange_weak(id, id + 1, std::memory_order_relaxed));
        handles.emplace(id, std::move(value));
        return id;
    }

    const Value &get(mull_value id) const {
        auto it = handles.find(id);
        if (it == handles.end()) throw Error("invalid or expired MuLL handle");
        return it->second;
    }

    Value::List list(size_t count, const mull_value *items) const {
        if (count && !items) throw Error("missing value array");
        Value::List values;
        values.reserve(count);
        for (size_t i = 0; i < count; ++i) values.push_back(get(items[i]));
        return values;
    }

    Value dispatch(mull_callback callback, void *userdata, const Value::List &args) {
        if (callbacks >= runtime.maxCallDepth) throw Error("C callback depth exceeded");
        // Every new handle sorts after the watermark, including temporaries
        // made by C code. Nested calls clean up only their own suffix.
        struct Scope {
            mull_vm &vm;
            mull_value watermark;
            ~Scope() {
                vm.handles.erase(vm.handles.upper_bound(watermark), vm.handles.end());
                --vm.callbacks;
            }
        } scope{*this, handles.empty() ? 0 : handles.rbegin()->first};
        ++callbacks;
        std::vector<mull_value> ids;
        ids.reserve(args.size());
        for (const auto &arg : args) ids.push_back(keep(arg));
        error[0] = 0;
        auto result = callback(this, ids.size(), ids.data(), userdata);
        if (!result) throw Error(error[0] ? error : "C callback failed");
        return get(result);
    }
};

namespace {
template<class T, class F>
T checked(mull_vm *vm, T failure, F operation) noexcept {
    if (!vm) return failure;
    try {
        T result = operation();
        vm->error[0] = 0;
        return result;
    } catch (const std::exception &e) {
        vm->fail(e.what());
    } catch (...) {
        vm->fail("unknown MuLL exception");
    }
    return failure;
}

template<class F>
mull_value make(mull_vm *vm, F build) noexcept {
    return checked(vm, mull_value{0}, [&] { return vm->keep(build()); });
}

template<class T>
T &required(T *pointer) {
    if (!pointer) throw Error("null argument");
    return *pointer;
}

const char *name(const char *s) {
    if (!s || !*s) throw Error("missing name or path");
    return s;
}

std::string_view bytes(const char *s, size_t length) {
    if (!s && length) throw Error("missing bytes");
    return {s ? s : "", length};
}
} // namespace

extern "C" {
mull_vm *mull_new(void) {
    try { return new mull_vm; } catch (...) { return nullptr; }
}

void mull_free(mull_vm *vm) {
    if (vm && vm->callbacks) {
        vm->fail("cannot free a VM during a callback");
        return;
    }
    delete vm;
}

const char *mull_error(const mull_vm *vm) {
    return vm ? vm->error : "null MuLL VM";
}

mull_value mull_fail(mull_vm *vm, const char *message) {
    if (vm && message != vm->error) vm->fail(message);
    return 0;
}

int mull_release(mull_vm *vm, mull_value id) {
    return checked(vm, 0, [&] {
        if (!vm->handles.erase(id)) throw Error("invalid or expired MuLL handle");
        return 1;
    });
}

int mull_add_path(mull_vm *vm, const char *path) {
    return checked(vm, 0, [&] { vm->runtime.addLibraryPath(name(path)); return 1; });
}

mull_value mull_eval(mull_vm *vm, const char *source, size_t length, const char *label) {
    return make(vm, [&] { return vm->runtime.run(bytes(source, length), label ? label : "<C>"); });
}

mull_value mull_eval_file(mull_vm *vm, const char *path) {
    return make(vm, [&] { return vm->runtime.runFile(name(path)); });
}

int mull_define(mull_vm *vm, const char *key, mull_value id) {
    return checked(vm, 0, [&] { vm->runtime.define(name(key), vm->get(id)); return 1; });
}

mull_value mull_get(mull_vm *vm, const char *key) {
    return make(vm, [&] { return vm->runtime.get(name(key)); });
}

mull_value mull_call(mull_vm *vm, mull_value fn, size_t count, const mull_value *args) {
    return make(vm, [&] { return vm->runtime.invoke(vm->get(fn), vm->list(count, args)); });
}

mull_value mull_function(mull_vm *vm, mull_callback callback, void *userdata) {
    return make(vm, [&] {
        if (!callback) throw Error("missing callback");
        return Value(Value::Native([vm, callback, userdata](const Value::List &args) {
            return vm->dispatch(callback, userdata, args);
        }));
    });
}

mull_value mull_nil(mull_vm *vm) {
    return make(vm, [] { return Value{}; });
}

mull_value mull_bool(mull_vm *vm, int value) {
    return make(vm, [&] { return Value(value != 0); });
}

mull_value mull_number(mull_vm *vm, double value) {
    return make(vm, [&] { return Value(value); });
}

mull_value mull_string(mull_vm *vm, const char *data, size_t length) {
    return make(vm, [&] { return Value(std::string(bytes(data, length))); });
}

mull_value mull_list(mull_vm *vm, size_t count, const mull_value *items) {
    return make(vm, [&] { return Value(vm->list(count, items)); });
}

mull_value mull_record(mull_vm *vm, size_t count, const mull_value *keys, const mull_value *values) {
    return make(vm, [&] {
        if (count && (!keys || !values)) throw Error("missing record arrays");
        Value::Object result;
        for (size_t i = 0; i < count; ++i)
            if (!result.emplace(vm->get(keys[i]).string(), vm->get(values[i])).second)
                throw Error("duplicate record key");
        return Value(std::move(result));
    });
}

mull_kind mull_type(mull_vm *vm, mull_value id) {
    return checked(vm, MULL_INVALID, [&] { return static_cast<mull_kind>(vm->get(id).data.index()); });
}

int mull_as_bool(mull_vm *vm, mull_value id, int *out) {
    return checked(vm, 0, [&] {
        auto flag = std::get_if<bool>(&vm->get(id).data);
        if (!flag) throw Error("expected boolean");
        required(out) = *flag;
        return 1;
    });
}

int mull_as_number(mull_vm *vm, mull_value id, double *out) {
    return checked(vm, 0, [&] { required(out) = vm->get(id).number(); return 1; });
}

const char *mull_as_string(mull_vm *vm, mull_value id, size_t *length) {
    return checked<const char *>(vm, nullptr, [&] {
        const auto &s = vm->get(id).string();
        required(length) = s.size();
        return s.data();
    });
}

int mull_size(mull_vm *vm, mull_value id, size_t *out) {
    return checked(vm, 0, [&] {
        const auto &v = vm->get(id);
        required(out) = v.data.index() == MULL_RECORD ? v.object().size() : v.list().size();
        return 1;
    });
}

mull_value mull_at(mull_vm *vm, mull_value id, size_t index) {
    return make(vm, [&] { return vm->get(id).list().at(index); });
}

mull_value mull_key(mull_vm *vm, mull_value id, size_t index) {
    return make(vm, [&] {
        const auto &record = vm->get(id).object();
        if (index >= record.size()) throw Error("record index out of bounds");
        return Value(std::next(record.begin(), index)->first);
    });
}

mull_value mull_member(mull_vm *vm, mull_value id, const char *key, size_t length) {
    return make(vm, [&] { return vm->get(id).member(std::string(bytes(key, length))); });
}
} // extern "C"
