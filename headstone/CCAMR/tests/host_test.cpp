// Host-library and capability-policy tests (owner: Dennis, task-12).
// Standalone: plain checks, no framework, exits non-zero on failure.
#include "ccamr/host_policy.hpp"
#include "ccamr/vm.hpp"
#include "ccamr/stdlib_coroutine.hpp"
#include "ccamr/stdlib_debug.hpp"
#include "ccamr/stdlib_io.hpp"
#include "ccamr/stdlib_os.hpp"
#include "ccamr/stdlib_package.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failures = 0;

void check(bool ok, const char* what, int line) {
    if (!ok) {
        std::cerr << "FAIL line " << line << ": " << what << "\n";
        ++failures;
    }
}
#define CHECK(x) check((x), #x, __LINE__)

template <class F>
bool denied(F&& f, std::string_view needle, ccamr::ErrorKind kind = ccamr::ErrorKind::unsupported) {
    try {
        f();
    } catch (const ccamr::StateError& error) {
        const std::string message = error.what();
        if (error.kind() != kind) return false;
        return message.find(needle) != std::string::npos;
    } catch (const ccamr::Error& error) {
        if (kind != ccamr::ErrorKind::runtime) return false;
        return std::string(error.what()).find(needle) != std::string::npos;
    } catch (...) {
    }
    return false;
}

using Args = std::vector<ccamr::Value>;
using Results = ccamr::stdlib::ResultList;

Results call(ccamr::State& state, const char* name, const Args& args = {}) {
    const ccamr::NativeFn* fn = state.find_function(name);
    if (fn == nullptr) throw std::runtime_error(std::string("missing function ") + name);
    return {(*fn)(state, std::span<const ccamr::Value>(args.data(), args.size()), {})};
}

/// Full result list, bypassing the single-value NativeFn adapter.
Results multi(ccamr::State& state, const char* name, const Args& args = {}) {
    const std::span<const ccamr::Value> view(args.data(), args.size());
    Results out;
    if (ccamr::stdlib::io::dispatch(name, state, view, {}, out)) return out;
    if (ccamr::stdlib::os::dispatch(name, state, view, {}, out)) return out;
    if (ccamr::stdlib::package::dispatch(name, state, view, {}, out)) return out;
    if (ccamr::stdlib::coroutine::dispatch(name, state, view, {}, out)) return out;
    if (ccamr::stdlib::debug::dispatch(name, state, view, {}, out)) return out;
    throw std::runtime_error(std::string("missing function ") + name);
}

void register_all(ccamr::State& state) {
    ccamr::stdlib::io::register_library(state);
    ccamr::stdlib::os::register_library(state);
    ccamr::stdlib::package::register_library(state);
    ccamr::stdlib::coroutine::register_library(state);
    ccamr::stdlib::debug::register_library(state);
}

ccamr::stdlib::HostPolicy rooted(const fs::path& root) {
    ccamr::stdlib::HostPolicy policy;
    policy.allow_io = true;
    policy.read_roots = {root.string()};
    policy.write_roots = {root.string()};
    policy.allow_env = true;
    policy.allow_clock = true;
    policy.allow_modules = true;
    policy.max_open_files = 8;
    policy.max_bytes = 4096;
    return policy;
}

std::int64_t as_integer(const ccamr::Value& value) {
    const auto* i = std::get_if<std::int64_t>(&value.storage());
    return i == nullptr ? -999999 : *i;
}

const std::string& as_string(const ccamr::Value& value) {
    static const std::string empty;
    const auto* s = std::get_if<std::string>(&value.storage());
    return s == nullptr ? empty : *s;
}

bool write_file(const fs::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(out);
}

int loader_calls = 0;
ccamr::Value fake_loader(ccamr::State&, std::span<const ccamr::Value> args, ccamr::Span) {
    ++loader_calls;
    return ccamr::Value("loaded:" + as_string(args[0]));
}
ccamr::Value seam_frames(ccamr::State&, std::span<const ccamr::Value>, ccamr::Span) {
    return ccamr::Value("\t[C]: in ?");
}

}  // namespace


int main() {
    const fs::path root = fs::temp_directory_path() / "ccamr_host_test";
    fs::remove_all(root);
    fs::create_directories(root);

    // ---- policy denials, one per capability -----------------------------
    {
        ccamr::State bare;
        register_all(bare);
        // Capabilities are deny-by-default, so a bare state is already
        // sandboxed without any registration/installation step.
        CHECK(denied([&] { call(bare, "io.open", {ccamr::Value((root / "x").string())}); },
                     "io capability denied"));
        CHECK(denied([&] { call(bare, "os.time"); }, "clock capability denied"));
    }
    {
        ccamr::State sandbox;
        register_all(sandbox);
        ccamr::stdlib::install_host_policy(sandbox, ccamr::stdlib::HostPolicy::sandboxed());
        CHECK(denied([&] { call(sandbox, "io.open", {ccamr::Value((root / "x").string())}); },
                     "io capability denied"));
        CHECK(denied([&] { call(sandbox, "os.getenv", {ccamr::Value("PATH")}); },
                     "environment capability denied"));
        CHECK(denied([&] { call(sandbox, "os.time"); }, "clock capability denied"));
        CHECK(denied([&] { call(sandbox, "package.searchpath", {ccamr::Value("m")}); },
                     "module capability denied"));
        CHECK(denied([&] { call(sandbox, "os.execute", {ccamr::Value("true")}); },
                     "process capability denied"));
        CHECK(denied([&] { call(sandbox, "os.exit", {ccamr::Value(0)}); },
                     "process capability denied"));
        CHECK(denied([&] { call(sandbox, "io.tmpfile"); }, "io capability denied"));
        CHECK(denied([&] { call(sandbox, "debug.sethook"); }, "debug.sethook"));
        CHECK(denied([&] { call(sandbox, "coroutine.wrap"); }, "coroutine.wrap"));
        CHECK(denied([&] { call(sandbox, "coroutine.status", {ccamr::Value("t")}); },
                     "coroutine.status"));
    }

    // ---- io allowed but no roots -> path denial, not silent fallback -----
    {
        ccamr::State state;
        register_all(state);
        ccamr::stdlib::HostPolicy policy;
        policy.allow_io = true;
        policy.max_bytes = 16;
        ccamr::stdlib::install_host_policy(state, policy);
        for (const char* mode : {"r", "w"}) {
            const auto opened = multi(state, "io.open", {ccamr::Value((root / "x").string()),
                                                         ccamr::Value(mode)});
            CHECK(opened.size() == 3 && opened[0].is_nil() &&
                  as_string(opened[1]).find("denied by host policy") != std::string::npos &&
                  opened[2].as_integer() && *opened[2].as_integer() == EACCES);
        }
        CHECK(denied([&] { call(state, "os.remove", {ccamr::Value((root / "x").string())}); },
                     "write denied"));
    }

    // ---- tmpfile / seek / read-format round trip -------------------------
    {
        ccamr::State state;
        register_all(state);
        CHECK(ccamr::stdlib::install_host_policy(state, rooted(root)));
        const std::string path = (root / "data.txt").string();
        Results opened = call(state, "io.open", {ccamr::Value(path), ccamr::Value("w+")});
        CHECK(opened.size() == 1);
        const ccamr::Value handle = opened[0];
        CHECK(call(state, "io.type", {handle})[0].type() == std::string_view("string"));
        CHECK(as_string(call(state, "io.type", {handle})[0]) == "file");
        CHECK(call(state, "io.write",
                   {handle, ccamr::Value("12 3.5\n"), ccamr::Value("hello\n"), ccamr::Value("last")})
                  .size() == 1);
        CHECK(as_integer(call(state, "io.seek", {handle, ccamr::Value("set"), ccamr::Value(0)})[0]) == 0);
        Results numbers = multi(state, "io.read", {handle, ccamr::Value("*n"), ccamr::Value("*n")});
        CHECK(numbers.size() == 2 && as_integer(numbers[0]) == 12);
        const auto* real = std::get_if<double>(&numbers[1].storage());
        CHECK(real != nullptr && *real == 3.5);
        CHECK(as_string(call(state, "io.read", {handle, ccamr::Value("*l")})[0]) == "");
        CHECK(as_string(call(state, "io.read", {handle, ccamr::Value("*l")})[0]) == "hello");
        CHECK(as_string(call(state, "io.read", {handle, ccamr::Value("*L")})[0]) == "last");
        CHECK(call(state, "io.read", {handle, ccamr::Value("*l")})[0].is_nil());
        call(state, "io.seek", {handle, ccamr::Value("set"), ccamr::Value(0)});
        CHECK(call(state, "io.read", {handle, ccamr::Value("*a")})[0].type() ==
              std::string_view("string"));
        CHECK(call(state, "io.seek", {handle, ccamr::Value("end"), ccamr::Value(0)})[0].type() ==
              std::string_view("number"));
        CHECK(call(state, "io.flush", {handle})[0].truthy());
        CHECK(call(state, "io.setvbuf", {handle, ccamr::Value("no")})[0].truthy());
        CHECK(call(state, "io.close", {handle})[0].truthy());
        CHECK(as_string(call(state, "io.type", {handle})[0]) == "closed file");
        CHECK(denied([&] { call(state, "io.read", {handle}); }, "closed file",
                     ccamr::ErrorKind::runtime));
        CHECK(denied([&] { call(state, "io.lines"); }, "io.lines"));

        // tmpfile round trip
        const ccamr::Value temp = call(state, "io.tmpfile")[0];
        CHECK(as_string(call(state, "io.type", {temp})[0]) == "file");
        call(state, "io.write", {temp, ccamr::Value("tmp")});
        call(state, "io.seek", {temp, ccamr::Value("set"), ccamr::Value(std::int64_t{0})});
        CHECK(as_string(call(state, "io.read", {temp, ccamr::Value("*a")})[0]) == "tmp");
        CHECK(call(state, "io.close", {temp})[0].truthy());

        // default output/input
        const std::string default_path = (root / "default.txt").string();
        const ccamr::Value out_handle =
            call(state, "io.output", {ccamr::Value(default_path)})[0];
        CHECK(as_string(call(state, "io.output")[0]) == as_string(out_handle));
        call(state, "io.write", {ccamr::Value("via-default")});
        call(state, "io.close");
        const ccamr::Value in_handle = call(state, "io.input", {ccamr::Value(default_path)})[0];
        CHECK(as_string(call(state, "io.input")[0]) == as_string(in_handle));
        CHECK(as_string(call(state, "io.read", {ccamr::Value("*a")})[0]) == "via-default");
        call(state, "io.close", {in_handle});
        state.register_value(ccamr::stdlib::io::kDefaultOutput,
                             ccamr::Value(ccamr::stdlib::io::detail::handle_value("0")));
        state.register_value(ccamr::stdlib::io::kDefaultInput,
                             ccamr::Value(ccamr::stdlib::io::detail::handle_value("2")));
    }

    // ---- io error paths and limits ---------------------------------------
    {
        ccamr::State state;
        register_all(state);
        ccamr::stdlib::HostPolicy policy = rooted(root);
        policy.max_bytes = 8;
        policy.max_open_files = 2;
        ccamr::stdlib::install_host_policy(state, policy);

        Results missing = multi(state, "io.open", {ccamr::Value((root / "missing.txt").string())});
        CHECK(missing.size() == 2 && missing[0].is_nil() && !as_string(missing[1]).empty());

        const ccamr::Value big_path((root / "big.txt").string());
        const ccamr::Value big = call(state, "io.open", {big_path, ccamr::Value("w+")})[0];
        CHECK(denied([&] { call(state, "io.write", {big, ccamr::Value("123456789")}); },
                     "max_bytes", ccamr::ErrorKind::limit));

        const ccamr::Value second =
            call(state, "io.open", {ccamr::Value((root / "two.txt").string()), ccamr::Value("w")})[0];
        CHECK(denied([&] {
                  call(state, "io.open",
                       {ccamr::Value((root / "three.txt").string()), ccamr::Value("w")});
              },
              "max_open_files", ccamr::ErrorKind::limit));
        call(state, "io.close", {big});
        call(state, "io.close", {second});

        CHECK(denied([&] { call(state, "io.seek", {big, ccamr::Value("bogus")}); },
                     "closed file", ccamr::ErrorKind::runtime));
        const ccamr::Value fresh =
            call(state, "io.open", {ccamr::Value((root / "fresh.txt").string()), ccamr::Value("w+")})[0];
        call(state, "io.write", {fresh, ccamr::Value("x")});
        CHECK(denied([&] { call(state, "io.seek", {fresh, ccamr::Value("bogus")}); },
                     "invalid option", ccamr::ErrorKind::runtime));
        CHECK(denied([&] { call(state, "io.read", {fresh, ccamr::Value(std::int64_t{9})}); },
                     "max_bytes", ccamr::ErrorKind::limit));
        CHECK(denied([&] { call(state, "io.read"); },
                     "stdin is not available"));
        call(state, "io.close", {fresh});
    }

    // ---- package: searchpath, require cache and policy bounds ------------
    {
        ccamr::State state;
        register_all(state);
        CHECK(ccamr::stdlib::install_host_policy(state, rooted(root)));
        state.register_function("__ccamr.host.load", &fake_loader);
        const fs::path pkg = root / "pkg";
        fs::create_directories(pkg);
        CHECK(write_file(pkg / "foo.lua", "return 1\n"));
        const std::string path = (pkg / "?.lua").string();
        Results found = multi(state, "package.searchpath",
                              {ccamr::Value("foo"), ccamr::Value(path)});
        CHECK(found.size() == 1 && as_string(found[0]) == (pkg / "foo.lua").string());
        Results outside = multi(state, "package.searchpath",
                                {ccamr::Value("foo"), ccamr::Value("/etc/?.lua")});
        CHECK(outside.size() == 2 && outside[0].is_nil());
        CHECK(as_string(outside[1]).find("no candidate") != std::string::npos);

        state.register_value("__ccamr.package.path", ccamr::Value(path));
        loader_calls = 0;
        Results loaded = multi(state, "require", {ccamr::Value("foo")});
        CHECK(loaded.size() == 1 && as_string(loaded[0]) == "loaded:return 1\n");
        CHECK(loader_calls == 1);
        Results cached = multi(state, "require", {ccamr::Value("foo")});
        CHECK(cached.size() == 1 && as_string(cached[0]) == "loaded:return 1\n");
        CHECK(loader_calls == 1);
        CHECK(denied([&] { call(state, "require", {ccamr::Value("missing")}); }, "not found",
                     ccamr::ErrorKind::runtime));
    }
    {
        ccamr::State no_loader;
        register_all(no_loader);
        CHECK(ccamr::stdlib::install_host_policy(no_loader, rooted(root)));
        no_loader.register_value("__ccamr.package.path",
                                 ccamr::Value((root / "pkg" / "?.lua").string()));
        CHECK(denied([&] { call(no_loader, "require", {ccamr::Value("foo")}); },
                     "chunk loader seam"));
    }

    // ---- os: gated operations, rename/remove, honest refusals -------------
    {
        ccamr::State state;
        register_all(state);
        CHECK(ccamr::stdlib::install_host_policy(state, rooted(root)));
        CHECK(call(state, "os.time")[0].type() == std::string_view("number"));
        CHECK(as_string(call(state, "os.date", {ccamr::Value("%Y")})[0]).size() == 4);
        CHECK(call(state, "os.clock")[0].type() == std::string_view("number"));
        const Results difference = call(state, "os.difftime",
                                        {ccamr::Value(std::int64_t{10}),
                                         ccamr::Value(std::int64_t{4})});
        const auto* diff = std::get_if<double>(&difference[0].storage());
        CHECK(diff != nullptr && *diff == 6.0);
        CHECK(call(state, "os.getenv", {ccamr::Value("CCAMR_HOST_TEST_UNSET")})[0].is_nil());
        CHECK(as_string(call(state, "os.setlocale")[0]) == "C");
        CHECK(call(state, "os.setlocale", {ccamr::Value("fr_FR")})[0].is_nil());
        CHECK(denied([&] { call(state, "os.setlocale", {ccamr::Value("C"), ccamr::Value("bad")}); },
                     "invalid option", ccamr::ErrorKind::runtime));
        const fs::path from = root / "from.txt";
        const fs::path to = root / "to.txt";
        CHECK(write_file(from, "x"));
        CHECK(call(state, "os.rename", {ccamr::Value(from.string()), ccamr::Value(to.string())})[0]
                  .truthy());
        CHECK(fs::exists(to));
        CHECK(call(state, "os.remove", {ccamr::Value(to.string())})[0].truthy());
        CHECK(!fs::exists(to));
        CHECK(denied([&] { call(state, "os.remove", {ccamr::Value("/tmp/ccamr-outside")}); },
                     "write denied"));
        CHECK(as_string(call(state, "os.tmpname")[0]).find(root.string()) == 0);
    }
    {
        ccamr::State state;
        register_all(state);
        ccamr::stdlib::HostPolicy policy = rooted(root);
        policy.allow_process = true;
        ccamr::stdlib::install_host_policy(state, policy);
        CHECK(denied([&] { call(state, "os.execute", {ccamr::Value("true")}); }, "hermetic"));
        CHECK(denied([&] { call(state, "os.exit", {ccamr::Value(0)}); }, "terminating"));
    }

    // ---- os calendar tables through the VM -----------------------------
    {
        CHECK(denied([&] { ccamr::run("return os.date('!*t', 0)"); },
                     "clock capability denied"));
        CHECK(denied([&] { ccamr::run("return os.time({year=2000, month=1, day=1})"); },
                     "clock capability denied"));
        ccamr::StateOptions options;
        options.capabilities.clock = true;
        CHECK(ccamr::run(R"lua(
            local utc = os.date("!*t", "951827696")
            assert(utc.year == 2000 and utc.month == 2 and utc.day == 29)
            assert(utc.hour == 12 and utc.min == 34 and utc.sec == 56)
            assert(utc.wday == 3 and utc.yday == 60 and utc.isdst == false)
            assert(type(os.date("*t", nil)) == "table")
            assert(os.date("!*t suffix", 951827696) == "*t suffix")

            local t = {year = "2000", month = 3.0, day = 0, note = "keep"}
            local stamp = os.time(t)
            local result = os.date("*t", stamp)
            assert(math.type(stamp) == "integer")
            assert(t.year == 2000 and t.month == 2 and t.day == 29)
            assert(t.hour == 12 and t.min == 0 and t.sec == 0)
            assert(t.wday == result.wday and t.yday == result.yday and t.isdst == result.isdst)
            assert(t.wday == 3 and t.yday == 60 and type(t.isdst) == "boolean")
            assert(t.note == "keep" and os.time(result) == stamp)

            local updates = {}
            local calendar = setmetatable({}, {
                __index = {year = 2000, month = 3, day = 0},
                __newindex = function(t, key, value) updates[key] = value end
            })
            assert(os.time(calendar) == stamp)
            assert(next(calendar) == nil and updates.day == 29 and updates.hour == 12)
            assert(updates.isdst == result.isdst)
            return true
        )lua", options).truthy());
        CHECK(denied([&] { ccamr::run("return os.time(3)", options); },
                     "table expected, got number", ccamr::ErrorKind::runtime));
        CHECK(denied([&] { ccamr::run("return os.time({year=2000, month=2})", options); },
                     "field 'day' missing in date table", ccamr::ErrorKind::runtime));
        CHECK(denied([&] { ccamr::run("return os.time({year=2000, month=2.5})", options); },
                     "field 'month' is not an integer", ccamr::ErrorKind::runtime));
        CHECK(denied([&] { ccamr::run("return os.time({year=math.mininteger})", options); },
                     "field 'year' is out-of-bound", ccamr::ErrorKind::runtime));
        CHECK(denied([&] { ccamr::run("return os.date('!*t', math.maxinteger)", options); },
                     "cannot be represented", ccamr::ErrorKind::runtime));
    }

    // ---- math.type distinguishes missing arguments from non-numbers ----
    {
        CHECK(ccamr::run("return math.type(nil) == nil and math.type(true) == nil "
                         "and math.type('1') == nil and math.type({}) == nil "
                         "and math.type(1) == 'integer' and math.type(1.0) == 'float'").truthy());
        CHECK(denied([&] { ccamr::run("return math.type()"); },
                     "value expected", ccamr::ErrorKind::runtime));
    }

    // ---- coroutine through the real VM (`run`, not registry seams) --------
    {
        // `run` installs coroutine automatically, and `resume` delivers its
        // full result list: true plus the yielded value.
        const std::string text = as_string(ccamr::run(
            "local co = coroutine.create(function(a)\n"
            "  local resumed = coroutine.yield(a + 1)\n"
            "  return resumed + 10\n"
            "end)\n"
            "local ok, first = coroutine.resume(co, 1)\n"
            "assert(ok and first == 2)\n"
            "assert(coroutine.status(co) == 'suspended')\n"
            "local ok2, second = coroutine.resume(co, 5)\n"
            "assert(ok2 and second == 15)\n"
            "assert(coroutine.status(co) == 'dead')\n"
            "return 'coroutines ok'"));
        CHECK(text == "coroutines ok");
    }

    // ---- debug: traceback, getinfo without a VM, refused hooks -----------
    {
        ccamr::State state;
        register_all(state);
        CHECK(ccamr::stdlib::install_host_policy(state, rooted(root)));
        const std::string plain = as_string(call(state, "debug.traceback",
                                                 {ccamr::Value("oops")})[0]);
        CHECK(plain.find("oops") == 0);
        CHECK(plain.find("stack traceback:") != std::string::npos);
        CHECK(plain.find("no frame seam") != std::string::npos);
        state.register_function(ccamr::stdlib::debug::kFramesSeam, &seam_frames);
        const std::string framed = as_string(call(state, "debug.traceback",
                                                   {ccamr::Value("oops")})[0]);
        CHECK(framed.find("[C]: in ?") != std::string::npos);
        CHECK(denied([&] { call(state, "debug.sethook", {ccamr::Value("f")}); }, "hooks"));
        CHECK(call(state, "debug.gethook")[0].is_nil());
        // A bare `State` has no frame stack and no prototypes: `getinfo` must
        // say that the data seam is missing rather than invent a description.
        CHECK(denied([&] { call(state, "debug.getinfo", {ccamr::Value(std::int64_t{0})}); },
                     "__ccamr.debug.getinfo"));
        CHECK(denied([&] { call(state, "debug.getinfo", {ccamr::Value(std::int64_t{7})}); },
                     "retains no function or frame"));
    }

    // ---- end to end: registration, capabilities, collector --------------
    {
        // (1) `run` installs the whole standard library by itself: no host
        // library is registered by hand here.
        // (2) the default state is sandboxed, with the documented denial kind.
        CHECK(denied([&] { ccamr::run("return io.open('/tmp/ccamr-sandbox.txt', 'r')"); },
                     "io capability denied", ccamr::ErrorKind::unsupported));
        CHECK(denied([&] { ccamr::run("return os.execute('true')"); },
                     "process capability denied", ccamr::ErrorKind::unsupported));
        CHECK(denied([&] { ccamr::run("return package.loadlib('/tmp/x.so', 'f')"); },
                     "native module capability denied", ccamr::ErrorKind::unsupported));
        CHECK(denied([&] { ccamr::run("return os.getenv('PATH')"); },
                     "environment capability denied", ccamr::ErrorKind::unsupported));
        CHECK(denied([&] { ccamr::run("return os.time()"); },
                     "clock capability denied", ccamr::ErrorKind::unsupported));

        // (3) collectgarbage is routed to the collector, not a stub.
        const ccamr::Value count = ccamr::run("return collectgarbage('count')");
        CHECK(count.type() == std::string_view("number"));
        const auto* kb = std::get_if<double>(&count.storage());
        CHECK(kb != nullptr && *kb >= 0.0);
        CHECK(ccamr::run("collectgarbage(); collectgarbage('step'); "
                         "assert(collectgarbage('isrunning') == true); return 1")
                  .type() == std::string_view("number"));
        CHECK(ccamr::run("collectgarbage('incremental'); "
                         "return collectgarbage('generational') == 'incremental'").truthy());

        // (4) a table mutation performed after a collection stays alive.
        CHECK(as_integer(ccamr::run(
                  "local t = { a = 1 }\n"
                  "collectgarbage('collect')\n"
                  "t.b = { n = 2 }\n"
                  "collectgarbage('collect')\n"
                  "t.b.n = t.b.n + 3\n"
                  "collectgarbage('step')\n"
                  "assert(t.a == 1 and t.b.n == 5)\n"
                  "return t.a + t.b.n")) == 6);
    }
    {
        // (2) explicit opt-in: a `development()` policy rooted in a temp dir
        // really reads and writes. The same record drives enforcement.
        ccamr::StateOptions options;
        options.capabilities =
            ccamr::stdlib::HostPolicy::development(root.string()).to_capabilities();
        const std::string path = (root / "end_to_end.txt").string();
        const std::string source =
            "local f = assert(io.open('" + path + "', 'w'))\n"
            "assert(io.write(f, 'hermetic'))\n"
            "assert(io.close(f))\n"
            "local g = assert(io.open('" + path + "', 'r'))\n"
            "local body = assert(io.read(g, '*a'))\n"
            "assert(io.close(g))\n"
            "assert(os.getenv('CCAMR_HOST_TEST_UNSET') == nil)\n"
            "return body";
        const ccamr::Value body = ccamr::run(source, options);
        CHECK(as_string(body) == "hermetic");
        CHECK(ccamr::run(R"(
            assert(type(package.searchers) == "table")
            package.preload.preloaded = function(name, origin)
                assert(name == "preloaded")
                return origin
            end
            assert(require("preloaded") == ":preload:")
            package.searchers = {
                function() return "first search missed" end,
                function(name)
                    if name ~= "custom" then return end
                    return function(mod, data) return mod .. data end, "!"
                end,
            }
            local mod, data = require("custom")
            assert(mod == "custom!" and data == "!")
            assert(select("#", require("custom")) == 1)
            local ok, err = pcall(require, "missing")
            assert(not ok and err:find("first search missed", 1, true))
            package.searchers = 0
            ok, err = pcall(require, "missing")
            return not ok and err:find("must be a table", 1, true) ~= nil
        )", options).truthy());
        CHECK(fs::exists(root / "end_to_end.txt"));
        const ccamr::stdlib::HostPolicy projected =
            ccamr::stdlib::HostPolicy::from_capabilities(options.capabilities);
        CHECK(projected.allow_io && projected.read_roots.size() == 1);
    }
    {
        // The capability record alone is authoritative: no `install_host_policy`
        // call is needed once the record is set.
        ccamr::State state;
        register_all(state);
        state.set_capabilities(
            ccamr::stdlib::HostPolicy::development(root.string()).to_capabilities());
        CHECK(ccamr::stdlib::host_policy_of(state).allow_io);
        CHECK(state.permits(ccamr::HostCapability::io));
        const ccamr::Value opened =
            call(state, "io.open", {ccamr::Value((root / "authority.txt").string()),
                                    ccamr::Value("w")})[0];
        CHECK(as_string(opened).rfind("file:", 0) == 0);
        call(state, "io.close", {opened});
    }

    fs::remove_all(root);
    if (failures != 0) {
        std::cerr << failures << " host test check(s) failed\n";
        return 1;
    }
    std::cout << "host tests passed\n";
    return 0;
}
