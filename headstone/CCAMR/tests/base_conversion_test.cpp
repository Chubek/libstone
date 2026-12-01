#include "ccamr/vm.hpp"

#include <cstdio>
#include <string>

namespace {

std::string output;

ccamr::Value write_sink(ccamr::State&, std::span<const ccamr::Value> args, ccamr::Span) {
    output += *args[0].as_string();
    return ccamr::Value();
}

}  // namespace

int main() {
    ccamr::State state;
    state.register_function(ccamr::stdlib::detail::kHostWrite, &write_sink);
    const auto source = R"lua(
        assert(tonumber(true) == nil)
        assert(tonumber(nil) == nil)
        assert(tonumber({}) == nil)
        assert(tonumber(function() end, nil) == nil)
        assert(tonumber("1x") == nil)
        assert(tonumber("ff", "16") == 255)
        local ok, err = pcall(tonumber)
        assert(not ok and err:find("bad argument #1", 1, true))
        ok, err = pcall(tonumber, 10, 37)
        assert(not ok and err:find("string expected, got number", 1, true))
        ok, err = pcall(tonumber, "10", 37)
        assert(not ok and err:find("base out of range", 1, true))

        local calls = 0
        local object = setmetatable({name = "custom"}, {
            __tostring = function(self)
                calls = calls + 1
                return self.name, "ignored"
            end
        })
        assert(tostring(object) == "custom")
        local numeric = setmetatable({}, {__tostring = function() return 7.0 end})
        assert(tostring(numeric) == "7.0")
        local bad = setmetatable({}, {__tostring = function() return true end})
        ok, err = pcall(tostring, bad)
        assert(not ok and err:find("'__tostring' must return a string", 1, true))
        ok, err = pcall(print, bad)
        assert(not ok and err:find("'__tostring' must return a string", 1, true))

        local marker = {}
        local raises = setmetatable({}, {__tostring = function() error(marker) end})
        ok, err = pcall(tostring, raises)
        assert(not ok and err == marker)
        local proxy = setmetatable({}, {__call = function(_, self) return self.name end})
        assert(tostring(setmetatable({name = "callable"}, {__tostring = proxy})) == "callable")
        assert(tostring({}):match("^table: 0x"))
        assert(tostring(setmetatable({}, {__name = "widget"})):match("^widget: 0x"))

        getmetatable("").__tostring = function(self) return "[" .. self .. "]" end
        assert(tostring("str") == "[str]")
        tostring = function() error("print must not call the global tostring") end
        print(object, "x", numeric, nil)
        assert(calls == 2)

        assert(string.format("%8s", object) == "  custom")
        local binary = setmetatable({}, {__tostring = function() return "a\0b" end})
        assert(string.format("<%s>", binary) == "<a\0b>")
        ok, err = pcall(string.format, "%8s", binary)
        assert(not ok and err:find("string contains zeros", 1, true))
        ok, err = pcall(string.format, "%s", raises)
        assert(not ok and err == marker)

        local collect = setmetatable({}, {
            __tostring = function()
                collectgarbage("collect")
                return "collect"
            end
        })
        local function temporary()
            return setmetatable({}, {__tostring = function() return "still alive" end})
        end
        print(collect, temporary())
    )lua";
    try {
        ccamr::VM{}.execute(state, ccamr::compile(source));
    } catch (const ccamr::Error& error) {
        std::fprintf(stderr, "line %zu: %s\n", static_cast<std::size_t>(error.where().begin.line),
                     error.what());
        return 1;
    }
    if (output != "custom\t[x]\t7.0\tnil\ncollect\tstill alive\n") {
        std::fprintf(stderr, "unexpected print output: %s\n", output.c_str());
        return 1;
    }
}
