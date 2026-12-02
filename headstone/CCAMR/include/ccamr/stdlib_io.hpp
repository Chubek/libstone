#pragma once
/// @file stdlib_io.hpp
/// @implstring Lua 5.4 `io` library over an explicit, policy-checked host
/// interface. Every operation re-checks the state's `HostCapabilities` record
/// (the single authority `HostPolicy` projects onto); denial raises
/// `StateError(unsupported)` and oversized transfers raise
/// `StateError(limit)`. A running VM publishes file userdata with a shared
/// metatable, rooted default streams, and borrowed standard streams. A
/// registry-only State retains the `"file:<id>"` compatibility handles.
#include "diagnostic.hpp"
#include "gc.hpp"
#include "host_policy.hpp"
#include "methods.hpp"
#include "number.hpp"
#include "state.hpp"
#include "stdlib.hpp"
#include "value.hpp"

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr::stdlib::io {

inline constexpr const char* kFilePrefix = "__ccamr.io.file.";
inline constexpr const char* kClosedPrefix = "__ccamr.io.closed.";
inline constexpr const char* kNextId = "__ccamr.io.next_id";
inline constexpr const char* kDefaultInput = "__ccamr.io.default_input";
inline constexpr const char* kDefaultOutput = "__ccamr.io.default_output";

inline constexpr char kSep = '\x1f';

namespace detail {

using ::ccamr::stdlib::detail::check_string;
using ::ccamr::stdlib::detail::opt_integer;

struct FileRecord {
    std::string mode;
    std::string path;
    bool created = true;
    bool eof = false;
    std::int64_t pos = 0;
};

inline bool is_digits(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s)
        if (c < '0' || c > '9') return false;
    return true;
}

inline bool handle_id(const Value& value, std::string& id) {
    const auto* s = std::get_if<std::string>(&value.storage());
    if (s == nullptr) return false;
    constexpr std::string_view prefix = "file:";
    if (s->size() <= prefix.size() || s->compare(0, prefix.size(), prefix) != 0) return false;
    const std::string_view rest(s->data() + prefix.size(), s->size() - prefix.size());
    if (!is_digits(rest)) return false;
    id.assign(rest);
    return true;
}

inline std::string encode(const FileRecord& rec) {
    std::string out;
    out += rec.mode;
    out.push_back(kSep);
    out += rec.created ? '1' : '0';
    out.push_back(kSep);
    out += rec.eof ? '1' : '0';
    out.push_back(kSep);
    out += std::to_string(rec.pos);
    out.push_back(kSep);
    out += rec.path;
    return out;
}

inline bool decode(const std::string& text, FileRecord& rec) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (int i = 0; i < 4; ++i) {
        const std::size_t sep = text.find(kSep, start);
        if (sep == std::string::npos) return false;
        fields.emplace_back(text.substr(start, sep - start));
        start = sep + 1;
    }
    if (fields.size() != 4) return false;
    rec.mode = std::move(fields[0]);
    rec.created = fields[1] == "1";
    rec.eof = fields[2] != "0";
    try {
        rec.pos = std::stoll(fields[3]);
    } catch (...) {
        return false;
    }
    rec.path = text.substr(start);
    return true;
}

inline std::string file_key(const std::string& id, const char* prefix = kFilePrefix) {
    return std::string(prefix) + id;
}

inline bool load_record(const State& state, const std::string& id, FileRecord& rec) {
    const Value* value = state.find_value(file_key(id));
    if (value == nullptr) return false;
    const auto* text = std::get_if<std::string>(&value->storage());
    return text != nullptr && decode(*text, rec);
}

inline bool is_closed(const State& state, const std::string& id) {
    return state.find_value(file_key(id, kClosedPrefix)) != nullptr;
}

inline void store_record(State& state, const std::string& id, const FileRecord& rec) {
    state.register_value(file_key(id), Value(encode(rec)));
}

inline std::string new_id(State& state) {
    const Value* next = state.find_value(kNextId);
    std::int64_t id = 0;
    if (next != nullptr) {
        if (const auto* i = std::get_if<std::int64_t>(&next->storage())) id = *i;
        else if (const auto* d = std::get_if<double>(&next->storage()))
            id = static_cast<std::int64_t>(*d);
    }
    state.register_value(kNextId, Value(id + 1));
    return std::to_string(id);
}

inline std::string handle_value(const std::string& id) { return "file:" + id; }

inline bool mode_reads(std::string_view mode) {
    return !mode.empty() && (mode[0] == 'r' || mode.find('+') != std::string_view::npos);
}
inline bool mode_writes(std::string_view mode) {
    return !mode.empty() && (mode[0] == 'w' || mode[0] == 'a' ||
                             mode.find('+') != std::string_view::npos);
}
inline bool valid_mode(std::string_view mode) {
    if (mode.empty()) return false;
    const char first = mode[0];
    if (first != 'r' && first != 'w' && first != 'a') return false;
    bool plus = false;
    std::size_t seen = 0;
    for (std::size_t i = 1; i < mode.size(); ++i) {
        // Lua accepts `b` and at most one `+` after the initial letter, in
        // either order (`r+`, `rb`, `r+b`, `rb+`).
        if (mode[i] == 'b') {
            ++seen;
            continue;
        }
        if (mode[i] == '+' && !plus) {
            plus = true;
            ++seen;
            continue;
        }
        return false;
    }
    return seen == mode.size() - 1;
}

inline const Value& arg(std::span<const Value> args, std::size_t i) noexcept {
    return i < args.size() ? args[i] : kNil;
}

/// Resolves an explicit handle argument or the state's default handle.
inline bool resolve_handle(State& state, std::span<const Value> args, std::size_t index,
                           const char* default_name, std::string& id, Span where,
                           std::string_view op) {
    const Value& candidate = arg(args, index);
    if (!candidate.is_nil()) {
        if (!handle_id(candidate, id))
            throw Error(where, std::string(op) + ": bad argument #1 (file expected, got " +
                                   candidate.type() + ")");
    } else {
        const Value* value = state.find_value(default_name);
        if (value == nullptr || !handle_id(*value, id))
            throw Error(where, std::string(op) + ": no default file");
    }
    if (is_closed(state, id)) throw Error(where, std::string(op) + ": attempt to use a closed file");
    if (state.find_value(file_key(id)) == nullptr)
        throw Error(where, std::string(op) + ": invalid file handle");
    return true;
}

inline std::string os_message(const char* path, const char* action) {
    // Deliberately locale/OS independent: no strerror text, no errno leakage.
    return std::string("cannot ") + action + " file '" + path + "'";
}

inline void check_path_text(Span where, std::string_view op, const std::string& path) {
    if (path.empty() || path.find('\0') != std::string::npos ||
        path.find(kSep) != std::string::npos)
        throw Error(where, std::string(op) + ": invalid file name");
}

inline std::size_t limit_of(const State& state) { return host_max_bytes(state); }

inline Value number_value(const Number& n) {
    if (n.is_integer()) return Value(n.integer);
    if (n.is_float()) return Value(n.real);
    return Value();
}

// --- real-handle (FILE*) helpers -----------------------------------------
//
// Userdata handles keep one open C stream for their whole lifetime, so these
// helpers reproduce Lua 5.4's liolib read/write semantics exactly (including
// the bounded `*n` scanner from liolib.c) instead of reopening a path per call.

inline bool file_space(int c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}
inline bool file_digit(int c) noexcept { return c >= '0' && c <= '9'; }
inline bool file_xdigit(int c) noexcept {
    return file_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

struct NumberScan {
    std::FILE* stream = nullptr;
    int c = EOF;
    std::string buffer;
    bool overflow = false;

    bool take(char a, char b) {
        if (c != a && c != b) return false;
        return next();
    }
    bool next() {
        if (buffer.size() >= 200) {  // liolib.c L_MAXLENNUM
            overflow = true;
            return false;
        }
        buffer.push_back(static_cast<char>(c));
        c = std::fgetc(stream);
        return true;
    }
    std::size_t digits(bool hex) {
        std::size_t n = 0;
        while (hex ? file_xdigit(c) : file_digit(c)) {
            if (!next()) return n;
            ++n;
        }
        return n;
    }
};

/// Lua 5.4 `read_number`: optional sign, `0x` hexadecimal or decimal, optional
/// fractional part, optional exponent; at most 200 bytes. Returns a Value
/// (nil when the text is not a numeral) and `success` like `read_number`.
inline Value read_number_stream(std::FILE* stream, bool& success) {
    success = false;
    NumberScan scan;
    scan.stream = stream;
    do {
        scan.c = std::fgetc(stream);
    } while (file_space(scan.c));
    scan.take('-', '+');
    bool hex = false;
    std::size_t count = 0;
    if (scan.take('0', '0')) {
        if (scan.take('x', 'X'))
            hex = true;
        else
            count = 1;
    }
    count += scan.digits(hex);
    if (scan.c == '.') {
        scan.next();
        count += scan.digits(hex);
    }
    if (count > 0 && (hex ? (scan.c == 'p' || scan.c == 'P')
                          : (scan.c == 'e' || scan.c == 'E'))) {
        scan.next();
        scan.take('-', '+');
        scan.digits(false);
    }
    if (scan.c != EOF) std::ungetc(scan.c, stream);
    if (scan.overflow || scan.buffer.empty()) return Value();
    const Number number = str2num(scan.buffer);
    if (number.is_none()) return Value();
    success = true;
    if (number.is_integer()) return Value(number.integer);
    return Value(number.real);
}

/// Lua 5.4 `read_line`: read to newline/EOF; `chop` drops the newline. Fails
/// only when EOF was hit with nothing read.
inline bool read_line_stream(std::FILE* stream, bool chop, std::string& out) {
    out.clear();
    int c = EOF;
    while ((c = std::fgetc(stream)) != EOF && c != '\n') out.push_back(static_cast<char>(c));
    if (!chop && c == '\n') out.push_back('\n');
    return c == '\n' || !out.empty();
}

inline bool read_count_stream(State& state, std::FILE* stream, std::int64_t count, Span where,
                              std::string& out) {
    if (count < 0) return false;
    if (count == 0) {
        const int c = std::fgetc(stream);
        if (c == EOF) return false;
        std::ungetc(c, stream);
        out.clear();
        return true;
    }
    require_bytes(state, where, "io.read", static_cast<std::size_t>(count));
    out.assign(static_cast<std::size_t>(count), '\0');
    const std::size_t got =
        std::fread(&out[0], 1, static_cast<std::size_t>(count), stream);
    out.resize(got);
    return got > 0;
}

/// Reads formats from an already-open stream. Mirrors `g_read`: a failing
/// format produces one trailing nil and stops; earlier results are kept.
inline ResultList read_formats_stream(State& state, std::FILE* stream,
                                      std::span<const Value> args, std::size_t first,
                                      Span where, const FileRecord& rec) {
    (void)rec;
    ResultList out;
    std::clearerr(stream);
    const bool no_formats = first >= args.size();
    if (no_formats) {
        std::string line;
        if (read_line_stream(stream, true, line)) {
            require_bytes(state, where, "io.read", line.size());
            out.push_back(Value(std::move(line)));
        } else {
            out.push_back(Value());
        }
        return out;
    }
    for (std::size_t i = first; i < args.size(); ++i) {
        const Value& fmt = args[i];
        if (const auto* count = std::get_if<std::int64_t>(&fmt.storage())) {
            std::string data;
            if (!read_count_stream(state, stream, *count, where, data)) {
                out.push_back(Value());
                break;
            }
            out.push_back(Value(std::move(data)));
            continue;
        }
        const auto* text = std::get_if<std::string>(&fmt.storage());
        if (text == nullptr) throw Error(where, "io.read: bad argument (string expected)");
        std::string_view f = *text;
        if (f.size() == 2 && f[0] == '*') f.remove_prefix(1);
        if (f == "n") {
            bool success = false;
            Value number = read_number_stream(stream, success);
            if (!success) {
                out.push_back(Value());
                break;
            }
            out.push_back(std::move(number));
        } else if (f == "a") {
            std::string data;
            char buffer[4096];
            for (;;) {
                const std::size_t got = std::fread(buffer, 1, sizeof(buffer), stream);
                if (got == 0) break;
                if (data.size() + got > limit_of(state))
                    throw StateError(ErrorKind::limit, where,
                                     "io.read: '*a' exceeds host policy max_bytes " +
                                         std::to_string(limit_of(state)));
                data.append(buffer, got);
            }
            out.push_back(Value(std::move(data)));
        } else if (f == "l" || f == "L") {
            std::string line;
            if (!read_line_stream(stream, f == "l", line)) {
                out.push_back(Value());
                break;
            }
            require_bytes(state, where, "io.read", line.size());
            out.push_back(Value(std::move(line)));
        } else {
            throw Error(where, "io.read: invalid format");
        }
    }
    return out;
}

/// `f:write`/`io.write`: returns the handle on success, `nil, message, errno`
/// on a failed transfer.
inline ResultList write_stream(State& state, std::FILE* stream, const FileRecord& rec,
                               std::string_view payload, const Value& self, Span where,
                               std::string_view op) {
    (void)state;
    (void)where;
    if (std::fwrite(payload.data(), 1, payload.size(), stream) != payload.size()) {
        const int saved = errno;
        return {Value(), Value(std::string(op) + ": cannot write file '" + rec.path + "'"),
                Value(static_cast<std::int64_t>(saved == 0 ? EIO : saved))};
    }
    return {self};
}

/// Reads one Lua numeral from `stream`; leaves the stream after it.
inline ResultList read_number(std::istream& stream, bool& any) {
    std::string token;
    int c = stream.peek();
    while (c != EOF && (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
                        c == '\v')) {
        stream.get();
        c = stream.peek();
    }
    while (c != EOF) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                        (c >= 'A' && c <= 'Z') || c == '+' || c == '-' || c == '.';
        if (!ok) break;
        token.push_back(static_cast<char>(c));
        stream.get();
        c = stream.peek();
    }
    any = !token.empty();
    if (!any) return {Value()};
    const Number n = str2num(token);
    if (n.is_none()) return {Value()};
    return {number_value(n)};
}

inline ResultList read_formats(State& state, std::span<const Value> args, std::size_t first,
                               Span where, FileRecord& rec) {
    ResultList out;
    std::ifstream in(rec.path, std::ios::binary);
    if (!in) return {Value(), Value(os_message(rec.path.c_str(), "open"))};
    in.seekg(static_cast<std::streamoff>(rec.pos));
    if (!in) return {Value(), Value(os_message(rec.path.c_str(), "seek"))};
    const std::size_t cap = limit_of(state);
    auto sync = [&]() {
        const std::streamoff p = in.tellg();
        if (p >= 0) rec.pos = static_cast<std::int64_t>(p);
    };
    for (std::size_t i = first; i < args.size(); ++i) {
        const Value& fmt = args[i];
        if (const auto* count = std::get_if<std::int64_t>(&fmt.storage())) {
            if (*count < 0) {
                out.push_back(Value());
                continue;
            }
            require_bytes(state, where, "io.read", static_cast<std::size_t>(*count));
            std::string data(static_cast<std::size_t>(*count), '\0');
            in.read(&data[0], static_cast<std::streamsize>(data.size()));
            data.resize(static_cast<std::size_t>(in.gcount()));
            rec.pos += static_cast<std::int64_t>(data.size());
            out.push_back(data.empty() && *count > 0 ? Value() : Value(std::move(data)));
            continue;
        }
        const auto* text = std::get_if<std::string>(&fmt.storage());
        if (text == nullptr) throw Error(where, "io.read: bad argument (string expected)");
        std::string_view f = *text;
        if (f.size() == 2 && f[0] == '*') f.remove_prefix(1);
        if (f == "n") {
            bool any = false;
            ResultList n = read_number(in, any);
            (void)any;
            sync();
            out.push_back(n.empty() ? Value() : n[0]);
        } else if (f == "a") {
            in.seekg(0, std::ios::end);
            const std::streamoff end = in.tellg();
            in.seekg(static_cast<std::streamoff>(rec.pos));
            const std::streamoff left = end - static_cast<std::streamoff>(rec.pos);
            if (left > static_cast<std::streamoff>(cap))
                throw StateError(ErrorKind::limit, where,
                                 "io.read: '*a' needs " + std::to_string(left) +
                                     " bytes, max_bytes is " + std::to_string(cap));
            std::string data(static_cast<std::size_t>(left < 0 ? 0 : left), '\0');
            in.read(&data[0], static_cast<std::streamsize>(data.size()));
            data.resize(static_cast<std::size_t>(in.gcount()));
            rec.pos += static_cast<std::int64_t>(data.size());
            out.push_back(std::move(data));
        } else if (f == "l" || f == "L") {
            std::string line;
            std::getline(in, line);
            const bool saw_eof = in.eof() && line.empty();
            if (saw_eof) {
                out.push_back(Value());
            } else {
                const bool had_newline = !in.eof();
                if (f == "L" && had_newline) line.push_back('\n');
                require_bytes(state, where, "io.read", line.size());
                rec.pos += static_cast<std::int64_t>(line.size());
                if (f == "l" && had_newline) ++rec.pos;  // consumed newline is not returned
                out.push_back(std::move(line));
            }
        } else {
            throw Error(where, "io.read: invalid format");
        }
    }
    return out;
}

inline bool std_path(std::string_view path) {
    return path == "<stdout>" || path == "<stderr>" || path == "<stdin>";
}

inline std::FILE* stream_for(State& state, methods::FileHandle* file, Span where) {
    if (file->kind != methods::FileKind::stdin_stream) return file->fp;
    if (auto* input = state.capabilities().chunk_stdin) return input;
    throw StateError(ErrorKind::unsupported, where, "io.stdin: no host stdin supplied");
}

/// Resolved handle for one operation. Exactly one representation is active:
/// `file != nullptr` means real userdata (one persistent C stream), otherwise
/// `id` names the compatibility registry record used by a bare `State` that
/// has no VM/heap (the historical `dispatch` path).
struct HandleRef {
    methods::FileHandle* file = nullptr;
    std::string id;
    FileRecord rec;

    bool userdata() const noexcept { return file != nullptr; }
};

inline Value* vm_default(State& state, std::string_view name) {
    auto* files = methods::active_files(state);
    if (!files) return nullptr;
    return name == kDefaultInput ? &files->input_file : &files->output_file;
}

inline const Value* get_default(State& state, const char* name) {
    if (Value* file = vm_default(state, name)) return file;
    return state.find_value(name);
}

inline void set_default(State& state, const char* name, const Value& value) {
    if (Value* file = vm_default(state, name)) *file = value;
    else state.register_value(name, value);
}

inline bool is_any_handle(const Value& value) {
    if (methods::file_of(value) != nullptr) return true;
    std::string id;
    return handle_id(value, id);
}

/// Loads metadata for a userdata handle. Standard streams are not registry
/// records; their synthetic record names the stream so policy checks skip it.
inline bool load_userdata_record(State& state, methods::FileHandle* file, FileRecord& rec) {
    if (file->kind != methods::FileKind::regular) {
        rec.path = methods::std_path(file->kind);
        rec.mode = file->kind == methods::FileKind::stdin_stream ? "r" : "w";
        return true;
    }
    return load_record(state, std::to_string(file->id), rec);
}

inline bool fill_ref(State& state, const Value& candidate, HandleRef& ref, Span where,
                     std::string_view op) {
    if (methods::FileHandle* file = methods::file_of(candidate)) {
        if (file->closed || file->fp == nullptr)
            throw Error(where, std::string(op) + ": attempt to use a closed file");
        ref.file = file;
        ref.id = std::to_string(file->id);
        if (!load_userdata_record(state, file, ref.rec)) {
            ref.file = nullptr;
            throw Error(where, std::string(op) + ": invalid file handle");
        }
        return true;
    }
    std::string id;
    if (!handle_id(candidate, id)) return false;
    if (is_closed(state, id)) throw Error(where, std::string(op) + ": attempt to use a closed file");
    if (!load_record(state, id, ref.rec))
        throw Error(where, std::string(op) + ": invalid file handle");
    ref.file = nullptr;
    ref.id = std::move(id);
    return true;
}

/// Resolves an explicit handle argument or the state's default handle.
inline void resolve_ref(State& state, std::span<const Value> args, std::size_t index,
                        const char* default_name, HandleRef& ref, Span where,
                        std::string_view op) {
    const Value& candidate = arg(args, index);
    if (!candidate.is_nil()) {
        if (!fill_ref(state, candidate, ref, where, op))
            throw Error(where, std::string(op) + ": bad argument #1 (file expected, got " +
                                   candidate.type() + ")");
        return;
    }
    const Value* value = get_default(state, default_name);
    if (value == nullptr || !fill_ref(state, *value, ref, where, op))
        throw Error(where, std::string(op) + ": no default file");
}

/// Opens a real C stream from a registry record (used for `io.input`/`output`
/// defaults and for the compatibility string handles when a VM later appears).
inline std::FILE* open_record_stream(const FileRecord& rec) {
    if (rec.path == "<stdin>") return stdin;
    if (rec.path == "<stdout>") return stdout;
    if (rec.path == "<stderr>") return stderr;
    std::FILE* stream = std::fopen(rec.path.c_str(), rec.mode.c_str());
    if (stream == nullptr) return nullptr;
    if (rec.pos > 0) std::fseek(stream, static_cast<long>(rec.pos), SEEK_SET);
    return stream;
}

/// Turns a compatibility string default into a userdata handle in place. The
/// stream is positioned at the record's saved offset; failure is explicit.
inline Value promote_default(State& state, const char* default_name, Span where,
                             std::string_view op) {
    const Value* current = get_default(state, default_name);
    if (current == nullptr) return Value();
    if (methods::file_of(*current) != nullptr) return *current;
    std::string id;
    if (!handle_id(*current, id)) return *current;
    FileRecord rec;
    if (!load_record(state, id, rec)) return *current;
    std::FILE* stream = open_record_stream(rec);
    if (stream == nullptr)
        throw Error(where, std::string(op) + ": " + os_message(rec.path.c_str(), "open"));
    methods::FileKind kind = methods::FileKind::regular;
    bool owned = true;
    if (rec.path == "<stdin>") kind = methods::FileKind::stdin_stream;
    else if (rec.path == "<stdout>") kind = methods::FileKind::stdout_stream;
    else if (rec.path == "<stderr>") kind = methods::FileKind::stderr_stream;
    if (kind != methods::FileKind::regular) owned = false;
    const std::int64_t handle_id = kind == methods::FileKind::regular
                                       ? std::stoll(id)
                                       : std::int64_t{-1};
    Value handle = methods::create(state, stream, handle_id, kind, owned,
                                   kind == methods::FileKind::regular);
    if (handle.is_nil() || !methods::install_metatable(state, handle)) {
        if (methods::FileHandle* file = methods::file_of(handle))
            methods::mark_closed(file);
        if (owned) std::fclose(stream);
        throw StateError(ErrorKind::unsupported, where,
                         std::string(op) + ": file userdata requires a running VM");
    }
    set_default(state, default_name, handle);
    return handle;
}

/// Creates a real userdata file handle and its metadata record.
inline Value make_userdata_handle(State& state, std::FILE* stream, const std::string& path,
                                  const std::string& mode, Span where,
                                  std::string_view op) {
    const std::string id = new_id(state);
    FileRecord rec;
    rec.mode = mode;
    rec.path = path;
    rec.created = true;
    store_record(state, id, rec);
    Value handle = methods::create(state, stream, std::stoll(id),
                                   methods::FileKind::regular, true, true);
    if (handle.is_nil() || !methods::install_metatable(state, handle)) {
        if (methods::FileHandle* file = methods::file_of(handle))
            methods::mark_closed(file);
        std::fclose(stream);
        state.unregister_value(file_key(id));
        account_close_file(state);
        throw StateError(ErrorKind::unsupported, where,
                         std::string(op) + ": file userdata requires a running VM");
    }
    return handle;
}

}  // namespace detail

inline ResultList write(State& state, std::span<const Value> args, Span where) {
    require_io(state, where, "io.write");
    detail::HandleRef ref;
    std::size_t first = 0;
    Value self;
    if (!args.empty() && detail::is_any_handle(args[0])) {
        detail::fill_ref(state, args[0], ref, where, "io.write");
        first = 1;
        self = args[0];
    } else {
        detail::resolve_ref(state, args, args.size(), kDefaultOutput, ref, where, "io.write");
        const Value* current = detail::get_default(state, kDefaultOutput);
        if (current != nullptr) self = *current;
    }
    std::string payload;
    for (std::size_t i = first; i < args.size(); ++i)
        payload += detail::check_string(args, i, "write", where);
    require_bytes(state, where, "io.write", payload.size());
    if (ref.userdata()) {
        if (!detail::mode_writes(ref.rec.mode))
            throw Error(where, "io.write: file is not writable");
        if (!detail::std_path(ref.rec.path))
            require_write(state, where, "io.write", ref.rec.path);
        return detail::write_stream(state, ref.file->fp, ref.rec, payload, self, where,
                                    "io.write");
    }
    detail::FileRecord& rec = ref.rec;
    const std::string& id = ref.id;
    if (!detail::mode_writes(rec.mode)) throw Error(where, "io.write: file is not writable");
    if (rec.path == "<stdout>" || rec.path == "<stderr>") {
        if (rec.path == "<stdout>") std::cout.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        else std::cerr.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        return {Value(detail::handle_value(id))};
    }
    require_write(state, where, "io.write", rec.path);
    if (rec.mode[0] == 'a') {
        std::ofstream out(rec.path, std::ios::binary | std::ios::app);
        if (!out) return {Value(), Value(detail::os_message(rec.path.c_str(), "open"))};
        out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        out.flush();
        if (!out) return {Value(), Value(detail::os_message(rec.path.c_str(), "write"))};
        const std::streamoff end = out.tellp();
        rec.created = true;
        rec.pos = end >= 0 ? static_cast<std::int64_t>(end)
                           : rec.pos + static_cast<std::int64_t>(payload.size());
        detail::store_record(state, id, rec);
        return {Value(detail::handle_value(id))};
    }
    if (rec.mode[0] == 'w' && !rec.created) {
        std::ofstream create(rec.path, std::ios::binary | std::ios::trunc);
        if (!create) return {Value(), Value(detail::os_message(rec.path.c_str(), "open"))};
    }
    std::fstream out(rec.path, std::ios::binary | std::ios::in | std::ios::out);
    if (!out) return {Value(), Value(detail::os_message(rec.path.c_str(), "open"))};
    if (rec.mode[0] == 'a')
        out.seekp(0, std::ios::end);
    else
        out.seekp(static_cast<std::streamoff>(rec.pos));
    if (!out) return {Value(), Value(detail::os_message(rec.path.c_str(), "seek"))};
    out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    out.flush();
    if (!out) return {Value(), Value(detail::os_message(rec.path.c_str(), "write"))};
    const std::streamoff end = out.tellp();
    rec.created = true;
    rec.pos = end >= 0 ? static_cast<std::int64_t>(end) : rec.pos + static_cast<std::int64_t>(payload.size());
    detail::store_record(state, id, rec);
    return {Value(detail::handle_value(id))};
}

inline ResultList seek(State& state, std::span<const Value> args, Span where) {
    require_io(state, where, "io.seek");
    detail::HandleRef ref;
    std::size_t first = 0;
    if (!args.empty() && detail::is_any_handle(args[0])) {
        detail::fill_ref(state, args[0], ref, where, "io.seek");
        first = 1;
    } else {
        detail::resolve_ref(state, args, args.size(), kDefaultOutput, ref, where, "io.seek");
    }
    std::string whence = "cur";
    if (args.size() > first && !args[first].is_nil())
        whence = detail::check_string(args, first, "seek", where);
    const std::int64_t offset = detail::opt_integer(args, first + 1, "seek", 0, where);
    if (ref.userdata()) {
        if (detail::std_path(ref.rec.path))
            return {Value(), Value("io.seek: cannot seek a standard stream")};
        int origin = SEEK_CUR;
        if (whence == "set") origin = SEEK_SET;
        else if (whence == "cur") origin = SEEK_CUR;
        else if (whence == "end") origin = SEEK_END;
        else throw Error(where, "io.seek: invalid option '" + whence + "'");
        if (std::fseek(ref.file->fp, static_cast<long>(offset), origin) != 0) {
            const int saved = errno;
            return {Value(), Value("io.seek: cannot seek file '" + ref.rec.path + "'"),
                    Value(static_cast<std::int64_t>(saved == 0 ? EIO : saved))};
        }
        const long position = std::ftell(ref.file->fp);
        if (position < 0)
            return {Value(), Value("io.seek: cannot tell file '" + ref.rec.path + "'")};
        return {Value(static_cast<std::int64_t>(position))};
    }
    detail::FileRecord& rec = ref.rec;
    const std::string& id = ref.id;
    if (detail::std_path(rec.path)) return {Value(), Value("io.seek: cannot seek a standard stream")};
    std::int64_t base = 0;
    if (whence == "set") base = 0;
    else if (whence == "cur") base = rec.pos;
    else if (whence == "end") {
        require_read(state, where, "io.seek", rec.path);
        std::ifstream in(rec.path, std::ios::binary | std::ios::ate);
        if (!in) return {Value(), Value(detail::os_message(rec.path.c_str(), "open"))};
        const std::streamoff end = in.tellg();
        if (end < 0) return {Value(), Value(detail::os_message(rec.path.c_str(), "seek"))};
        base = static_cast<std::int64_t>(end);
    } else {
        throw Error(where, "io.seek: invalid option '" + whence + "'");
    }
    const std::int64_t pos = base + offset;
    if (pos < 0) return {Value(), Value("io.seek: attempt to seek before start of file")};
    rec.pos = pos;
    rec.eof = false;
    detail::store_record(state, id, rec);
    return {Value(pos)};
}

inline ResultList flush(State& state, std::span<const Value> args, Span where) {
    require_io(state, where, "io.flush");
    detail::HandleRef ref;
    detail::resolve_ref(state, args, 0, kDefaultOutput, ref, where, "io.flush");
    if (ref.userdata()) {
        if (std::fflush(detail::stream_for(state, ref.file, where)) != 0) {
            const int saved = errno;
            return {Value(), Value("io.flush: cannot flush file '" + ref.rec.path + "'"),
                    Value(static_cast<std::int64_t>(saved == 0 ? EIO : saved))};
        }
        return {Value(true)};
    }
    return {Value(true)};
}

inline ResultList input(State& state, std::span<const Value> args, Span where) {
    require_io(state, where, "io.input");
    if (args.empty() || args[0].is_nil()) {
        const Value* current = detail::get_default(state, kDefaultInput);
        if (current == nullptr) return {Value()};
        if (methods::available(state)) return {detail::promote_default(state, kDefaultInput, where, "io.input")};
        return {*current};
    }
    if (detail::is_any_handle(args[0])) {
        detail::set_default(state, kDefaultInput, args[0]);
        return {args[0]};
    }
    if (!args[0].is_string() && !args[0].is_number())
        stdlib::detail::type_error(where, "input", 1, "FILE*", args[0].type());
    const std::string path = detail::check_string(args, 0, "input", where);
    detail::check_path_text(where, "io.input", path);
    require_read(state, where, "io.input", path);
    if (methods::available(state)) {
        account_open_file(state, where, "io.input");
        std::FILE* stream = std::fopen(path.c_str(), "r");
        if (stream == nullptr) {
            account_close_file(state);
            throw Error(where, detail::os_message(path.c_str(), "open"));
        }
        Value handle = detail::make_userdata_handle(state, stream, path, "r", where, "io.input");
        detail::set_default(state, kDefaultInput, handle);
        return {handle};
    }
    std::ifstream probe(path, std::ios::binary);
    if (!probe) throw Error(where, detail::os_message(path.c_str(), "open"));
    account_open_file(state, where, "io.input");
    detail::FileRecord rec;
    rec.mode = "r";
    rec.path = path;
    const std::string new_id = detail::new_id(state);
    detail::store_record(state, new_id, rec);
    const Value handle(detail::handle_value(new_id));
    state.register_value(kDefaultInput, handle);
    return {handle};
}

inline ResultList output(State& state, std::span<const Value> args, Span where) {
    require_io(state, where, "io.output");
    if (args.empty() || args[0].is_nil()) {
        const Value* current = detail::get_default(state, kDefaultOutput);
        if (current == nullptr) return {Value()};
        if (methods::available(state)) return {detail::promote_default(state, kDefaultOutput, where, "io.output")};
        return {*current};
    }
    if (detail::is_any_handle(args[0])) {
        detail::set_default(state, kDefaultOutput, args[0]);
        return {args[0]};
    }
    if (!args[0].is_string() && !args[0].is_number())
        stdlib::detail::type_error(where, "output", 1, "FILE*", args[0].type());
    const std::string path = detail::check_string(args, 0, "output", where);
    detail::check_path_text(where, "io.output", path);
    require_write(state, where, "io.output", path);
    if (methods::available(state)) {
        account_open_file(state, where, "io.output");
        std::FILE* stream = std::fopen(path.c_str(), "w");
        if (stream == nullptr) {
            account_close_file(state);
            throw Error(where, detail::os_message(path.c_str(), "open"));
        }
        Value handle = detail::make_userdata_handle(state, stream, path, "w", where, "io.output");
        detail::set_default(state, kDefaultOutput, handle);
        return {handle};
    }
    account_open_file(state, where, "io.output");
    detail::FileRecord rec;
    rec.mode = "w";
    rec.path = path;
    rec.created = false;
    const std::string new_id = detail::new_id(state);
    detail::store_record(state, new_id, rec);
    const Value handle(detail::handle_value(new_id));
    state.register_value(kDefaultOutput, handle);
    return {handle};
}

namespace detail {

inline std::string encode_formats(std::span<const Value> args, std::size_t first, Span where) {
    std::string out;
    for (std::size_t i = first; i < args.size(); ++i) {
        const std::string format = check_string(args, i, "lines", where);
        if (!out.empty()) out.push_back(kSep);
        out += format;
    }
    return out;
}

inline ResultList decode_and_read(State& state, methods::FileHandle* file, const FileRecord& rec,
                                  const std::string& encoded, Span where) {
    std::vector<Value> formats;
    std::size_t start = 0;
    while (start < encoded.size()) {
        const std::size_t sep = encoded.find(kSep, start);
        const std::size_t end = sep == std::string::npos ? encoded.size() : sep;
        formats.emplace_back(encoded.substr(start, end - start));
        start = end + 1;
    }
    return read_formats_stream(state, stream_for(state, file, where), std::span<const Value>(formats.data(),
                                                                     formats.size()),
                               0, where, rec);
}

/// Shared iterator body for `io.lines` and `f:lines`. The generic-for state is
/// the file userdata, so no closure object is needed and the VM's own root set
/// keeps the handle alive.
inline ResultList lines_iter(State& state, std::span<const Value> args, Span where) {
    require_io(state, where, "io.lines");
    methods::FileHandle* file = methods::file_of(arg(args, 0));
    if (file == nullptr) throw Error(where, "io.lines: invalid file handle");
    if (file->closed || file->fp == nullptr)
        throw Error(where, "io.lines: attempt to use a closed file");
    FileRecord rec;
    if (!load_userdata_record(state, file, rec))
        throw Error(where, "io.lines: invalid file handle");
    if (!std_path(rec.path)) require_read(state, where, "io.lines", rec.path);
    const std::string key = "__ccamr.io.lines." + std::to_string(file->id);
    const Value* encoded = state.find_value(key);
    const std::string formats =
        encoded != nullptr && std::get_if<std::string>(&encoded->storage()) != nullptr
            ? *std::get_if<std::string>(&encoded->storage())
            : std::string();
    ResultList out = decode_and_read(state, file, rec, formats, where);
    if (out.empty() || out[0].is_nil()) return {};
    return out;
}

/// `io.lines`/`f:lines`: returns the real iterator function value, the file
/// handle as the generic-for state, and (for `io.lines(filename)`) the handle
/// again as the 4th closing value so `break` closes the file.
inline ResultList lines_impl(State& state, std::span<const Value> args, Span where,
                             bool method_form) {
    require_io(state, where, "io.lines");
    if (!methods::available(state))
        throw StateError(ErrorKind::unsupported, where,
                         "io.lines: iterator values require a running VM");
    HandleRef ref;
    std::size_t first = 0;
    bool owns_handle = false;
    Value self;
    if (method_form) {
        fill_ref(state, arg(args, 0), ref, where, "io.lines");
        if (!ref.userdata()) throw Error(where, "io.lines: file userdata expected");
        self = arg(args, 0);
        first = 1;
    } else if (!args.empty() && !args[0].is_nil()) {
        const std::string path = check_string(args, 0, "lines", where);
        check_path_text(where, "io.lines", path);
        require_read(state, where, "io.lines", path);
        account_open_file(state, where, "io.lines");
        std::FILE* stream = std::fopen(path.c_str(), "r");
        if (stream == nullptr) {
            account_close_file(state);
            throw Error(where, os_message(path.c_str(), "open"));
        }
        self = make_userdata_handle(state, stream, path, "r", where, "io.lines");
        fill_ref(state, self, ref, where, "io.lines");
        first = 1;
        owns_handle = true;
    } else {
        self = promote_default(state, kDefaultInput, where, "io.lines");
        if (self.is_nil()) throw Error(where, "io.lines: no default input file");
        fill_ref(state, self, ref, where, "io.lines");
        if (!ref.userdata())
            throw StateError(ErrorKind::unsupported, where,
                             "io.lines: file userdata requires a running VM");
        first = 0;
    }
    const std::string formats = encode_formats(args, first, where);
    state.register_value("__ccamr.io.lines." + ref.id, Value(formats));
    const Value iterator = methods::method_value(state, methods::kLinesIter);
    if (!is_function(iterator))
        throw StateError(ErrorKind::unsupported, where, "io.lines: iterator seam missing");
    if (owns_handle) return {iterator, self, Value(), self};
    return {iterator, self, Value()};
}

}  // namespace detail

inline ResultList lines(State& state, std::span<const Value> args, Span where) {
    return detail::lines_impl(state, args, where, false);
}

inline ResultList setvbuf(State& state, std::span<const Value> args, Span where) {
    require_io(state, where, "io.setvbuf");
    detail::HandleRef ref;
    detail::resolve_ref(state, args, 0, kDefaultOutput, ref, where, "io.setvbuf");
    const std::string mode = detail::check_string(args, 1, "setvbuf", where);
    int c_mode = _IOFBF;
    if (mode == "no") c_mode = _IONBF;
    else if (mode == "full") c_mode = _IOFBF;
    else if (mode == "line") c_mode = _IOLBF;
    else throw Error(where, "io.setvbuf: invalid option '" + mode + "'");
    const std::int64_t size = detail::opt_integer(args, 2, "setvbuf", BUFSIZ, where);
    if (size < 0) throw Error(where, "io.setvbuf: invalid buffer size");
    if (ref.userdata()) std::setvbuf(detail::stream_for(state, ref.file, where), nullptr,
                                     c_mode, static_cast<std::size_t>(size));
    // Registry-string handles reopen per call and therefore have no persistent
    // stdio buffer; accepting is not a claim that buffering is implemented.
    return {Value(true)};
}

inline ResultList tmpfile(State& state, std::span<const Value> args, Span where) {
    (void)args;
    require_io(state, where, "io.tmpfile");
    const HostPolicy policy = host_policy_of(state);
    if (policy.write_roots.empty())
        throw StateError(ErrorKind::unsupported, where,
                         "io.tmpfile: no write root is configured by host policy");
    std::string chosen;
    for (int attempt = 0; attempt < 1000 && chosen.empty(); ++attempt) {
        std::string candidate = policy.write_roots[0] + "/.ccamr-tmp-" +
                                std::to_string(attempt) + ".tmp";
        require_write(state, where, "io.tmpfile", candidate);
        std::ifstream probe(candidate, std::ios::binary);
        if (!probe) chosen = candidate;
    }
    if (chosen.empty())
        throw StateError(ErrorKind::limit, where, "io.tmpfile: no free temporary name");
    if (methods::available(state)) {
        account_open_file(state, where, "io.tmpfile");
        std::FILE* stream = std::fopen(chosen.c_str(), "w+");
        if (stream == nullptr) {
            account_close_file(state);
            return {Value(), Value(detail::os_message(chosen.c_str(), "open"))};
        }
        return {detail::make_userdata_handle(state, stream, chosen, "w+", where, "io.tmpfile")};
    }
    account_open_file(state, where, "io.tmpfile");
    detail::FileRecord rec;
    rec.mode = "w+";
    rec.path = chosen;
    rec.created = false;
    const std::string id = detail::new_id(state);
    detail::store_record(state, id, rec);
    return {Value(detail::handle_value(id))};
}

inline ResultList open(State& state, std::span<const Value> args, Span where) {
    const std::string path = detail::check_string(args, 0, "open", where);
    detail::check_path_text(where, "io.open", path);
    std::string mode = "r";
    if (args.size() > 1 && !args[1].is_nil()) mode = detail::check_string(args, 1, "open", where);
    if (!detail::valid_mode(mode))
        throw Error(where, "io.open: invalid mode '" + mode + "'");
    if (detail::mode_reads(mode)) require_read(state, where, "io.open", path);
    if (detail::mode_writes(mode)) require_write(state, where, "io.open", path);
    if (methods::available(state)) {
        // A real handle: one persistent C stream for the handle's lifetime.
        // `fopen` gives Lua's exact truncate/create/append behaviour. Count the
        // handle before opening so a limit failure cannot leak a stream.
        account_open_file(state, where, "io.open");
        std::FILE* stream = std::fopen(path.c_str(), mode.c_str());
        if (stream == nullptr) {
            const int saved = errno;
            account_close_file(state);
            return {Value(), Value(detail::os_message(path.c_str(), "open")),
                    Value(static_cast<std::int64_t>(saved == 0 ? ENOENT : saved))};
        }
        return {detail::make_userdata_handle(state, stream, path, mode, where, "io.open")};
    }
    if (mode[0] == 'r') {
        std::ifstream probe(path, std::ios::binary);
        if (!probe) return {Value(), Value(detail::os_message(path.c_str(), "open"))};
    } else {
        // Lua's fopen("w") truncates/creates and fopen("a") creates immediately.
        const std::ios::openmode create_mode =
            std::ios::binary | (mode[0] == 'w' ? std::ios::trunc : std::ios::app);
        std::ofstream create(path, create_mode);
        if (!create) return {Value(), Value(detail::os_message(path.c_str(), "open"))};
    }
    account_open_file(state, where, "io.open");
    detail::FileRecord rec;
    rec.mode = mode;
    rec.path = path;
    rec.created = true;
    const std::string id = detail::new_id(state);
    detail::store_record(state, id, rec);
    return {Value(detail::handle_value(id))};
}

inline ResultList close(State& state, std::span<const Value> args, Span where) {
    require_io(state, where, "io.close");
    detail::HandleRef ref;
    detail::resolve_ref(state, args, 0, kDefaultOutput, ref, where, "io.close");
    if (ref.userdata()) {
        methods::FileHandle* file = ref.file;
        if (file->kind != methods::FileKind::regular)
            return {Value(), Value("cannot close standard file")};
        int outcome = 0;
        if (file->owned && file->fp != nullptr) outcome = std::fclose(file->fp);
        file->fp = nullptr;
        file->closed = true;
        state.unregister_value(detail::file_key(ref.id));
        state.unregister_value(std::string("__ccamr.io.lines.") + ref.id);
        if (file->accounted) {
            file->accounted = false;
            account_close_file(state);
        }
        if (outcome != 0) {
            const int saved = errno;
            return {Value(), Value("io.close: cannot close file '" + ref.rec.path + "'"),
                    Value(static_cast<std::int64_t>(saved == 0 ? EIO : saved))};
        }
        return {Value(true)};
    }
    state.unregister_value(detail::file_key(ref.id));
    state.register_value(detail::file_key(ref.id, kClosedPrefix), Value(true));
    account_close_file(state);
    return {Value(true)};
}

inline ResultList type(State& state, std::span<const Value> args, Span where) {
    (void)where;
    const Value& candidate = detail::arg(args, 0);
    if (methods::FileHandle* file = methods::file_of(candidate))
        return {Value(file->closed || file->fp == nullptr ? "closed file" : "file")};
    std::string id;
    if (!detail::handle_id(candidate, id)) return {Value()};
    if (state.find_value(detail::file_key(id)) != nullptr) return {Value("file")};
    if (detail::is_closed(state, id)) return {Value("closed file")};
    return {Value()};
}

inline ResultList read(State& state, std::span<const Value> args, Span where) {
    require_io(state, where, "io.read");
    detail::HandleRef ref;
    std::size_t first = 0;
    if (!args.empty() && detail::is_any_handle(args[0])) {
        detail::fill_ref(state, args[0], ref, where, "io.read");
        first = 1;
    } else {
        detail::resolve_ref(state, args, args.size(), kDefaultInput, ref, where, "io.read");
    }
    if (ref.userdata()) {
        if (!detail::mode_reads(ref.rec.mode))
            throw Error(where, "io.read: file is not readable");
        if (!detail::std_path(ref.rec.path)) require_read(state, where, "io.read", ref.rec.path);
        return detail::read_formats_stream(state, detail::stream_for(state, ref.file, where),
                                           args, first, where, ref.rec);
    }
    detail::FileRecord& rec = ref.rec;
    const std::string& id = ref.id;
    if (rec.path == "<stdin>")
        throw StateError(ErrorKind::unsupported, where,
                         "io.read: stdin is not available; set io.input(filename) first");
    if (!detail::mode_reads(rec.mode)) throw Error(where, "io.read: file is not readable");
    require_read(state, where, "io.read", rec.path);
    ResultList out;
    if (first >= args.size()) {
        const Value line_format("l");
        out = detail::read_formats(state, std::span<const Value>(&line_format, 1), 0, where, rec);
    } else {
        out = detail::read_formats(state, args, first, where, rec);
    }
    detail::store_record(state, id, rec);
    return out;
}

/// `io.popen`: deliberately refused. The library runs with no subprocess
/// facility at consumer run time (AGENTS.md), so even a state that allows the
/// process capability cannot create a pipe here.
inline ResultList popen(State&, std::span<const Value>, Span where) {
    throw StateError(ErrorKind::unsupported, where,
                     "io.popen: subprocess execution is unavailable in this hermetic "
                     "header-only runtime");
}

namespace detail {

/// Silently releases a userdata handle; used by `__gc`/`__close`, which must
/// not raise while unwinding. A second close is a no-op here, unlike an
/// explicit `f:close()`.
inline ResultList silent_close(State& state, std::span<const Value> args, Span where) {
    methods::FileHandle* file = methods::file_of(arg(args, 0));
    if (file == nullptr)
        stdlib::detail::type_error(where, "close", 1, "FILE*", stdlib::detail::arg_type(args, 0));
    if (file->closed || file->fp == nullptr) return {Value(true)};
    if (file->kind != methods::FileKind::regular) return {Value(true)};
    if (file->owned) std::fclose(file->fp);
    methods::mark_closed(file);
    state.unregister_value(file_key(std::to_string(file->id)));
    state.unregister_value("__ccamr.io.lines." + std::to_string(file->id));
    if (file->accounted) {
        file->accounted = false;
        account_close_file(state);
    }
    return {Value(true)};
}

inline ResultList tostring_method(State&, std::span<const Value> args, Span where) {
    methods::FileHandle* file = methods::file_of(arg(args, 0));
    if (file == nullptr) throw Error(where, "bad argument #1 to '__tostring' (file expected)");
    if (file->closed || file->fp == nullptr) return {Value("file (closed)")};
    std::uintptr_t bits = reinterpret_cast<std::uintptr_t>(file->fp);
    char buffer[2 * sizeof(std::uintptr_t) + 1];
    std::size_t n = 0;
    do {
        const unsigned digit = static_cast<unsigned>(bits & 0xFu);
        buffer[n++] = static_cast<char>(digit < 10 ? '0' + digit : 'a' + (digit - 10));
        bits >>= 4;
    } while (bits != 0);
    std::string text = "file (0x";
    while (n > 0) text.push_back(buffer[--n]);
    text += ')';
    return {Value(std::move(text))};
}

inline void register_stdio(State& state) {
    FileRecord out;
    out.mode = "w";
    out.path = "<stdout>";
    store_record(state, "0", out);
    FileRecord err;
    err.mode = "w";
    err.path = "<stderr>";
    store_record(state, "1", err);
    FileRecord in;
    in.mode = "r";
    in.path = "<stdin>";
    store_record(state, "2", in);
    state.register_value("io.stdout", Value(handle_value("0")));
    state.register_value("io.stderr", Value(handle_value("1")));
    state.register_value("io.stdin", Value(handle_value("2")));
    state.register_value(kDefaultOutput, Value(handle_value("0")));
    state.register_value(kDefaultInput, Value(handle_value("2")));
    state.register_value(kNextId, Value(static_cast<std::int64_t>(3)));
}

}  // namespace detail

inline constexpr std::string_view kNames[] = {
    "io.close", "io.flush", "io.input", "io.lines", "io.open", "io.output",
    "io.popen", "io.read", "io.seek", "io.setvbuf", "io.tmpfile", "io.type",
    "io.write",
    // Internal method entry points. The VM publishes these as callable values
    // under `_G.__ccamr[...]`; they are not part of the public `io` table.
    methods::kRead, methods::kWrite, methods::kSeek, methods::kClose,
    methods::kFlush, methods::kLines, methods::kSetvbuf, methods::kToString,
    methods::kGc, methods::kCloseMeta, methods::kLinesIter,
};

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args,
                     Span where, ResultList& out) {
    if (name == "io.close") out = close(state, args, where);
    else if (name == "io.flush") out = flush(state, args, where);
    else if (name == "io.input") out = input(state, args, where);
    else if (name == "io.lines") out = lines(state, args, where);
    else if (name == "io.open") out = open(state, args, where);
    else if (name == "io.output") out = output(state, args, where);
    else if (name == "io.popen") out = popen(state, args, where);
    else if (name == "io.read") out = read(state, args, where);
    else if (name == "io.seek") out = seek(state, args, where);
    else if (name == "io.setvbuf") out = setvbuf(state, args, where);
    else if (name == "io.tmpfile") out = tmpfile(state, args, where);
    else if (name == "io.type") out = type(state, args, where);
    else if (name == "io.write") out = write(state, args, where);
    else if (name == methods::kRead) out = read(state, args, where);
    else if (name == methods::kWrite) out = write(state, args, where);
    else if (name == methods::kSeek) out = seek(state, args, where);
    else if (name == methods::kClose) {
        if (args.empty() || !methods::file_of(args[0]))
            stdlib::detail::type_error(where, "close", 1, "FILE*", stdlib::detail::arg_type(args, 0));
        out = close(state, args, where);
    }
    else if (name == methods::kFlush) out = flush(state, args, where);
    else if (name == methods::kLines) out = detail::lines_impl(state, args, where, true);
    else if (name == methods::kSetvbuf) out = setvbuf(state, args, where);
    else if (name == methods::kToString) out = detail::tostring_method(state, args, where);
    else if (name == methods::kGc || name == methods::kCloseMeta)
        out = detail::silent_close(state, args, where);
    else if (name == methods::kLinesIter) out = detail::lines_iter(state, args, where);
    else return false;
    return true;
}

namespace detail {

template <std::size_t Index>
Value adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kNames[Index], state, args, where, out))
        throw Error(where, "unknown io function");
    return out.empty() ? Value() : out[0];
}

template <std::size_t... Index>
constexpr std::array<NativeFn, sizeof...(Index)> make_adapters(std::index_sequence<Index...>) {
    return {{&adapter<Index>...}};
}

inline constexpr auto kAdapters =
    make_adapters(std::make_index_sequence<sizeof(kNames) / sizeof(kNames[0])>{});

/// Full-result-list entry: Lua sees `io.open`'s nil+message, `os.date`'s
/// table form, `debug.getinfo` tables and so on, not just the first value.
template <std::size_t Index>
ValueList multi_adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kNames[Index], state, args, where, out))
        throw Error(where, "unknown io function");
    return ValueList(std::move(out));
}

template <std::size_t... Index>
constexpr std::array<NativeMultiFn, sizeof...(Index)> make_multi_adapters(
    std::index_sequence<Index...>) {
    return {{&multi_adapter<Index>...}};
}

inline constexpr auto kMultiAdapters =
    make_multi_adapters(std::make_index_sequence<sizeof(kNames) / sizeof(kNames[0])>{});

}  // namespace detail

/// Registers the io functions and the `io.stdin/stdout/stderr` handles.
/// Returns the number of functions added. The policy must be installed
/// separately with `install_host_policy`; without one every operation denies.
inline std::size_t register_library(State& state) {
    detail::register_stdio(state);
    std::size_t added = 0;
    for (std::size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); ++i) {
        if (state.register_function(kNames[i], detail::kAdapters[i])) ++added;
        state.register_multi_function(kNames[i], detail::kMultiAdapters[i]);
    }
    return added;
}

}  // namespace ccamr::stdlib::io
