// ===========================================================================
// semantic_json_strict_test.cpp — W05 findings 1–3: the canonical JSON reader
// and `Version::parse` must refuse malformed input instead of silently
// accepting a lossy interpretation.
//
// Findings (05-handoff.md §2, reproducers `dup-min.sem.json` and
// `ver-min.sem.json`):
//
//   1. `sem::json::parse` was last-wins for duplicate keys, so
//      {"protocol":"x","protocol":"dynamo.semantic-model/v1",...} parsed and
//      `dynamo semantic` reported `validation_ok: true` with exit 0. It also
//      accepted raw NUL and invalid UTF-8 inside strings (finding 3).
//   2. `Version::parse` used `sscanf("%u.%u.%u")`, which wrapped a 40-digit
//      component to 4294967295 and accepted trailing garbage, leading zeros, a
//      sign and a fourth component — every one a lossy round-trip.
//
// The ceilings this test pins, all of them refusals:
//   * duplicate keys at any depth, including keys that only collide AFTER
//     escape decoding ("a" vs "\u0061");
//   * trailing bytes after the top-level value;
//   * raw control bytes (NUL, newline), invalid/overlong/surrogate/out-of-range
//     UTF-8, lone surrogates in \u escapes, invalid escape digits, unknown
//     escapes, \u0000;
//   * integers that do not fit in the model's `long long` (the same lossy-parse
//     class as finding 2: `sscanf` used to saturate);
//   * every version string whose `to_string()` would not reproduce the input.
//
// A valid document must still parse byte-for-byte: the test re-serializes an
// accepted document and checks the round-trip, and (when the examples tree is
// reachable) sweeps every `examples/**/*.sem.json`.
//
// Exit status 0 iff every check passes; last line `PASS=<n> FAIL=<n>`.
//
// Standalone build (header only):
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/semantic_json_strict_test.cpp -o /tmp/sem_json_strict
//   ./tmp/sem_json_strict [optional /path/to/examples]
// ===========================================================================
#include <dynamo/semantic.hpp>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_pass = 0;
int g_fail = 0;
int g_skipped = 0;

void check(bool ok, const std::string &what) {
    if (ok) {
        ++g_pass;
        std::cout << "[PASS] " << what << "\n";
    } else {
        ++g_fail;
        std::cout << "[FAIL] " << what << "\n";
    }
}

// Expect `fn` to throw, and the message to contain every `want` substring.
template <class Fn>
void expect_refusal(const std::string &label, Fn fn,
                    const std::vector<std::string> &want) {
    std::string message;
    bool threw = false;
    try {
        fn();
    } catch (const std::exception &ex) {
        threw = true;
        message = ex.what();
    }
    bool mentions = threw;
    for (const auto &w : want)
        if (message.find(w) == std::string::npos) mentions = false;
    check(threw && mentions, label + " -> " +
                                 (threw ? message
                                        : std::string("ACCEPTED (must refuse)")));
}

const char *kHeader =
    "{\"protocol\":\"dynamo.semantic-model/v1\",\"version\":\"1.0.0\","
    "\"name\":\"x\",";

std::string doc(const std::string &extra = "", const std::string &ops = "[]") {
    return std::string(kHeader) + (extra.empty() ? "" : extra + ",") +
           "\"operations\":" + ops + "}";
}

// ---------------------------------------------------------------------------
// 1. Duplicate keys (W05 finding 1)
// ---------------------------------------------------------------------------
void duplicate_keys() {
    std::cout << "\n===== 1. DUPLICATE JSON KEYS =====\n";
    using dynamo::sem::json::parse;

    expect_refusal(
        "W05 dup-min.sem.json (duplicate top-level \"protocol\")",
        [&] {
            (void)parse("{\"protocol\":\"dynamo.semantic-model/v1\","
                        "\"protocol\":\"dynamo.semantic-model/v1\","
                        "\"version\":\"1.0.0\",\"name\":\"x\",\"operations\":[]}");
        },
        {"duplicate JSON key", "\"protocol\"", "offset"});

    expect_refusal(
        "duplicate key nested two levels deep (object in array in object)",
        [&] {
            (void)parse("{\"a\":[{\"name\":1,\"name\":2}]}");
        },
        {"duplicate JSON key", "\"name\""});

    expect_refusal(
        "keys that collide only AFTER escape decoding (\"a\" vs \"\\u0061\")",
        [&] { (void)parse("{\"a\":1,\"\\u0061\":2}"); },
        {"duplicate JSON key", "\"a\""});

    expect_refusal(
        "three occurrences report the second as the duplicate",
        [&] { (void)parse("{\"k\":1,\"k\":2,\"k\":3}"); },
        {"duplicate JSON key"});

    // Distinct keys must of course still be accepted, and the model document
    // must round-trip exactly (no behaviour change for valid input).
    try {
        auto j = parse(doc("", "[]"));
        check(j.str("protocol") == "dynamo.semantic-model/v1" &&
                  j.str("version") == "1.0.0" && j.str("name") == "x",
              "a well-formed duplicate-free document still parses");
        const std::string once = dynamo::sem::json::write(j);
        const std::string twice = dynamo::sem::json::write(parse(once));
        check(once == twice, "JSON round-trip is stable (write(parse(s)) is a fixpoint)");
    } catch (const std::exception &ex) {
        check(false, std::string("a well-formed document must parse: ") + ex.what());
    }
}

// ---------------------------------------------------------------------------
// 2. Trailing bytes, control bytes, UTF-8 (W05 findings 1/3)
// ---------------------------------------------------------------------------
void text_strictness() {
    std::cout << "\n===== 2. TRAILING BYTES, NUL AND UTF-8 =====\n";
    using dynamo::sem::json::parse;

    expect_refusal("trailing bytes after the top-level value",
                   [&] { (void)parse(doc() + " trailing"); },
                   {"trailing JSON content"});
    expect_refusal("a second top-level value",
                   [&] { (void)parse(doc() + "{}"); },
                   {"trailing JSON content"});

    {
        std::string nul = doc();
        nul.insert(nul.size() - 1, ",\"note\":\"a");
        nul.push_back('\0');
        nul += "b\"";
        expect_refusal("raw NUL inside a string (W05 nul class)",
                       [&] { (void)parse(nul); },
                       {"raw control character 0x00", "JSON string"});
    }
    expect_refusal("raw newline inside a string",
                   [&] { (void)parse("{\"a\":\"x\ny\"}"); },
                   {"raw control character 0x0A"});

    // Invalid UTF-8 shapes: all must be refused, none silently replaced.
    expect_refusal("invalid UTF-8 continuation byte (0xC3 0x28)",
                   [&] { (void)parse("{\"a\":\"\xC3\x28\"}"); },
                   {"invalid UTF-8 continuation byte"});
    // A lead byte followed by a non-continuation byte, and a sequence cut off
    // by end-of-input: both must be refused (the exact diagnostic differs).
    expect_refusal("UTF-8 lead byte followed by a non-continuation (0xE2 0x22)",
                   [&] { (void)parse("{\"a\":\"\xE2\x82\"}"); },
                   {"invalid UTF-8 continuation byte"});
    expect_refusal("UTF-8 sequence truncated by end of input",
                   [&] { (void)parse("{\"a\":\"\xE2\x82"); },
                   {"truncated UTF-8 sequence"});
    expect_refusal("overlong UTF-8 (0xC0 0x80)",
                   [&] { (void)parse("{\"a\":\"\xC0\x80\"}"); },
                   {"overlong UTF-8 sequence"});
    expect_refusal("UTF-8 encoded surrogate (0xED 0xA0 0x80)",
                   [&] { (void)parse("{\"a\":\"\xED\xA0\x80\"}"); },
                   {"invalid UTF-8 code point"});
    expect_refusal("UTF-8 above U+10FFFF (0xF4 0x90 0x80 0x80)",
                   [&] { (void)parse("{\"a\":\"\xF4\x90\x80\x80\"}"); },
                   {"invalid UTF-8 code point"});
    expect_refusal("stray 0xFF byte",
                   [&] { (void)parse("{\"a\":\"\xFF\"}"); },
                   {"invalid UTF-8 leading byte"});

    // Escapes: decoded to real UTF-8, surrogates paired, bad forms refused.
    try {
        auto j = parse("{\"a\":\"\xC3\xA9\",\"b\":\"\\u00e9\",\"c\":\"\\ud83d\\ude00\"}");
        const std::string utf8_e_acute = "\xC3\xA9";
        const std::string utf8_emoji = "\xF0\x9F\x98\x80";
        check(j.str("a") == utf8_e_acute,
              "raw valid UTF-8 passes through unchanged");
        check(j.str("b") == utf8_e_acute,
              "\\u00e9 decodes to the same UTF-8 bytes as the raw form "
              "(historical defect: it became '?')");
        check(j.str("c") == utf8_emoji,
              "a surrogate PAIR \\ud83d\\ude00 decodes to one 4-byte UTF-8 scalar");
        check(j.str("b") != "?", "a \\u escape is never reduced to '?'");
        const std::string round = dynamo::sem::json::write(j);
        check(dynamo::sem::json::parse(round).str("b") == utf8_e_acute,
              "a decoded escape survives a write/parse round-trip");
    } catch (const std::exception &ex) {
        check(false, std::string("valid escapes must parse: ") + ex.what());
    }
    expect_refusal("lone high surrogate \\ud800",
                   [&] { (void)parse("{\"a\":\"\\ud800\"}"); },
                   {"lone high surrogate"});
    expect_refusal("lone low surrogate \\udc00",
                   [&] { (void)parse("{\"a\":\"\\udc00\"}"); },
                   {"lone low surrogate"});
    expect_refusal("high surrogate followed by a non-surrogate",
                   [&] { (void)parse("{\"a\":\"\\ud800\\u0041\"}"); },
                   {"invalid low surrogate"});
    expect_refusal("escaped NUL \\u0000 (truncation hazard)",
                   [&] { (void)parse("{\"a\":\"\\u0000\"}"); },
                   {"NUL is not allowed"});
    expect_refusal("invalid \\u escape digit",
                   [&] { (void)parse("{\"a\":\"\\u12g4\"}"); },
                   {"invalid \\u escape digit"});
    expect_refusal("\\u escape cut off by end of input",
                   [&] { (void)parse("{\"a\":\"\\u1"); },
                   {"truncated \\u escape"});
    expect_refusal("unknown escape \\q",
                   [&] { (void)parse("{\"a\":\"\\q\"}"); },
                   {"invalid JSON escape"});
    expect_refusal("unterminated string",
                   [&] { (void)parse("{\"a\":\"abc"); },
                   {"unterminated JSON string"});
}

// ---------------------------------------------------------------------------
// 3. Integer parsing is not lossy either (same class as finding 2)
// ---------------------------------------------------------------------------
void integer_range() {
    std::cout << "\n===== 3. INTEGER RANGE =====\n";
    using dynamo::sem::json::parse;
    expect_refusal("40-digit integer literal",
                   [&] { (void)parse("{\"source_hash\":9999999999999999999999999999999999999999}"); },
                   {"JSON integer out of range"});
    expect_refusal("2^63 as a positive integer",
                   [&] { (void)parse("{\"x\":9223372036854775808}"); },
                   {"JSON integer out of range"});
    try {
        auto j = parse("{\"a\":-9223372036854775808,\"b\":9223372036854775807,"
                       "\"c\":0,\"d\":-1}");
        check(j.num("a") == std::numeric_limits<long long>::min() &&
                  j.num("b") == std::numeric_limits<long long>::max() &&
                  j.num("c") == 0 && j.num("d") == -1,
              "exact int64 boundaries still parse without saturation");
    } catch (const std::exception &ex) {
        check(false, std::string("int64 boundaries must parse: ") + ex.what());
    }
}

// ---------------------------------------------------------------------------
// 4. Version::parse is strict and lossless (W05 finding 2)
// ---------------------------------------------------------------------------
void version_strictness() {
    std::cout << "\n===== 4. Version::parse =====\n";
    using dynamo::sem::Version;

    expect_refusal("W05 ver-min.sem.json (40-digit component)",
                   [&] { (void)Version::parse("9999999999999999999999999999999999999999.0.0"); },
                   {"invalid semantic version", "does not fit in 32 bits"});
    expect_refusal("4294967296.0.0 (one past 2^32-1)",
                   [&] { (void)Version::parse("4294967296.0.0"); },
                   {"does not fit in 32 bits"});
    expect_refusal("trailing garbage 1.0.0abc",
                   [&] { (void)Version::parse("1.0.0abc"); },
                   {"trailing characters"});
    expect_refusal("four components 1.0.0.0",
                   [&] { (void)Version::parse("1.0.0.0"); },
                   {"trailing characters"});
    expect_refusal("leading zero 01.0.0",
                   [&] { (void)Version::parse("01.0.0"); },
                   {"leading zero"});
    expect_refusal("leading zero in the patch 1.0.00",
                   [&] { (void)Version::parse("1.0.00"); },
                   {"leading zero"});
    expect_refusal("negative component -1.0.0",
                   [&] { (void)Version::parse("-1.0.0"); },
                   {"component is empty"});
    expect_refusal("two components 1.0",
                   [&] { (void)Version::parse("1.0"); },
                   {"expected '.'"});
    expect_refusal("empty component 1..0",
                   [&] { (void)Version::parse("1..0"); },
                   {"component is empty"});
    expect_refusal("empty string",
                   [&] { (void)Version::parse(""); },
                   {"invalid semantic version"});
    expect_refusal("one component",
                   [&] { (void)Version::parse("1"); },
                   {"expected '.'"});

    // Every accepted version must round-trip exactly.
    for (const char *ok : {"0.0.0", "1.0.0", "10.20.30", "4294967295.0.0",
                           "0.4294967295.4294967295"}) {
        try {
            const Version v = Version::parse(ok);
            check(v.to_string() == ok,
                  std::string("Version::parse(\"") + ok + "\") round-trips exactly -> " +
                      v.to_string());
        } catch (const std::exception &ex) {
            check(false, std::string("must accept \"") + ok + "\": " + ex.what());
        }
    }
    // A lossy round-trip is refused, not truncated: the W05 shape must throw,
    // never yield 4294967295.
    bool yielded_wrapped = false;
    try {
        const Version v = Version::parse("9999999999999999999999999999999999999999.0.0");
        yielded_wrapped = (v.major == 4294967295u);
    } catch (const std::exception &) {
        yielded_wrapped = false;
    }
    check(!yielded_wrapped, "no version input is silently wrapped to 4294967295");
}

// ---------------------------------------------------------------------------
// 5. End-to-end: the canonical model reader refuses W05's two corpus shapes
//    and still accepts a real example document.
// ---------------------------------------------------------------------------
void model_reader() {
    std::cout << "\n===== 5. SemanticModel::from_json =====\n";
    using dynamo::sem::SemanticModel;
    const std::string op = R"json({"name":"x","semantics":"(Const 8 0)"})json";
    expect_refusal("duplicate operation names are not silently dropped",
                   [&] { (void)SemanticModel::from_json(doc("", "[" + op + "," + op + "]")); },
                   {"duplicate operation name"});
    expect_refusal("empty operation names are not silently dropped",
                   [&] { (void)SemanticModel::from_json(doc("", R"([{"name":""}])")); },
                   {"operation name"});
    expect_refusal("unknown effects are not silently dropped",
                   [&] { (void)SemanticModel::from_json(doc("", R"([{"name":"x","effects":["MayTrapp"]}])")); },
                   {"unknown operation effect", "MayTrapp"});
    expect_refusal("non-string effects are not silently dropped",
                   [&] { (void)SemanticModel::from_json(doc("", R"([{"name":"x","effects":[1]}])")); },
                   {"effect must be a string"});
    expect_refusal("unknown traits are not silently dropped",
                   [&] { (void)SemanticModel::from_json(doc("", R"([{"name":"x","traits":["Purre"]}])")); },
                   {"unknown operation trait"});
    expect_refusal("non-array effects are not silently dropped",
                   [&] { (void)SemanticModel::from_json(doc("", R"([{"name":"x","effects":"MayTrap"}])")); },
                   {"effects must be an array"});
    expect_refusal("non-array operations are not silently dropped",
                   [&] { (void)SemanticModel::from_json(doc("", "{}")); },
                   {"operations must be an array"});
    check(!dynamo::sem::EffectSet(dynamo::sem::Effect::Observable).pure(),
          "observable effects are not pure");
    check(!dynamo::sem::EffectSet(dynamo::sem::Effect::StateRead).pure(),
          "state reads are not pure");
    expect_refusal(
        "from_json refuses the duplicate-key model",
        [&] {
            (void)dynamo::sem::SemanticModel::from_json(
                "{\"protocol\":\"dynamo.semantic-model/v1\",\"protocol\":"
                "\"dynamo.semantic-model/v1\",\"version\":\"1.0.0\","
                "\"name\":\"x\",\"operations\":[]}");
        },
        {"duplicate JSON key"});
    expect_refusal(
        "from_json refuses the 40-digit version model",
        [&] {
            (void)dynamo::sem::SemanticModel::from_json(
                "{\"protocol\":\"dynamo.semantic-model/v1\",\"version\":"
                "\"9999999999999999999999999999999999999999.0.0\","
                "\"name\":\"x\",\"operations\":[]}");
        },
        {"invalid semantic version"});
    try {
        auto m = dynamo::sem::SemanticModel::from_json(doc());
        check(m.name() == "x" && m.version().to_string() == "1.0.0",
              "a duplicate-free model document still loads");
        const std::string once = m.to_json();
        auto m2 = dynamo::sem::SemanticModel::from_json(once);
        check(m2.to_json() == once,
              "SemanticModel JSON round-trip is unchanged for valid input");
    } catch (const std::exception &ex) {
        check(false, std::string("a valid model must load: ") + ex.what());
    }
}

void numeric_type_and_constraint_inputs() {
    using namespace dynamo::sem;
    for (const char *s : {"int:", "int:-1", "int:+1", "int:32junk",
                          "int:4294967296", "float: 32", "bits:999999999999999999999",
                          "vec::int", "vec:4x:int", "vec:-1:int", "bool:1"}) {
        expect_refusal(std::string("malformed type ") + s,
                       [=] { (void)type_from_string(s); }, {});
    }
    for (const char *s : {"int:0", "int:32", "float:64", "bits:0008",
                          "vec:4", "vec:4:int", "bool", "ptr:ram"}) {
        try {
            (void)type_from_string(s);
            check(true, std::string("valid type accepted: ") + s);
        } catch (const std::exception &ex) {
            check(false, std::string("valid type rejected: ") + s + ": " + ex.what());
        }
    }
    const auto max_unsigned = std::to_string(std::numeric_limits<unsigned>::max());
    check(type_from_string("int:" + max_unsigned).width == std::numeric_limits<unsigned>::max(),
          "maximum unsigned type parameter is parsed exactly");
    auto model_with_constraint = [](const std::string &constraint) {
        return doc("", "[{\"name\":\"x\",\"constraints\":[" +
                           dynamo::sem::json::write(dynamo::sem::json::J::S(constraint)) +
                           "],\"semantics\":\"(Const 8 0)\"}]");
    };
    for (const char *s : {"Equal(-1)", "Equal(+1)", "Equal(1x)", "Equal(4294967296)",
                          "Equal(0,,1)", "Equal(,1)", "Equal(1,)", "Equal(0)junk",
                          "Equal(0", "Equal0)", "Typo(0)", "Equal( 1)"}) {
        expect_refusal(std::string("malformed constraint ") + s,
                       [&] { (void)SemanticModel::from_json(model_with_constraint(s)); }, {});
    }
    for (const char *s : {"Equal()", "Equal(0,1)", "SameWidth(00,1)",
                          "Integer(0)", "WidthIn(0,32)", "Distinct(0,1)"}) {
        try {
            auto m = SemanticModel::from_json(model_with_constraint(s));
            check(m.operations()[0].constraints.size() == 1,
                  std::string("valid constraint accepted: ") + s);
        } catch (const std::exception &ex) {
            check(false, std::string("valid constraint rejected: ") + s + ": " + ex.what());
        }
    }
    auto max_model = SemanticModel::from_json(model_with_constraint("Equal(" + max_unsigned + ")"));
    check(max_model.operations()[0].constraints[0].indices[0] ==
              std::numeric_limits<unsigned>::max(),
          "maximum unsigned constraint index is parsed exactly");
    expect_refusal("non-string operand type is not defaulted",
                   [&] { (void)SemanticModel::from_json(doc("", R"([{"name":"x","operands":[{"type":32}]}])")); },
                   {"operand type must be a string"});
    expect_refusal("non-string constraint is not dropped",
                   [&] { (void)SemanticModel::from_json(doc("", R"([{"name":"x","constraints":[42]}])")); },
                   {"constraint must be a string"});
}

// ---------------------------------------------------------------------------
// 6. Backwards compatibility: every shipped example .sem.json still loads
// ---------------------------------------------------------------------------
std::filesystem::path examples_root(int argc, char **argv) {
    if (argc > 1) return argv[1];
    // __FILE__ is host/tests/semantic_json_strict_test.cpp (absolute under CMake).
    const std::filesystem::path self(__FILE__);
    if (self.has_parent_path()) {
        auto root = self.parent_path().parent_path().parent_path() / "examples";
        if (std::filesystem::exists(root)) return root;
    }
    return {};
}

void example_sweep(int argc, char **argv) {
    std::cout << "\n===== 6. SHIPPED EXAMPLE DOCUMENTS =====\n";
    const std::filesystem::path root = examples_root(argc, argv);
    if (root.empty() || !std::filesystem::exists(root)) {
        ++g_skipped;
        std::cout << "[SKIP] examples/ not reachable from this build; the CTest "
                     "suite covers those documents (not counted as a pass)\n";
        return;
    }
    int parsed = 0;
    std::vector<std::string> broken;
    for (const auto &entry :
         std::filesystem::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file()) continue;
        const std::string name = entry.path().filename().string();
        const bool sem = name.size() > 9 &&
                         name.compare(name.size() - 9, 9, ".sem.json") == 0;
        if (!sem) continue;
        std::ifstream in(entry.path());
        std::stringstream ss;
        ss << in.rdbuf();
        try {
            (void)dynamo::sem::SemanticModel::from_json(ss.str());
            ++parsed;
        } catch (const std::exception &ex) {
            broken.push_back(entry.path().string() + ": " + ex.what());
        }
    }
    for (const auto &b : broken) std::cout << "  broken: " << b << "\n";
    check(broken.empty(), "every shipped .sem.json still loads (" +
                              std::to_string(parsed) + " documents under " +
                              root.string() + ")");
}

} // namespace

int main(int argc, char **argv) {
    std::cout << "semantic_json_strict_test — W05 findings 1–3 (strict JSON and "
                 "version parsing)\n";
    duplicate_keys();
    text_strictness();
    integer_range();
    version_strictness();
    model_reader();
    numeric_type_and_constraint_inputs();
    expect_refusal("JSON nesting exceeds the parser budget", [] {
        (void)dynamo::sem::json::parse(std::string(512, '[') + "0" + std::string(512, ']'));
    }, {"JSON nesting exceeds 64 containers"});
    expect_refusal("semantic expression nesting exceeds the parser budget", [] {
        std::string term;
        for (int i = 0; i < 512; ++i) term += "(Not 8 ";
        (void)dynamo::sem::sexp_to_expr(term + "(Const 8 0)" + std::string(512, ')'));
    }, {"semantic expression nesting budget exhausted"});
    expect_refusal("unknown operation is not converted into Undef", [] {
        (void)dynamo::sem::sexp_to_expr("(Bogus 0)");
    }, {"unknown semantic operation"});
    expect_refusal("oversized semantic integer is not converted into another value", [] {
        (void)dynamo::sem::sexp_to_expr("(Const 8 9223372036854775808)");
    }, {"invalid integer in semantic expression"});
    example_sweep(argc, argv);

    std::cout << "\n========================== SUMMARY ==========================\n";
    std::cout << "skipped groups       : " << g_skipped << "\n";
    std::cout << "PASS=" << g_pass << " FAIL=" << g_fail << "\n";
    if (g_fail == 0) {
        std::cout << "VERDICT: PASS — the canonical JSON reader and Version::parse "
                     "refuse every lossy or ambiguous input pinned here.\n";
        return 0;
    }
    std::cout << "VERDICT: FAIL — a malformed input was accepted or a valid one "
                 "was refused.\n";
    return 1;
}
