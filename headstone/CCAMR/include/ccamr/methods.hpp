#pragma once
/// @file methods.hpp
/// @implstring File-handle userdata support for the `io` library. A Lua file
/// handle is a full `UserdataObject` whose inline storage holds a trivially
/// copyable `FileHandle` record: the C `FILE*`, a per-state metadata id, the
/// standard-stream kind and the closed/owned flags. The object carries a
/// metatable whose method fields are ordinary Lua function values published by
/// the VM from the `__ccamr.io.*` registrations, and whose `__index` points at
/// that same metatable, so `f:read(...)` and `f.read` both work. No global
/// state is used: metadata lives in the owning `State` registry, the object
/// lives in the state's `GcHeap`, and the descriptor is closed either by
/// `f:close`, by the `__gc`/`__close` hooks, or by the userdata destructor when
/// the heap itself is torn down.
///
/// `methods.hpp` deliberately does not include `stdlib_io.hpp`: it only names
/// the method entry points and builds/inspects handles. The io library owns
/// their bodies.
#include "diagnostic.hpp"
#include "gc.hpp"
#include "object.hpp"
#include "state.hpp"
#include "table.hpp"
#include "value.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace ccamr::stdlib::io::methods {

/// VM-owned roots. Retained VMs may share an embedding State, but their
/// default streams and their Lua file metatables belong to separate heaps.
struct FileState {
    Value input_file;
    Value output_file;
    Value file_metatable;
};

inline FileState* active_files(State& state) {
    return state.gc_heap()
        ? dynamic_cast<FileState*>(state.gc_heap()->metamethod_host()) : nullptr;
}

/// Registry names of the method function values. They are registered as
/// ordinary library functions (so the VM turns them into callable values) but
/// live under the internal `__ccamr` namespace, never as `io.*` globals.
inline constexpr const char* kRead = "__ccamr.io.read";
inline constexpr const char* kWrite = "__ccamr.io.write";
inline constexpr const char* kSeek = "__ccamr.io.seek";
inline constexpr const char* kClose = "__ccamr.io.close";
inline constexpr const char* kFlush = "__ccamr.io.flush";
inline constexpr const char* kLines = "__ccamr.io.lines";
inline constexpr const char* kSetvbuf = "__ccamr.io.setvbuf";
inline constexpr const char* kToString = "__ccamr.io.tostring";
inline constexpr const char* kGc = "__ccamr.io.gc";
inline constexpr const char* kCloseMeta = "__ccamr.io.close_meta";
inline constexpr const char* kLinesIter = "__ccamr.io.lines_iter";

inline constexpr std::uint32_t kFileMagic = 0x43464C45u;  // "CFLE"

/// Kinds of handle. `regular` is owned (fclose on close); standard streams are
/// borrowed and only marked closed.
enum class FileKind : std::uint8_t { regular = 0, stdin_stream = 1, stdout_stream = 2, stderr_stream = 3 };

/// Inline userdata payload. Trivially copyable so it can be memcpy'd into the
/// `UserdataObject` byte storage; the owning heap calls `file_cleanup` from the
/// object destructor as a last-resort descriptor close.
struct FileHandle {
    std::uint32_t magic = kFileMagic;
    FileKind kind = FileKind::regular;
    bool closed = false;
    bool owned = true;
    bool accounted = false;  ///< counted by host `max_open_files`
    std::int64_t id = -1;
    std::FILE* fp = nullptr;
};

/// Destructor callback stored on the userdata object. Never throws.
inline void file_cleanup(void* data) noexcept {
    if (data == nullptr) return;
    FileHandle* file = static_cast<FileHandle*>(data);
    if (file->magic != kFileMagic) return;
    if (!file->closed && file->owned && file->fp != nullptr) {
        std::fclose(file->fp);
        file->fp = nullptr;
        file->closed = true;
    }
}

/// True when `value` is one of this library's file userdata.
inline FileHandle* file_of(const Value& value) noexcept {
    UserdataObject* object = as_userdata_object(value);
    if (object == nullptr) return nullptr;
    FileHandle* file = object->as<FileHandle>();
    if (file == nullptr || file->magic != kFileMagic) return nullptr;
    return file;
}

inline UserdataObject* object_of(const Value& value) noexcept {
    UserdataObject* object = as_userdata_object(value);
    if (object == nullptr) return nullptr;
    FileHandle* file = object->as<FileHandle>();
    if (file == nullptr || file->magic != kFileMagic) return nullptr;
    return object;
}

/// Allocates a file userdata in `state`'s heap. Returns nil when no heap is
/// attached (the io library then keeps its registry-string compatibility path).
inline Value create(State& state, std::FILE* fp, std::int64_t id, FileKind kind,
                    bool owned, bool accounted = false) {
    GcHeap* heap = state.gc_heap();
    if (heap == nullptr || fp == nullptr) return Value();
    Value value = heap->make_userdata(sizeof(FileHandle));
    UserdataObject* object = as_userdata_object(value);
    if (object == nullptr) return Value();
    FileHandle file;
    file.kind = kind;
    file.owned = owned;
    file.accounted = accounted;
    file.id = id;
    file.fp = fp;
    std::memcpy(object->data(), &file, sizeof(file));
    object->cleanup = &file_cleanup;
    return value;
}

/// Looks up a function value published by the VM under an internal dotted
/// name. The VM installs `__ccamr.io.read` as `_G.__ccamr["io.read"]` (one
/// namespace level), so the traversal is exact rather than a full name lookup.
inline Value method_value(State& state, std::string_view name) {
    Table* globals = table_of(state.globals());
    if (globals == nullptr) return Value();
    const std::size_t dot = name.find('.');
    if (dot == std::string_view::npos)
        return globals->raw_get(Value(std::string(name)));
    Value namespace_value =
        globals->raw_get(Value(std::string(name.substr(0, dot))));
    Table* namespace_table = table_of(namespace_value);
    if (namespace_table == nullptr) return Value();
    return namespace_table->raw_get(Value(std::string(name.substr(dot + 1))));
}

/// True when the VM has published the method values, i.e. userdata handles can
/// be created and used. A bare `State` used through `dispatch` has no globals
/// and keeps the legacy registry-string handles.
inline bool available(State& state) {
    return state.gc_heap() != nullptr && is_function(method_value(state, kRead));
}

/// Attaches the file metatable to `value`: every method field plus `__index`
/// self-reference, `__tostring`, `__gc` and `__close`. Returns false when a
/// method value is missing (no VM published them), leaving the object alone.
inline bool install_metatable(State& state, const Value& value) {
    UserdataObject* object = object_of(value);
    GcHeap* heap = state.gc_heap();
    if (object == nullptr || heap == nullptr) return false;
    FileState* files = active_files(state);
    if (files && !files->file_metatable.is_nil()) {
        object->set_metatable(files->file_metatable);
        return true;
    }
    struct Entry {
        const char* field;
        const char* method;
    };
    static constexpr Entry entries[] = {
        {"read", kRead},       {"write", kWrite},       {"seek", kSeek},
        {"close", kClose},     {"flush", kFlush},       {"lines", kLines},
        {"setvbuf", kSetvbuf}, {"__tostring", kToString}, {"__gc", kGc},
        {"__close", kCloseMeta},
    };
    const Value metatable = heap->make_table();
    Table* table = table_of(metatable);
    if (table == nullptr) return false;
    for (const Entry& entry : entries) {
        const Value fn = method_value(state, entry.method);
        if (!is_function(fn)) return false;
        table->raw_set(Value(std::string_view(entry.field)), fn, Span{});
    }
    table->raw_set(Value(std::string_view("__index")), metatable, Span{});
    table->raw_set(Value("__name"), Value("FILE*"), Span{});
    object->set_metatable(metatable);
    if (files) files->file_metatable = metatable;
    return true;
}

/// Marks a handle closed without touching the descriptor. Used by `__gc` and
/// `__close` when the descriptor is already gone.
inline void mark_closed(FileHandle* file) noexcept {
    if (file == nullptr) return;
    file->fp = nullptr;
    file->closed = true;
}

inline const char* std_path(FileKind kind) noexcept {
    switch (kind) {
        case FileKind::stdin_stream: return "<stdin>";
        case FileKind::stdout_stream: return "<stdout>";
        case FileKind::stderr_stream: return "<stderr>";
        case FileKind::regular: return "";
    }
    return "";
}

}  // namespace ccamr::stdlib::io::methods
