// Real trusted DynIDL/CCAMR integration regression.
#include <dynidl/ccamr.hpp>
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    try {
        ccamr::State state;
        try { ccamr::krnidl::Import denied(state, argv[1], false); return 3; }
        catch (const std::exception&) {}
        if (std::string(argv[2]) == "reject") {
            try { ccamr::krnidl::Import bad(state, argv[1], true); return 5; }
            catch (const std::exception& e) {
                if (std::string(e.what()).find("unsupported CCAMR KrnIDL signature") == std::string::npos)
                    throw;
            }
            return 0;
        }
        auto inspected = tourchstone::dynidl::inspect(argv[1]);
        auto bad = inspected.data();
        bad["target"]["int_bits"] = 1;
        bad.erase("interface_sha256");
        bad["interface_sha256"] = am8::kernir::sha256(bad.dump());
        try {
            tourchstone::dynidl::Interface altered(bad.dump());
            altered.check_host();
            return 6;
        } catch (const am8::kernir::Error&) {}
        {
            ccamr::krnidl::Import import(state, argv[1], true);
            try { ccamr::krnidl::Import duplicate(state, argv[1], true); return 7; }
            catch (const am8::kernir::Error&) {}
            if (std::string(argv[2]) == "extra") {
                ccamr::run(state, import.prelude() +
                    "assert(krnidl.answer() == 42); assert(krnidl.negate(7) == -7); "
                    "assert(not pcall(krnidl.answer, 1)); assert(not pcall(krnidl.negate, 'x'))");
                return 0;
            }
            auto result = ccamr::run(state, import.prelude() + R"(
local out = ''
for a = -10, 10 do
  for b = -10, 10 do
    out = out .. tostring(krnidl.add(a,b)) .. '\n'
  end
end
assert(not pcall(krnidl.add, 'bad', 1))
assert(not pcall(krnidl.add, 2147483648, 1))
assert(not pcall(krnidl.add, 1))
assert(not pcall(krnidl.add, 1, 2, 3))
assert(krnidl.sq(12) == 144)
assert(krnidl.sq(65536) == 0)
assert(not pcall(krnidl.sq, -1))
assert(not pcall(krnidl.sq, 4294967296))
return out
)");
            auto* text = result.as_string();
            if (!text) return 4;
            std::cout << *text;
        }
        ccamr::run(state, "assert(not pcall(__krnidl_call, 'add', 1, 2))");
        ccamr::krnidl::Import again(state, argv[1], true);
        ccamr::run(state, again.prelude() + "assert(krnidl.add(2, 3) == 5)");
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
