#include "ccamr/vm.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace {

namespace fs = std::filesystem;
using namespace ccamr;

int failures = 0;

void check(bool passed, const char* text, int line) {
    if (passed) return;
    std::fprintf(stderr, "FAIL line %d: %s\n", line, text);
    ++failures;
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void expect_true(std::string_view source) {
    try {
        CHECK(raw_equal(run(source), Value(true)));
    } catch (const Error& error) {
        std::fprintf(stderr, "Unexpected Lua error: %s\n", error.what());
        ++failures;
    }
}

struct TestDirectory {
    fs::path path = fs::temp_directory_path() /
        ("ccamr-loading-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestDirectory() { fs::create_directory(path); }
    ~TestDirectory() {
        std::error_code error;
        fs::remove_all(path, error);
    }
};

void write(const fs::path& path, std::string_view source) {
    std::ofstream out(path, std::ios::binary);
    out.write(source.data(), static_cast<std::streamsize>(source.size()));
    CHECK(static_cast<bool>(out));
}

}  // namespace

int main() {
    expect_true(R"(
        local env = {seed = 40}
        local chunk = assert(load("seed = seed + 1; return seed, ...", "=eval", "t", env))
        local a, b = chunk(17)
        local c = chunk()
        local is_nil = assert(load("return _ENV", nil, nil, nil))() == nil
        local count = select("#", load("return 1"))
        local g = assert(load("return _G"))()
        return is_nil and a == 41 and b == 17 and c == 42 and env.seed == 42
               and count == 1 and g == _G and seed == nil
    )");
    expect_true(R"(
        local i, pieces = 0, {"ret", "urn ", 20, "+22", "", "unexpected"}
        local fn = assert(load(function()
            i = i + 1
            collectgarbage("collect")
            return pieces[i]
        end))
        local bad, msg = load(function() return true end)
        local failed, why = load(function() error("reader failed", 0) end)
        local obj_failed, obj_error = load(function() error({}, 0) end)
        local after = assert(load(function() return nil end))
        return fn() == 42 and i == 5 and bad == nil and msg:find("must return a string")
               and failed == nil and why == "reader failed" and select("#", after()) == 0
               and obj_failed == nil and obj_error:find("table value") ~= nil
    )");
    expect_true(R"(
        local f, msg = load("\nlocal =", "@syntax.lua")
        local t, why = load("return 1", nil, "b")
        local b, rejected = load("\27Lua", nil, "t")
        local u, unsupported = load("\27Lua", nil, "b")
        local local_chunk = assert(load('\nerror("boom")', "=dynamic"))
        local ok, err = pcall(local_chunk)
        local invalid = pcall(load, {})
        return f == nil and msg:find("syntax.lua:2:", 1, true)
               and t == nil and why:find("text chunk")
               and b == nil and rejected:find("binary chunk")
               and u == nil and unsupported:find("truncated chunk")
               and not ok and err == "dynamic:2: boom" and not invalid
    )");
    expect_true(R"(
        local co = coroutine.create(function()
            local ok, f = pcall(load, function() return "" end)
            local read, err = load(function() coroutine.yield() end)
            return ok and type(f) == "function" and read == nil
                   and err:find("yield across a C%-call boundary") ~= nil
        end)
        local resumed, passed = coroutine.resume(co)
        return resumed and passed and coroutine.status(co) == "dead"
    )");

    {
        auto retained = run_retained(R"(
            local f = assert(load("local n = 0; return function(d) n=n+d; return n end"))
            local nested = f()
            f = nil
            collectgarbage("collect")
            return nested
        )");
        CHECK(raw_equal(retained.call({Value(std::int64_t{40})}), Value(std::int64_t{40})));
        CHECK(raw_equal(retained.call({Value(std::int64_t{2})}), Value(std::int64_t{42})));
    }
    {
        StateOptions options;
        options.limits.source_bytes = 512;
        CHECK(raw_equal(run(R"(
            local f, msg = load(string.rep(" ", 513))
            local r, err = load(function() return string.rep(" ", 256) end)
            return f == nil and msg:find("byte limit") and r == nil
                   and err:find("byte limit") ~= nil
        )", options), Value(true)));
    }
    {
        StateOptions options;
        options.heap_budget = 16000;
        CHECK(raw_equal(run(R"(
            for i=1,20 do
                assert(load("return " .. i))
                collectgarbage("collect")
            end
            local ok, msg = pcall(load, "return '" .. string.rep("x", 20000) .. "'")
            return not ok and msg:find("allocation budget") ~= nil
        )", options), Value(true)));
    }

    {
        std::FILE* input = std::tmpfile();
        CHECK(input != nullptr);
        if (!input) return 1;
        State stream_state;
        stream_state.set_global("answer", Value(std::int64_t{12}));
        stdlib::HostPolicy policy;
        policy.chunk_stdin = input;
        stdlib::install_host_policy(stream_state, policy);
        CHECK(raw_equal(run(stream_state, "return not pcall(dofile)"), Value(true)));
        policy.allow_io = true;
        stdlib::install_host_policy(stream_state, policy);
        CHECK(std::fputs("# skip launcher\nreturn answer, 5", input) >= 0);
        for (auto script : {
                "local a,b=assert(loadfile())(); return a==12 and b==5",
                "local a,b=assert(loadfile(nil,'t',{answer=42}))(); return a==42 and b==5",
                "local a,b=dofile(); return a==12 and b==5",
                "local a,b=dofile(nil); return a==12 and b==5",
                "local f,e=loadfile(nil,'b'); return f==nil and e:find('text chunk')~=nil"}) {
            std::rewind(input);
            CHECK(raw_equal(run(stream_state, script), Value(true)));
        }
        CHECK(raw_equal(run(stream_state, "return select('#', dofile()) == 0"), Value(true)));
        policy.max_bytes = 3;
        stdlib::install_host_policy(stream_state, policy);
        std::rewind(input);
        CHECK(raw_equal(run(stream_state, "local f,e=loadfile(); return f==nil and e:find('byte limit')~=nil"), Value(true)));
        std::fclose(input);
    }

    TestDirectory root;
    TestDirectory outside;
    write(root.path / "eval.lua", "\xef\xbb\xbf# a launcher line\nreturn answer, 5\n");
    write(root.path / "module.lua", "local n, path = ...; return {name=n, path=path}\n");
    write(root.path / "bad.lua", "\nlocal =\n");
    write(root.path / "typed.lua", "\nlocal n: Int64 = '42'; return {n = n}\n");
    write(root.path / "yield.lua", "local x = coroutine.yield(7); return x, 9");
    write(root.path / "large.lua", std::string(129, ' '));
    write(outside.path / "other.lua", "return 99");

    State state;
    state.set_global("root", Value(root.path.string()));
    state.set_global("outside", Value((outside.path / "other.lua").string()));
    CHECK(raw_equal(run(state, R"(
        local a, b = pcall(loadfile, outside)
        local c, d = pcall(dofile, outside)
        local e, f = pcall(require, "debug")
        return not a and not c and b:find("denied") and d:find("denied")
               and not e and f:find("module capability denied") ~= nil
    )"), Value(true)));
    ccamr::HostCapabilities capabilities;
    capabilities.modules = true;
    state.set_capabilities(capabilities);
    CHECK(raw_equal(run(state, R"(
        package.path = root .. "/?.lua"
        local cached, extra = require("debug")
        local file_ok, message = pcall(require, "module")
        local read_ok = pcall(loadfile, root .. "/module.lua")
        return cached == debug and extra == nil and not file_ok and not read_ok
               and message:find("read root") ~= nil
    )"), Value(true)));
    auto policy = stdlib::HostPolicy::development(root.path.string());
    policy.max_bytes = 128;
    stdlib::install_host_policy(state, policy);
    CHECK(raw_equal(run(state, R"(
        answer = 12
        local p = root .. "/eval.lua"
        local f = assert(loadfile(p, "t", {answer=42}))
        local a, b = f()
        local c, d = dofile(p)
        local x, denied = pcall(loadfile, outside)
        local missing, why = loadfile(root .. "/missing.lua")
        local bad, err = loadfile(root .. "/bad.lua")
        local big, limit = loadfile(root .. "/large.lua")
        local no_stdin, reason = loadfile()
        return a == 42 and b == 5 and c == 12 and d == 5
               and not x and denied:find("denied")
               and missing == nil and why:find("cannot open")
               and bad == nil and err:find("bad.lua:2:", 1, true)
               and big == nil and limit:find("byte limit")
               and no_stdin == nil and reason:find("stdin") ~= nil
    )"), Value(true)));
    CHECK(raw_equal(run(state, R"(
        local co = coroutine.create(function() return dofile(root .. "/yield.lua") end)
        local ok, first = coroutine.resume(co)
        local done, a, b = coroutine.resume(co, 8)
        return ok and first == 7 and done and a == 8 and b == 9
    )"), Value(true)));

    policy.allow_io = false;  // Module search has independent capabilities.
    stdlib::install_host_policy(state, policy);
    state.register_value(stdlib::package::kPathKey, Value((root.path / "?.lua").string()));
    CHECK(raw_equal(run(state, R"(
        local m = require("module")
        return m.name == "module"
    )"), Value(true)));
    CHECK(raw_equal(run(state, R"(
        package.path = root .. "/?.lua"
        local m, data = require("module")
        collectgarbage("collect")
        local first, extra = require("module")
        package.preload.pre = function(name, path)
            assert(name == "pre" and path == ":preload:")
            package.loaded[name] = {value = 42}
        end
        local pre, where = require("pre")
        local bad, err = pcall(require, "bad")
        local miss = pcall(require, "missing")
        local no_io = pcall(loadfile, root .. "/module.lua")
        local pre_ok, result = coroutine.resume(coroutine.create(function()
            package.preload.inner = function() return {value=42} end
            return pcall(require, "inner")
        end))
        return m == first and extra == nil and m.name == "module" and m.path == data
               and data == root .. "/module.lua" and pre.value == 42 and where == ":preload:"
               and not bad and err:find("bad.lua:2:", 1, true) and not miss and not no_io
               and pre_ok and result and require("string") == string
    )"), Value(true)));

    constexpr std::string_view load_typed = R"(
        package.path = root .. "/?.lua"
        meta.set_library_path(root)
        local path = root .. "/typed.lua"
        local f, load_error = loadfile(path)
        local ran, result = pcall(dofile, path)
        local required, module = pcall(require, 'typed')
        local found, library = pcall(meta.load_library, 'typed')
        if f then
            return f().n == '42' and ran and result.n == '42' and
                   required and module.n == '42' and found and library.n == '42'
        end
        return load_error:find('typed.lua:2:', 1, true) ~= nil and
               not ran and result:find('typed.lua:2:', 1, true) ~= nil and
               not required and module:find('typed.lua:2:', 1, true) ~= nil and
               not found and library:find('did not compile', 1, true) ~= nil
    )";
    policy.allow_io = true;
    stdlib::install_host_policy(state, policy);
    CHECK(raw_equal(run(state, load_typed), Value(true)));
    StateOptions checked_options;
    checked_options.check_types = true;
    State checked_state(checked_options);
    checked_state.set_global("root", Value(root.path.string()));
    stdlib::install_host_policy(checked_state, policy);
    CHECK(raw_equal(run(checked_state, load_typed), Value(true)));

    return failures == 0 ? 0 : 1;
}
