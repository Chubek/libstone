#include <MLVM/dialect/registry.hpp>
#include <MLVM/syntax/module.hpp>

#include <cassert>
#include <string_view>

int main() {
    mlvm::dialect::Registry registry;
    registry.add({"arith", {
        {"arith.zero", {}, {"i32"}, 0, 0, {"pure"}},
        {"arith.split", {"i32"}, {"i32", "i64"}, 0, 0, {"pure"}},
        {"arith.region", {}, {}, 1, 0, {"pure"}},
    }});
    registry.add({"io", {{"io.print", {"i32"}, {}, 0, 0, {"io"}}}});

    auto parse = [&](std::string_view source) {
        return mlvm::syntax::parse(source, *registry.native_handle());
    };
    auto module = parse("module { %x = arith.zero() [0] : () -> (i32);"
                        "%y, %z = arith.split(%x) : (i32) -> (i32, i64);"
                        "io.print(%y); }");
    assert(module.operations.size() == 3);
    assert(module.operations[0].literals[0] == "0");
    assert(module.operations[1].results[1] == "%z");
    assert(module.operations[1].result_types[1] == "i64");
    assert(module.operations[2].name == "io.print");
    assert(module.operations[2].operand_types[0] == "i32");
    assert(parse("module {}").operations.empty());

    auto rejects = [&](std::string_view source, std::string_view diagnostic) {
        try {
            parse(source);
            assert(false);
        } catch (const mlvm::syntax::ParseError& error) {
            assert(error.offset() <= source.size());
            assert(std::string_view(error.what()).find(diagnostic) != std::string_view::npos);
        }
    };
    rejects("module { missing.test(); }", "unknown operation");
    rejects("module { io.print(%x); }", "undefined value");
    rejects("module { %x = arith.zero(); %x = arith.zero(); }", "duplicate value");
    rejects("module { arith.zero(); }", "result count mismatch");
    rejects("module { %x = arith.zero() : () -> (i64); }", "explicit signature mismatch");
    rejects("module { io.print(); }", "operand signature mismatch");
    rejects("module { %x = arith.zero(); %y,%z = arith.split(%x); io.print(%z); }",
            "operand signature mismatch");
    rejects("module { arith.region(); }", "regions and successors");
    rejects(std::string_view("module {}\0", 10), "NUL");
}
