// File-handle userdata and method tests (owner: Edsger, task-3).
// Standalone: plain checks, no framework, exits non-zero on failure.
#include "ccamr/host_policy.hpp"
#include "ccamr/stdlib_io.hpp"
#include "ccamr/vm.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>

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

ccamr::StateOptions options_for(const fs::path& root) {
    ccamr::StateOptions options;
    options.capabilities =
        ccamr::stdlib::HostPolicy::development(root.string()).to_capabilities();
    return options;
}

std::int64_t as_integer(const ccamr::Value& value) {
    const auto* i = std::get_if<std::int64_t>(&value.storage());
    return i == nullptr ? -999999 : *i;
}

ccamr::Program program(std::string_view source) {
    return ccamr::compile(source, ccamr::Limits{});
}

/// Runs `source` and returns the first result. A fresh Machine owns the heap.
ccamr::Value execute(ccamr::State& state, std::string_view source) {
    const ccamr::Program compiled = program(source);
    return ccamr::state_execute(state, compiled);
}

template <class F>
bool throws_with(F&& f, std::string_view needle) {
    try {
        f();
    } catch (const std::exception& error) {
        return std::string(error.what()).find(needle) != std::string::npos;
    }
    return false;
}

std::string quote(const fs::path& path) {
    return "'" + path.string() + "'";
}

}  // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / "ccamr_io_userdata_test";
    fs::remove_all(root);
    fs::create_directories(root);

    // ---- open / write / seek / read round trip, both method spellings ------
    {
        ccamr::State state(options_for(root));
        const fs::path path = root / "roundtrip.txt";
        const std::string script =
            "local f = assert(io.open(" + quote(path) + ", 'w+'))\n"
            "assert(io.type(f) == 'file')\n"
            "assert(type(f.read) == 'function' and type(f.write) == 'function')\n"
            "assert(type(f:__tostring()) == 'string')\n"
            "assert(f:__tostring():sub(1, 6) == 'file (')\n"
            "assert(f:write('12 3.5\\nhello\\nlast'))\n"
            "assert(f.write(f, ''))\n"
            "assert(f:flush())\n"
            "assert(f:seek('set', 0) == 0)\n"
            "local a, b = f:read('*n', '*n')\n"
            "assert(a == 12 and b == 3.5, tostring(a) .. ',' .. tostring(b))\n"
            "assert(f:read('*l') == '')\n"
            "assert(f.read(f, '*l') == 'hello')\n"
            "assert(f:read('*L') == 'last')\n"
            "assert(f:read('*l') == nil)\n"
            "assert(f:seek('set', 0) == 0)\n"
            "assert(f:read('*a'):sub(1, 2) == '12')\n"
            "assert(f:seek('end', 0) > 0)\n"
            "assert(f:close())\n"
            "assert(io.type(f) == 'closed file')\n"
            "assert(f:__tostring() == 'file (closed)')\n"
            "return 1";
        CHECK(as_integer(execute(state, script)) == 1);
        std::ifstream in(path);
        std::string body((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
        CHECK(body == "12 3.5\nhello\nlast");
    }

    // ---- exact Lua `*n` scanning rules ------------------------------------
    {
        ccamr::State state(options_for(root));
        const fs::path path = root / "numbers.txt";
        {
            std::ofstream out(path, std::ios::binary);
            out << "  -7 +0x10 3.25e2 .5 12abc";
        }
        const std::string script =
            "local f = assert(io.open(" + quote(path) + ", 'r'))\n"
            "local a = f:read('*n')\n"
            "local b = f:read('*n')\n"
            "local c = f:read('*n')\n"
            "local d = f:read('*n')\n"
            "local e = f:read('*n')\n"
            "local tail = f:read('*a')\n"
            "f:close()\n"
            "assert(a == -7, tostring(a))\n"
            "assert(b == 16, tostring(b))\n"
            "assert(c == 325.0, tostring(c))\n"
            "assert(d == 0.5, tostring(d))\n"
            "assert(e == 12, tostring(e))\n"
            "assert(tail == 'abc', tail)\n"
            "return 1";
        CHECK(as_integer(execute(state, script)) == 1);

        std::ofstream bad(path, std::ios::binary | std::ios::trunc);
        bad << "abc 5";
        bad.close();
        const std::string invalid =
            "local f = assert(io.open(" + quote(path) + ", 'r'))\n"
            "assert(f:read('*n') == nil)\n"
            "assert(f:read('*n') == nil)\n"
            "assert(f:read('*a') == 'abc 5')\n"
            "f:close()\n"
            "return 1";
        CHECK(as_integer(execute(state, invalid)) == 1);
    }

    // ---- io.lines: real iterator, formats, break closes the file ----------
    {
        ccamr::State state(options_for(root));
        const fs::path path = root / "lines.txt";
        {
            std::ofstream out(path, std::ios::binary);
            out << "1 2\n3 4\n";
        }
        const std::string script =
            "local sum = 0\n"
            "for a, b in io.lines(" + quote(path) + ", '*n', '*n') do\n"
            "  sum = sum + a + b\n"
            "end\n"
            "assert(sum == 10, tostring(sum))\n"
            "local count = 0\n"
            "for line in io.lines(" + quote(path) + ") do\n"
            "  count = count + 1\n"
            "  break\n"
            "end\n"
            "assert(count == 1)\n"
            "local f = assert(io.open(" + quote(path) + ", 'r'))\n"
            "local it, st = f:lines('*l')\n"
            "assert(type(it) == 'function')\n"
            "local number = f:lines('*n')\n"
            "assert(st == nil and it() == '1 2' and number() == 3)\n"
            "f:close()\n"
            "local read, state, control, handle = io.lines(" + quote(path) + ")\n"
            "assert(state == nil and control == nil and io.type(handle) == 'file')\n"
            "assert(read() == '1 2' and read() == '3 4' and read() == nil)\n"
            "assert(io.type(handle) == 'closed file' and not pcall(read))\n"
            "return 1";
        CHECK(as_integer(execute(state, script)) == 1);
        // The `break` closing value is honoured: no handle remains open.
        CHECK(ccamr::stdlib::open_file_count(state) == 0);
    }

    // ---- io.type on non-files, io.input/io.output per-state state ----------
    {
        std::FILE* input = std::tmpfile();
        CHECK(input != nullptr);
        if (input) {
            std::fputs("one\ntwo\nthree\n", input);
            std::rewind(input);
            auto options = options_for(root);
            options.capabilities.chunk_stdin = input;
            ccamr::State state(options);
            CHECK(as_integer(execute(state, R"(
                assert(io.input() == io.stdin and io.output() == io.stdout)
                assert(io.read() == 'one' and io.stdin:read() == 'two')
                for line in io.stdin:lines() do assert(line == 'three') end
                local ok, err = io.stdin:close()
                assert(ok == nil and err == 'cannot close standard file')
                assert(io.type(io.stdin) == 'file' and io.write('') == io.stdout)
                local keep = io.input()
                io.stdin = nil
                collectgarbage()
                assert(io.input() == keep)
                return 1
            )")) == 1);
            std::rewind(input);
            CHECK(std::fgetc(input) == 'o');  // teardown did not close the borrowed stream
            std::fclose(input);
        }
        ccamr::State no_input(options_for(root));
        CHECK(throws_with([&] { execute(no_input, "return io.stdin:read()"); }, "no host stdin"));
        CHECK(throws_with([&] { execute(no_input, "for l in io.lines() do end"); }, "no host stdin"));
    }
    {
        ccamr::State first(options_for(root));
        ccamr::State second(options_for(root));
        const fs::path one = root / "one.txt";
        const fs::path two = root / "two.txt";
        const auto script_for = [](const fs::path& p) -> std::string {
            return "local f = assert(io.output(" + quote(p) + "))\n"
                   "assert(io.type(f) == 'file')\n"
                   "assert(io.output() == f)\n"
                   "assert(f:write('state'))\n"
                   "assert(io.write('') == f)\n"
                   "assert(f:close())\n"
                   "assert(io.type(f) == 'closed file')\n"
                   "assert(io.type(42) == nil and io.type('x') == nil)\n"
                   "return 1";
        };
        CHECK(as_integer(execute(first, script_for(one))) == 1);
        CHECK(as_integer(execute(second, script_for(two))) == 1);
        CHECK(fs::file_size(one) == 5 && fs::file_size(two) == 5);
    }

    // ---- double close and use-after-close are explicit errors -------------
    {
        ccamr::State state(options_for(root));
        const fs::path path = root / "closed.txt";
        const std::string setup =
            "local f = assert(io.open(" + quote(path) + ", 'w'))\n"
            "assert(f:close())\n"
            "return 1";
        CHECK(as_integer(execute(state, setup)) == 1);
        CHECK(throws_with(
            [&] {
                ccamr::State s(options_for(root));
                execute(s, "local f = assert(io.open(" + quote(path) + ", 'r'))\n"
                       "f:close()\n"
                       "f:close()\n"
                       "return 1");
            },
            "closed file"));
        CHECK(throws_with(
            [&] {
                ccamr::State s(options_for(root));
                execute(s, "local f = assert(io.open(" + quote(path) + ", 'r'))\n"
                       "f:close()\n"
                       "return f:read('*l')");
            },
            "closed file"));
    }

    // ---- <close> invokes __close ------------------------------------------
    {
        ccamr::State state(options_for(root));
        const fs::path path = root / "toclose.txt";
        const std::string script =
            "local f = assert(io.open(" + quote(path) + ", 'w'))\n"
            "do\n"
            "  local x <close> = f\n"
            "  assert(x:write('closed by scope'))\n"
            "end\n"
            "assert(io.type(f) == 'closed file')\n"
            "return 1";
        CHECK(as_integer(execute(state, script)) == 1);
        CHECK(fs::file_size(path) == 15);
    }

    // ---- __gc closes an unreferenced handle -------------------------------
    {
        ccamr::State state(options_for(root));
        const fs::path path = root / "gc.txt";
        const std::string script =
            "for i = 1, 12 do\n"
            "  local f = assert(io.open(" + quote(path) + ", 'w'))\n"
            "  assert(f:write('x'))\n"
            "end\n"
            "collectgarbage('collect')\n"
            "return 1";
        CHECK(as_integer(execute(state, script)) == 1);
        // The last loop local may still occupy a live frame slot; every
        // earlier handle must have been finalized and closed.
        CHECK(ccamr::stdlib::open_file_count(state) <= 1);
    }

    // ---- denied capability returns the documented policy error ------------
    {
        ccamr::State sandbox;
        CHECK(throws_with(
            [&] {
                execute(sandbox, "return io.open(" + quote(root / "denied.txt") + ", 'r')");
            },
            "io capability denied"));
        CHECK(throws_with(
            [&] {
                execute(sandbox, "return io.popen('true')");
            },
            "io.popen"));
        CHECK(throws_with(
            [&] {
                execute(sandbox, "return io.lines(" + quote(root / "denied.txt") + ")");
            },
            "io capability denied"));
    }

    // ---- many handles: open/close churn (ASan-friendly) -------------------
    {
        ccamr::State state(options_for(root));
        const fs::path path = root / "churn.txt";
        const std::string script =
            "local f = assert(io.open(" + quote(path) + ", 'w+'))\n"
            "assert(f:write('churn'))\n"
            "assert(f:close())\n"
            "for i = 1, 200 do\n"
            "  local h = assert(io.open(" + quote(path) + ", 'r'))\n"
            "  assert(h:read('*a') == 'churn')\n"
            "  assert(h:close())\n"
            "end\n"
            "return 1";
        CHECK(as_integer(execute(state, script)) == 1);
        CHECK(ccamr::stdlib::open_file_count(state) == 0);
    }

    fs::remove_all(root);
    if (failures != 0) {
        std::cerr << failures << " io userdata test check(s) failed\n";
        return 1;
    }
    std::cout << "io userdata tests passed\n";
    return 0;
}
