#include <postscript/operator.hpp>
#include <postscript/session.hpp>
#undef NDEBUG
#include <cassert>

using namespace quoinstone::postscript;
using namespace std::string_literals;

int main() {
    auto result = evaluate(R"(false (return os.execute\000\377) print () print flush)");
    assert(result.error.empty() && result.stack == "false");
    assert(result.stdout_bytes == "return os.execute\0\xff"s);

    Session session;
    result = session.evaluate("/out (%stdout) (w) file def out (%stdout) (w) file eq");
    assert(result.error.empty() && result.stack == "true" && result.stdout_bytes.empty());
    result = session.evaluate("out (a) writestring out 256 write (b) print missing");
    assert(result.error == "undefined" && result.stack == "true");
    assert(result.stdout_bytes == "a\0b"s);
    result = session.evaluate("out /ASCIIHexEncode filter dup (Hi) writestring closefile");
    assert(result.error.empty() && result.stdout_bytes == "4869>");
    result = session.evaluate("out closefile out (old) writestring");
    assert(result.error == "invalidaccess" && result.stdout_bytes.empty());
    result = session.evaluate("clear (%stdout) (w) file out eq (new) print");
    assert(result.error.empty() && result.stack == "false" && result.stdout_bytes == "new");
    result = session.evaluate("save (%stdout) (w) file exch restore pop");
    assert(result.error.empty() && result.stdout_bytes.empty());
    session.reset();
    result = session.evaluate("(fresh) print");
    assert(result.error.empty() && result.stack.empty() && result.stdout_bytes == "fresh");

    result = evaluate("1 setobjectformat 42 255 printobject");
    assert(result.error.empty() && result.stack.empty());
    assert(result.stdout_bytes == "\x80\x01\x00\x0c\x01\xff\x00\x00\x00\x00\x00\x2a"s);
    const auto explicit_file = evaluate("1 setobjectformat (%stdout) (w) file 42 255 writeobject");
    assert(explicit_file.error.empty() && explicit_file.stdout_bytes == result.stdout_bytes);
    result = evaluate("7 (prefix) print false 256 printobject");
    assert(result.error == "rangecheck" && result.stack == "7 false 256");
    assert(result.stdout_bytes == "prefix");

    OperatorRegistry operators;
    operators.add(R"(
{!PSCommand#apply:"fillstdout"}
{!PSStack:" -> "}
local function apply(vm)
  local file, bytes = vm.stdout(), string.rep("a", 1024)
  for i = 1, 1024 do
    local ok, err = vm.streams.write(file, bytes)
    if not ok then return nil, err end
  end
  return true
end
return {name = "fillstdout", apply = apply}
)");
    Session bounded({1024, &operators});
    result = bounded.evaluate("fillstdout (excess) print");
    assert(result.error == "limitcheck" && result.offset == 20 && result.stack == "(excess)");
    assert(result.stdout_bytes == std::string(1024 * 1024, 'a'));
    result = bounded.evaluate("print");
    assert(result.error.empty() && result.stack.empty() && result.stdout_bytes == "excess");
}
