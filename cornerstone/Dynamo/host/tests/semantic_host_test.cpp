// ===========================================================================
// Standalone unit test for the W1 canonical-semantic-model host bridge.
//
// Compile + run (no CMake, no link deps):
//   cd $DYN && g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/semantic_host_test.cpp -o /tmp/w1_host
//       /tmp/w1_host examples/09-wave-dialect
// (join the lines above into one command when pasting).
//
// argv[1] (optional) = example directory containing dialect.sem.json and
// threeaddr.sem.json; defaults to "examples/09-wave-dialect".
// ===========================================================================

#include <dynamo/semantic_host.hpp>

#include <iostream>
#include <string>

using dynamo::sem::json::J;
using dynamo::sem::json::parse;

static int g_failures = 0;

static void check(bool cond, const std::string& what) {
    if (cond) {
        std::cout << "PASS: " << what << "\n";
    } else {
        std::cout << "FAIL: " << what << "\n";
        ++g_failures;
    }
}

static std::string join(const std::string& dir, const std::string& file) {
    if (dir.empty()) return file;
    if (dir.back() == '/' || dir.back() == '\\') return dir + file;
    return dir + "/" + file;
}

// Validate the shape/values of one report for a known model.
static void check_report(const std::string& report, const std::string& label,
                         const std::string& expected_name) {
    J root = parse(report);
    check(root.str("protocol") == "dynamo.semantic-report/v1",
          label + ": protocol is dynamo.semantic-report/v1");
    check(root.str("name") == expected_name,
          label + ": name is " + expected_name);
    check(root.num("op_count", -1) == 11,
          label + ": op_count is 11");
    check(root.boolean("validation_ok", false) == true,
          label + ": validation_ok is true");

    // canonical_hash must be a STRING (decimal), never a lossy JSON int.
    const J* ch = root.get("canonical_hash");
    check(ch != nullptr && ch->k == J::K::Str && !ch->s.empty(),
          label + ": canonical_hash is a non-empty decimal STRING");

    const std::vector<J>* ops = root.array("operations");
    check(ops != nullptr && ops->size() == 11,
          label + ": operations array has 11 entries");
    if (ops && !ops->empty()) {
        const J& first = ops->front();
        const J* sid = first.get("stable_id");
        check(sid != nullptr && sid->k == J::K::Str && !sid->s.empty(),
              label + ": per-op stable_id is a decimal STRING");
        check(first.get("traits") != nullptr && first.get("effects") != nullptr,
              label + ": per-op traits/effects arrays present");
    }
}

int main(int argc, char** argv) {
    const std::string dir = (argc > 1) ? argv[1] : "examples/09-wave-dialect";
    const std::string dialect = join(dir, "dialect.sem.json");
    const std::string threeaddr = join(dir, "threeaddr.sem.json");

    // 1. Load both canonical models through the host bridge.
    std::string r_wave = dynamo::sem::a13::semantic_report_file(dialect);
    std::string r_three = dynamo::sem::a13::semantic_report_file(threeaddr);
    check(!r_wave.empty() && !r_three.empty(),
          "semantic_report_file returns non-empty reports for both models");
    check_report(r_wave, "wave", "wave");
    check_report(r_three, "threeaddr", "threeaddr");

    // 2. Determinism: two calls on identical input are byte-identical.
    std::string r_wave2 = dynamo::sem::a13::semantic_report_file(dialect);
    check(r_wave == r_wave2,
          "determinism: two reports for the same input are byte-identical");

    // 3. Malformed input must throw std::runtime_error.
    bool threw = false;
    try {
        (void)dynamo::sem::a13::semantic_report("{ this is not json");
    } catch (const std::runtime_error&) {
        threw = true;
    } catch (...) {
        threw = false; // wrong exception type -> fail
    }
    check(threw, "malformed sem_json throws std::runtime_error");

    // 3b. Right protocol but broken JSON body must also throw.
    bool threw2 = false;
    try {
        (void)dynamo::sem::a13::semantic_report(
            "{\"protocol\":\"dynamo.semantic-model/v1\", \"name\":\"x\", "
            "\"version\":\"oops\", \"operations\":[]}");
    } catch (const std::runtime_error&) {
        threw2 = true;
    } catch (...) {
        threw2 = false;
    }
    check(threw2, "invalid version sem_json throws std::runtime_error");

    // 4. Unreadable file must throw std::runtime_error.
    bool threw3 = false;
    try {
        (void)dynamo::sem::a13::semantic_report_file(
            join(dir, "DOES_NOT_EXIST.sem.json"));
    } catch (const std::runtime_error&) {
        threw3 = true;
    } catch (...) {
        threw3 = false;
    }
    check(threw3, "unreadable file throws std::runtime_error");

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "SOME FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
