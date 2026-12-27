#ifndef NOVOSTONE_EDIR_VERIFY_HPP
#define NOVOSTONE_EDIR_VERIFY_HPP
#include <edir/codec.hpp>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace edir {
// Every verdict applies to the *documented claim* of its report, not ISA
// coverage or arbitrary program semantics. Exhaustion is required to mark
// a universal round-trip claim verified; sampling can only refute it.
enum class Verdict { verified, refuted, unknown };
std::string_view verdict_name(Verdict) noexcept;
struct VerificationBudget {
    std::size_t max_cases_per_form=4096;
    std::size_t max_total_cases=100000;
    std::size_t max_values_per_operand=4096;
    std::size_t max_operand_checks_per_form=65536;
    std::size_t max_total_operand_checks=500000;
    std::size_t max_pairs=8192;
    std::size_t max_overlap_candidates_per_pair=256;
    std::size_t max_overlap_candidates=200000;
    std::size_t max_context_attempts=4096;
    std::size_t max_contexts=256;
    std::uint64_t seed=0x454449522d5631ull;
};
struct Counterexample {
    std::string form_id, other_form_id, reason;
    std::vector<std::uint64_t> operands, decoded_operands;
    Bytes bytes, expected;
    Status observed=Status::invalid;
    std::optional<Context> context;
};
struct FormFinding {
    std::string form_id, reason;
    Verdict verdict=Verdict::unknown;
    bool active=false, exhaustive=false;
    std::size_t cases=0, operand_checks=0;
    std::optional<Counterexample> counterexample;
};
struct RoundtripReport {
    // Claim: every active implemented form has a nonempty operand domain,
    // and every valid tuple has its correct canonical wire encoding and
    // decodes to the same form/explicit alias target, with exact re-encoding.
    // Inactive forms are outside this context's claim. Active unavailable
    // forms leave the aggregate unknown unless a counterexample is found.
    Verdict verdict=Verdict::unknown;
    Context context;
    std::vector<FormFinding> forms;
    std::size_t cases=0, operand_checks=0;
};
RoundtripReport verify_roundtrip(const Codec&,const VerificationBudget& = {});
// All explicit feature subsets and modes (including implied-feature closure).
// Duplicate resolved contexts and inconsistent subsets are not checked twice.
struct ProfileVerificationReport {
    Verdict verdict=Verdict::unknown;
    std::vector<RoundtripReport> contexts;
    std::size_t attempts=0, cases=0, operand_checks=0;
    bool exhaustive=false;
};
ProfileVerificationReport verify_profile(const Profile&,const VerificationBudget& = {});
FormFinding verify_form(const Codec&,std::string_view form_id,const VerificationBudget& = {});

enum class OverlapProof { none, fixed_bit, incompatible_context, finite_wires };
struct OverlapFinding {
    // Claim: no common stream can match both forms in any allowed context.
    // Refuted includes a concrete common-input witness.
    // An intentional alias or distinct priority does NOT mean disjointness.
    std::string form_id, other_form_id, reason;
    Verdict verdict=Verdict::unknown;
    bool declared_alias=false, distinct_priority=false;
    OverlapProof proof=OverlapProof::none;
    std::optional<std::size_t> conflicting_wire_bit;
    std::optional<Counterexample> counterexample;
    std::size_t candidates=0;
    bool exhaustive=false;
};
struct OverlapReport {
    Verdict verdict=Verdict::unknown;
    std::vector<OverlapFinding> pairs;
    std::size_t candidates=0;
    bool truncated=false;
};
// Recheck a CCINT fixed-mask contradiction certificate against the original
// form metadata, without invoking either encoder or decoder.
bool recheck_mask_conflict(const Form&,const Form&,std::size_t wire_bit) noexcept;
// Revalidate concrete overlap evidence independently of the native codec.
// Checks the named forms, resolved common context, bytes and both operands;
// false means the evidence is invalid (not that the forms are disjoint).
bool recheck_overlap_witness(const Profile&,const Form&,const Form&,const Counterexample&);
OverlapFinding verify_overlap(const Profile&,const Form&,const Form&,const VerificationBudget& = {});
// Replay a disjointness claim against current metadata under caller-supplied
// budgets. A truncated replay or a changed proof premise returns false.
bool recheck_overlap_proof(const Profile&,const Form&,const Form&,const OverlapFinding&,const VerificationBudget& = {});
OverlapReport verify_overlaps(const Profile&,const VerificationBudget& = {});

struct GoldenCase {
    std::string name, form_id;
    std::vector<std::uint64_t> operands;
    Bytes expected;
    // Empty means form_id, or its explicitly declared canonical alias target.
    std::string expected_decoded_form;
};
struct GoldenFinding {
    std::string name, reason;
    Verdict verdict=Verdict::unknown;
    std::optional<Counterexample> counterexample;
};
struct GoldenReport {
    // Claim is restricted to the supplied independent expected byte corpus.
    Verdict verdict=Verdict::unknown;
    std::vector<GoldenFinding> cases;
    bool truncated=false;
};
GoldenReport verify_goldens(const Codec&,std::span<const GoldenCase>,const VerificationBudget& = {});
} // namespace edir
#endif
