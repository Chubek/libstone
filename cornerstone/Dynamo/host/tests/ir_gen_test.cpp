// A03 standalone test — generic IR generation, builders, type checking and
// structural verification.  Depends ONLY on <dynamo/semantic.hpp> + ir_gen.hpp.
//
// Build (from $DYN): g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//   host/tests/ir_gen_test.cpp -o /tmp/a03_test && /tmp/a03_test
//
// Instruction 28: this test ALSO compiles the generated wave C11 header as a
// standalone C11 consumer via cc, proving generated C11 still compiles.

#include <dynamo/ir_gen.hpp>
#include <dynamo/semantic.hpp>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace dynamo::sem;
using dynamo::sem::a03::GenResult;
using dynamo::sem::a03::generate_c11;
using dynamo::sem::a03::operation_descriptors;
using dynamo::sem::a03::type_check;
using dynamo::sem::a03::verify_structure;

static int g_fails = 0;
#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        if (!(cond)) { std::cerr << "FAIL: " << (msg) << "\n"; ++g_fails; }     \
        else { std::cout << "PASS: " << (msg) << "\n"; }                        \
    } while (0)

static std::string read_file(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static SemanticModel load_model(const std::string &leaf) {
    const std::vector<std::string> candidates = {
        "examples/09-wave-dialect/" + leaf,
        "/mnt/nvme/dynamo-wt/run-20261203-090625-1460716/A03/cornerstone/Dynamo/"
        "examples/09-wave-dialect/" + leaf,
    };
    for (const auto &p : candidates) {
        std::string text = read_file(p);
        if (!text.empty()) return SemanticModel::from_json(text);
    }
    throw std::runtime_error("cannot locate " + leaf);
}

static std::size_t count_occurrences(const std::string &s, const std::string &sub) {
    std::size_t n = 0, pos = 0;
    while ((pos = s.find(sub, pos)) != std::string::npos) { ++n; pos += sub.size(); }
    return n;
}

int main() {
    std::cout << "=== A03 ir_gen standalone test ===\n";

    SemanticModel wave;
    SemanticModel threeaddr;
    try {
        wave = load_model("dialect.sem.json");
        threeaddr = load_model("threeaddr.sem.json");
    } catch (const std::exception &e) {
        std::cerr << "FATAL: " << e.what() << "\n";
        return 1;
    }
    CHECK(wave.size() == 11, "wave model loaded with 11 operations");
    CHECK(threeaddr.size() == 11, "threeaddr model loaded with 11 operations");
    CHECK(wave.find("wadd") != nullptr &&
          wave.find("wadd")->representation == "wave",
          "wave dialect uses 'wave' representation tag");
    CHECK(threeaddr.find("add") != nullptr &&
          threeaddr.find("add")->representation == "linear",
          "threeaddr dialect uses 'linear' representation tag");

    // ---- generate_c11 for wave -------------------------------------------
    GenResult gen = generate_c11(wave);
    CHECK(gen.ok, "generate_c11(wave) ok");
    CHECK(gen.errors.empty(), "generate_c11(wave) produced no errors");

    const std::vector<std::string> wave_names = {
        "wconst", "wadd", "wsub", "wmul", "wneg", "wand",
        "wselect", "wzext", "wload", "wstore", "wtrap"};
    bool all_names = true;
    for (const auto &n : wave_names)
        if (gen.c11_header.find("\"" + n + "\"") == std::string::npos) all_names = false;
    CHECK(all_names, "generated C11 header contains EVERY wave op name (wconst..wtrap)");

    CHECK(count_occurrences(gen.c11_header, "A03-DESC") == 11,
          "generated C11 header contains 11 descriptor (A03-DESC) lines");
    CHECK(count_occurrences(gen.c11_header, "\"wave\"") >= 11,
          "generated C11 header carries the 'wave' representation tag per op");
    CHECK(gen.c11_header.find("switch(") == std::string::npos &&
          gen.c11_header.find("switch (") == std::string::npos,
          "generated C11 has NO switch on hardcoded opcodes");
    CHECK(gen.c11_header.find("op_desc_table") != std::string::npos,
          "generated C11 has an *_op_desc descriptor table");

    // ---- operation_descriptors -------------------------------------------
    CHECK(operation_descriptors(wave).size() == 11,
          "operation_descriptors(wave).size() == 11");

    // ---- Instruction 28: compile the generated C11 standalone ------------
    {
        std::ofstream hdr("/tmp/wave_gen.h");
        hdr << gen.c11_header;
        hdr.close();
        std::ofstream cons("/tmp/wave_consumer.c");
        cons << "#include \"/tmp/wave_gen.h\"\nint main(void){return 0;}\n";
        cons.close();
        const char *cc =
            "cc -std=c11 -Wall -Wextra -c /tmp/wave_consumer.c -o /tmp/wave_consumer.o";
        std::cout << "----- cc (standalone C11 consumer compile) -----\n";
        std::cout << cc << "\n";
        std::cout.flush();
        int rc = std::system(cc);
        std::cout << "----- cc exit status: " << rc << " -----\n";
        CHECK(rc == 0, "standalone generated C11 consumer compiles (cc -std=c11 -Wall -Wextra -c)");
    }

    // ---- verify_structure -------------------------------------------------
    const std::string valid_program =
        "{\"ops\":["
        "{\"name\":\"wconst\",\"args\":[5],\"result\":\"c\"},"
        "{\"name\":\"wconst\",\"args\":[7],\"result\":\"d\"},"
        "{\"name\":\"wadd\",\"args\":[\"c\",\"d\"],\"result\":\"r\"}"
        "]}";
    const std::string valid_with_inputs =
        "{\"inputs\":[{\"name\":\"a\",\"type\":\"int:32\"},"
        "{\"name\":\"b\",\"type\":\"int:32\"}],"
        "\"ops\":[{\"name\":\"wadd\",\"args\":[\"a\",\"b\"],\"result\":\"r\"},"
        "{\"name\":\"wneg\",\"args\":[\"r\"],\"result\":\"n\"},"
        "{\"name\":\"wstore\",\"args\":[\"r\",\"n\"]}]}";
    const std::string unknown_op = "{\"ops\":[{\"name\":\"frobnicate\",\"args\":[],\"result\":\"r\"}]}";
    const std::string wrong_arity = "{\"ops\":[{\"name\":\"wadd\",\"args\":[\"x\"],\"result\":\"r\"}]}";
    const std::string missing_handle =
        "{\"ops\":[{\"name\":\"wadd\",\"args\":[\"ghost1\",\"ghost2\"],\"result\":\"r\"}]}";
    const std::string missing_result =
        "{\"ops\":[{\"name\":\"wconst\",\"args\":[5]}]}";
    const std::string type_error_program =
        "{\"ops\":["
        "{\"name\":\"wconst\",\"args\":[5],\"result\":\"c\"},"
        "{\"name\":\"wzext\",\"args\":[\"c\"],\"result\":\"z\"},"
        "{\"name\":\"wadd\",\"args\":[\"z\",\"c\"],\"result\":\"r\"}"
        "]}";

    CHECK(verify_structure(wave, json::parse(valid_program)),
          "verify_structure ACCEPTS a valid program");
    CHECK(verify_structure(wave, json::parse(valid_with_inputs)),
          "verify_structure ACCEPTS a valid program using typed inputs");
    CHECK(!verify_structure(wave, json::parse(unknown_op)),
          "verify_structure REJECTS an unknown op name");
    CHECK(!verify_structure(wave, json::parse(wrong_arity)),
          "verify_structure REJECTS wrong arity");
    CHECK(!verify_structure(wave, json::parse(missing_handle)),
          "verify_structure REJECTS a missing operand handle");
    CHECK(!verify_structure(wave, json::parse(missing_result)),
          "verify_structure REJECTS a missing result handle");

    // ---- type_check -------------------------------------------------------
    CHECK(type_check(wave, json::parse(valid_program)).ok(),
          "type_check ACCEPTS a type-consistent program");
    CHECK(type_check(wave, json::parse(valid_with_inputs)).ok(),
          "type_check ACCEPTS a type-consistent program with typed inputs");
    CHECK(verify_structure(wave, json::parse(type_error_program)),
          "type-error program is structurally well-formed (isolates type checking)");
    ValidationReport bad = type_check(wave, json::parse(type_error_program));
    CHECK(!bad.ok(), "type_check CATCHES a type-inconsistent use (int:64 fed to int:32 operand)");
    CHECK(!bad.issues.empty(), "type_check reports at least one validation issue");
    std::cout << "----- type_check report for the bad program -----\n" << bad.to_string();

    // ---- Determinism ------------------------------------------------------
    CHECK(generate_c11(wave).c11_header == gen.c11_header,
          "generate_c11 is deterministic (generate twice -> identical)");

    // ---- Distinct representation via the SAME code path -------------------
    GenResult gen3 = generate_c11(threeaddr);
    CHECK(gen3.ok, "generate_c11(threeaddr) ok (same code path, distinct representation)");
    CHECK(gen3.c11_header.find("\"mov\"") != std::string::npos &&
          gen3.c11_header.find("\"trap\"") != std::string::npos,
          "threeaddr header contains threeaddr-specific op names");
    CHECK(count_occurrences(gen3.c11_header, "A03-DESC") == 11,
          "threeaddr header has 11 descriptors");
    CHECK(count_occurrences(gen3.c11_header, "\"linear\"") >= 11,
          "threeaddr header carries the 'linear' representation tag per op");
    CHECK(operation_descriptors(threeaddr).size() == 11,
          "operation_descriptors(threeaddr).size() == 11");

    // ---- CRITICAL (instruction 29): NO hardcoded Dynamo C++ opcode entry --
    // A brand-new synthetic model with SEVEN different representation tags and
    // operations that exist nowhere in any C++ catalogue must generate fully.
    {
        SemanticModel synth("synthetic_representations");
        const std::vector<std::string> reps = {
            "tree", "graph", "stack", "register", "custom", "linear", "wave"};
        for (const auto &r : reps) {
            OperationDecl o;
            o.name = "op_" + r;
            o.representation = r;
            o.operands.push_back(Operand{"a", t_int(32)});
            o.results.push_back(Operand{"r", t_int(32)});
            o.traits.push_back(Trait::Pure);
            o.semantics = e_var("a", 32);
            synth.add_operation(o);
        }
        GenResult gs = generate_c11(synth);
        CHECK(gs.ok, "generate_c11 on a brand-new synthetic model is ok");
        CHECK(operation_descriptors(synth).size() == 7,
              "synthetic model produces 7 descriptors");
        bool all_ops_present = true, all_reps_present = true;
        for (const auto &r : reps) {
            if (gs.c11_header.find("\"op_" + r + "\"") == std::string::npos)
                all_ops_present = false;
            if (gs.c11_header.find("\"" + r + "\"") == std::string::npos)
                all_reps_present = false;
        }
        CHECK(all_ops_present,
              "ALL 7 newly-declared ops (tree/graph/stack/register/custom/linear/wave) emitted");
        CHECK(all_reps_present,
              "ALL 7 representation tags carried generically, SAME code path");
        CHECK(count_occurrences(gs.c11_header, "A03-DESC") == 7,
              "synthetic header has exactly 7 descriptor lines");
        std::cout << "----- newly declared op needs NO hardcoded C++ opcode entry -----\n";
        for (const auto &l : operation_descriptors(synth))
            std::cout << "  " << l << "\n";
    }

    std::cout << "=================================================\n";
    if (g_fails == 0) {
        std::cout << "ALL PASS — A03 ir_gen\n";
        return 0;
    }
    std::cout << g_fails << " CHECK(S) FAILED — A03 ir_gen\n";
    return 1;
}
