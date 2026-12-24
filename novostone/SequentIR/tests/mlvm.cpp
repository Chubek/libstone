#include "sequentir/mlvm.hpp"

#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>

namespace {
using namespace sequentir;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Work>
void rejects(Work work, std::string_view diagnostic) {
    try {
        work();
    } catch (const Error& e) {
        if (std::string_view(e.what()).find(diagnostic) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("expected diagnostic: " + std::string(diagnostic));
}

void differential(const Program& program, const std::string& entry,
                  const std::vector<std::uint32_t>& args) {
    const auto artifact = compile_mlvm(program, entry, args);
    check(artifact.compare(0, 4, "CCIR") == 0, "missing CCIR header");
    if (execute_mlvm(artifact) != evaluate(program, entry, args))
        throw std::runtime_error("MLVM result differs from the evaluator for " + entry);
}

void arithmetic() {
    std::mt19937 random(2305);
    for (const std::string op : {"add", "sub", "mul", "and", "or", "xor", "shl", "shr",
                                 "eq", "ne", "lt", "le", "gt", "ge"}) {
        const auto result = op == "eq" || op == "ne" || op == "lt" || op == "le" ||
                            op == "gt" || op == "ge" ? "bool" : "u32";
        const auto program = parse("sequent 1\nfunc test " + std::string(result) +
            "\njoin entry x:u32 y:u32\ncut " + op + " x y -> r:" + result + "\nreturn r\nend\n");
        for (const auto& args : {std::vector<std::uint32_t>{0, 1}, {0xffffffffU, 0xffffffffU},
                {0xffffffffU, 37}, {0x80000000U, 31}, {0x80000000U, 32}, {0, 0xffffffffU}})
            differential(program, "test", args);
        for (unsigned i = 0; i < 10; ++i)
            differential(program, "test", {static_cast<std::uint32_t>(random()),
                                           static_cast<std::uint32_t>(random())});
    }
}

const char* control_source = R"(sequent 1
func main u32
join start
  cut call.loop 4 2 -> a:u32
  cut call.choose false a 5 -> b:u32
  cut call.odd 5 -> odd:bool
  branch odd result a b | result b a
join result x:u32 y:u32
  cut sub x y -> r:u32
  return r
end
func choose u32
join entry condition:bool x:u32 y:u32
  cut copy condition -> flag:bool
  branch flag dest x y | dest y x
join dest x:u32 y:u32
  cut sub x y -> r:u32
  return r
end
func loop u32
join top n:u32 a:u32
  cut eq n 0 -> finished:bool
  branch finished done a | advance a n
join advance a:u32 n:u32
  cut sub n 1 -> next:u32
  cut add a n -> accum:u32
  jump top next accum
join done answer:u32
  return answer
join unused x:u32
  return x
end
func odd bool
join start n:u32
  cut eq n 0 -> stop:bool
  branch stop base | rec n
join base
  return false
join rec n:u32
  cut sub n 1 -> next:u32
  cut call.even next -> r:bool
  return r
end
func even bool
join start n:u32
  cut eq n 0 -> stop:bool
  branch stop base | rec n
join base
  return true
join rec n:u32
  cut sub n 1 -> next:u32
  cut call.odd next -> r:bool
  return r
end
)";

void control(const char* artifact_path) {
    auto program = parse(control_source);
    differential(program, "main", {});
    differential(program, "choose", {0, 3, 5});
    differential(program, "choose", {1, 3, 5});
    differential(program, "loop", {5, 0xffffffffU});
    differential(program, "odd", {8});
    differential(program, "even", {8});

    const auto artifact = compile(program, *target("mlvm"), *backend("mlvm"));
    check(artifact == compile_mlvm(program, "main"), "MLVM output is not deterministic");
    check(execute_mlvm(artifact) == 19, "wrong result from the default MLVM entry");
    const PipelineOptions pipeline{[](const Program& p, const Target& t) {
        return schedule_firestone(p, t);
    }};
    check(execute_mlvm(compile_mlvm(program, "loop", {5, 1}, pipeline)) == 16,
          "Firestone scheduling changed MLVM behavior");

    // The local slots are a separate contract from the fixed call ABI.
    const auto ml_target = target("mlvm");
    const auto ml_backend = backend("mlvm");
    auto remapped = schedule(program, *ml_target);
    ml_backend->select(program, *ml_target, remapped);
    ml_backend->allocate(program, remapped);
    auto& join = remapped.at("choose").at("entry");
    for (auto& slot : join.slots) {
        if (slot.second == 1) slot.second = 2;
        else if (slot.second == 2) slot.second = 1;
    }
    check(execute_mlvm(ml_backend->emit(program, *ml_target, remapped)) == 19,
          "entry ABI lost arguments from remapped local slots");

    auto malformed = artifact;
    malformed[0] = 'X';
    rejects([&] { execute_mlvm(malformed); }, "MLVM deserialize");
    rejects([&] { compile_mlvm(program, "missing"); }, "unknown entry function missing");
    rejects([&] { compile_mlvm(program, "choose"); }, "argument arity mismatch");
    rejects([&] { compile_mlvm(program, "choose", {2, 0, 0}); }, "invalid bool argument condition");

    if (artifact_path) {
        std::ofstream out(artifact_path, std::ios::binary);
        out.write(artifact.data(), static_cast<std::streamsize>(artifact.size()));
        out.close();
        check(static_cast<bool>(out), "failed to write CLI test artifact");
    }
}

void unsupported() {
    const auto external = parse("sequent 1\nextern out u32 out bindings out\n"
                                "func f u32\njoin entry\ncut call.out -> r:u32\nreturn r\nend\n");
    rejects([&] { compile_mlvm(external, "f"); }, "external 'out'");
    const auto resource = parse("sequent 1\nfunc f u32\njoin entry\n"
                                "cut acquire 0 -> token:lin:u32\n"
                                "cut release token -> n:u32\nreturn n\nend\n");
    rejects([&] { compile_mlvm(resource, "f"); }, "f/entry cut token: unsupported resource operation acquire");
    const auto affine = parse("sequent 1\nfunc f u32\njoin entry token:aff:u32\nreturn 0\nend\n");
    rejects([&] { compile_mlvm(affine, "f", {0}); }, "f/entry parameter token: unsupported resource type aff:u32");
}
} // namespace

int main(int argc, char** argv) {
    try {
        arithmetic();
        control(argc == 2 ? argv[1] : nullptr);
        unsupported();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
