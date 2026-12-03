// W08 standalone test -- depends only on the header-only canonical bridge.
// Build:
//   cd $DYN && g++ -std=c++20 -O1 -Wall -Wextra -I host/include
//       host/tests/bridge_test.cpp -o /tmp/bridge_test && /tmp/bridge_test
// Sanitizers:
//   g++ -std=c++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined
//       -I host/include host/tests/bridge_test.cpp -o /tmp/bridge_test_san
#include <dynamo/canonical_bridge.hpp>

#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

int passed = 0;

void check(bool cond, const std::string &msg) {
    if (!cond) throw std::runtime_error("CHECK FAILED: " + msg);
    ++passed;
}

bool has_rejection(const dynamo::sem::bridge::BridgeReport &r,
                   std::string_view code) {
    for (const auto &x : r.rejected)
        if (x.code == code) return true;
    return false;
}

bool has_rejection_item(const dynamo::sem::bridge::BridgeReport &r,
                        std::string_view code, std::string_view item) {
    for (const auto &x : r.rejected)
        if (x.code == code && x.item == item) return true;
    return false;
}

constexpr std::string_view kCcamr = R"SEXP(
(dynamo-profile
  (name bridge-demo)
  (operation add
    (operands (a int:32) (b int:32))
    (results (r int:32))
    (traits Pure Commutative)
    (effects Pure)
    (semantics (Add 32 (Var 32 "a") (Var 32 "b"))))
  (operation ret
    (operands (v int:32))
    (effects Control)
    (semantics (Var 32 "v"))))
)SEXP";

constexpr std::string_view kExotic = R"SEXP(
(dynamo-profile
  (name exotic)
  (macro (name fuse))
  (operation wfoo
    (operands (a int:32))
    (results (r int:32))
    (traits Telepathic)
    (effects Pure)
    (semantics (Frobnicate 32 (Var 32 "a")))))
)SEXP";

dynamo::sem::bridge::BridgeDecl add_decl(unsigned width = 32) {
    dynamo::sem::bridge::BridgeDecl d;
    d.name = "add";
    d.operands = {{"a", "int:" + std::to_string(width)},
                  {"b", "int:" + std::to_string(width)}};
    d.results = {{"r", "int:" + std::to_string(width)}};
    d.traits = {"Pure", "Commutative"};
    d.effects = {"Pure"};
    d.semantics = "(Add " + std::to_string(width) + " (Var " +
                  std::to_string(width) + " \"a\") (Var " +
                  std::to_string(width) + " \"b\"))";
    return d;
}

dynamo::sem::bridge::BridgeDecl ret_decl(unsigned width = 32) {
    dynamo::sem::bridge::BridgeDecl d;
    d.name = "ret";
    d.operands = {{"v", "int:" + std::to_string(width)}};
    d.effects = {"Control"};
    d.semantics = "(Var " + std::to_string(width) + " \"v\")";
    return d;
}

dynamo::SsaOperand value(std::string name) {
    return dynamo::SsaOperand{std::move(name), ""};
}

// ---------------------------------------------------------------------------
void test_ccamr_declaration() {
    using namespace dynamo::sem;
    using namespace dynamo::sem::bridge;

    BridgeReport r = from_ccamr_declaration(kCcamr);
    check(r.ok(), "CCAMR declaration bridges cleanly: " + r.detail);
    check(r.source == SourceKind::CcamrDeclaration, "CCAMR source kind");
    check(r.count() == 2, "CCAMR bridged two operations");
    check(r.rejected.empty(), "CCAMR has no rejections");
    check(r.source_items == 2, "CCAMR source item count");

    const OperationDecl *add = r.model.find("add");
    check(add != nullptr, "CCAMR add exists");
    check(add->operands.size() == 2 && add->results.size() == 1,
          "CCAMR add arity preserved");
    check(add->operands[0].name == "a" && add->operands[0].type == t_int(32),
          "CCAMR add operand 0 preserved");
    check(add->operands[1].name == "b" && add->operands[1].type == t_int(32),
          "CCAMR add operand 1 preserved");
    check(add->results[0].name == "r" && add->results[0].type == t_int(32),
          "CCAMR add result preserved");
    check(add->effects.has(Effect::Pure), "CCAMR add effect Pure preserved");
    check(add->traits.size() == 2, "CCAMR add traits preserved");
    check(expr_to_sexp(add->semantics) ==
              "(Add 32 (Var 32 \"a\") (Var 32 \"b\"))",
          "CCAMR add semantics preserved exactly");

    const OperationDecl *ret = r.model.find("ret");
    check(ret != nullptr, "CCAMR ret exists");
    check(ret->operands.size() == 1 && ret->results.empty(),
          "CCAMR ret arity preserved");
    check(ret->effects.has(Effect::Control), "CCAMR ret Control effect preserved");
    check(expr_to_sexp(ret->semantics) == "(Var 32 \"v\")",
          "CCAMR ret semantics preserved exactly");

    // Deterministic model + report serialization.
    BridgeReport again = from_ccamr_declaration(kCcamr);
    check(again.model.to_json() == r.model.to_json(),
          "CCAMR bridge model serialization is deterministic");
    check(again.model.canonical_hash() == r.model.canonical_hash(),
          "CCAMR bridge model canonical hash is deterministic");
    check(again.to_json() == r.to_json(),
          "CCAMR bridge report serialization is deterministic");
    check(again.canonical_hash() == r.canonical_hash(),
          "CCAMR bridge report hash is deterministic");
    check(SemanticModel::from_json(r.model.to_json()).to_json() ==
              r.model.to_json(),
          "bridged canonical model JSON round-trips");

    check(r.to_json().find("\"source\":\"ccamr-declaration\"") !=
              std::string::npos,
          "report names the source kind");
    std::cout << "[PASS] CCAMR declaration -> canonical model (2 ops)\n";
}

void test_ccamr_unsupported_is_explicit() {
    using namespace dynamo::sem::bridge;

    BridgeReport r = from_ccamr_declaration(kExotic);
    check(!r.ok(), "exotic CCAMR declaration is rejected");
    check(r.model.size() == 0, "no approximated model is returned");
    check(has_rejection(r, "ccamr.Unsupported"),
          "ingest status is reported explicitly");
    bool named_macro = false, named_trait = false, named_op = false;
    for (const auto &x : r.rejected) {
        if (x.item.find("macro") != std::string::npos) named_macro = true;
        if (x.item.find("Telepathic") != std::string::npos) named_trait = true;
        if (x.item.find("Frobnicate") != std::string::npos) named_op = true;
    }
    check(named_macro && named_trait && named_op,
          "every unsupported construct is named in the rejection list");

    // Budget exhaustion and syntax errors are mapped to explicit statuses; no
    // partial model is ever returned.
    dynamo::sem::Budget tiny;
    tiny.max_nodes = 1;
    BridgeReport budget = from_ccamr_declaration(kCcamr, tiny);
    check(!budget.ok(), "CCAMR budget exhaustion rejected");
    check(has_rejection(budget, "ccamr.BudgetExceeded"),
          "CCAMR budget status named");
    check(budget.model.size() == 0, "budget exhaustion returns no model");

    BridgeReport malformed = from_ccamr_declaration("(dynamo-profile");
    check(!malformed.ok(), "malformed CCAMR rejected");
    check(has_rejection(malformed, "ccamr.Malformed"),
          "CCAMR malformed status named");
    check(malformed.model.size() == 0, "malformed input returns no model");

    std::cout << "[PASS] unsupported CCAMR constructs rejected explicitly\n";
}

void test_ssa_program() {
    using namespace dynamo::sem;
    using namespace dynamo::sem::bridge;

    BridgeReport ccamr = from_ccamr_declaration(kCcamr);
    check(ccamr.ok(), "CCAMR seed model is valid");
    // The SSA bridge consumes the SAME canonical declarations -- no second
    // semantics catalogue.
    BridgeCatalog catalog = BridgeCatalog::from_model(ccamr.model);

    dynamo::SsaProgram p;
    p.ir = "bridge-demo";
    p.entry = "entry";
    p.parameters = {{"x", "i32"}, {"y", "i32"}};

    dynamo::SsaInstruction add1;
    add1.op = "add";
    add1.result = "t1";
    add1.type = "i32";
    add1.args = {value("x"), value("y")};

    dynamo::SsaInstruction add2;
    add2.op = "add";
    add2.result = "t2";
    add2.type = "i32";
    add2.args = {value("y"), value("x")};

    dynamo::SsaInstruction ret;
    ret.op = "ret";
    ret.args = {value("t1")};

    p.blocks = {{"entry", {add1, add2, ret}}};

    BridgeReport r = from_ssa_program(p, catalog);
    check(r.ok(), "SSA program bridges cleanly: " + r.detail);
    check(r.source == SourceKind::SsaProgram, "SSA source kind");
    check(r.source_items == 3, "SSA instruction count");
    check(r.count() == 2, "SSA program uses two distinct canonical ops");

    const OperationDecl *add = r.model.find("add");
    check(add != nullptr && add->operands.size() == 2 &&
              add->results.size() == 1,
          "SSA add signature preserved");
    check(add->operands[0].type == t_int(32) &&
              add->operands[1].type == t_int(32),
          "SSA add operand types preserved");
    check(add->results[0].type == t_int(32), "SSA add result type preserved");
    check(add->effects.has(Effect::Pure), "SSA add Pure effect preserved");
    check(expr_to_sexp(add->semantics) ==
              expr_to_sexp(ccamr.model.find("add")->semantics),
          "SSA bridge reuses the CCAMR canonical semantics verbatim");

    const OperationDecl *retop = r.model.find("ret");
    check(retop != nullptr && retop->operands.size() == 1 &&
              retop->results.empty(),
          "SSA ret signature preserved");
    check(retop->effects.has(Effect::Control),
          "SSA ret Control effect preserved");

    // Reordering independent instructions must not change serialization.
    dynamo::SsaProgram reordered = p;
    reordered.blocks[0].instructions = {add2, add1, ret};
    BridgeReport r2 = from_ssa_program(reordered, catalog);
    check(r2.ok(), "reordered SSA program still bridges");
    check(r2.model.to_json() == r.model.to_json(),
          "SSA model serialization is order-independent");
    check(r2.to_json() == r.to_json(),
          "SSA report serialization is order-independent");
    check(r2.canonical_hash() == r.canonical_hash(),
          "SSA report hash is order-independent");
    std::cout << "[PASS] typed SSA program -> canonical model (shared semantics)\n";
}

void test_ssa_rejections() {
    using namespace dynamo::sem::bridge;

    BridgeReport ccamr = from_ccamr_declaration(kCcamr);
    BridgeCatalog catalog = BridgeCatalog::from_model(ccamr.model);

    auto base = [] {
        dynamo::SsaProgram p;
        p.ir = "reject-demo";
        p.entry = "entry";
        p.parameters = {{"x", "i32"}, {"y", "i32"}};
        return p;
    };

    // 1. Unknown operation: no invented semantics from the name.
    {
        dynamo::SsaProgram p = base();
        dynamo::SsaInstruction bad;
        bad.op = "frobnicate";
        bad.result = "z";
        bad.type = "i32";
        bad.args = {value("x")};
        p.blocks = {{"entry", {bad}}};
        BridgeReport r = from_ssa_program(p, catalog);
        check(!r.ok(), "unknown SSA op rejected");
        check(r.model.size() == 0, "unknown SSA op not approximated");
        check(has_rejection_item(r, "ssa.unbound-operation", "frobnicate"),
              "unknown SSA op named explicitly");
    }

    // 2. Operand type mismatch.
    {
        dynamo::SsaProgram p = base();
        p.parameters[1].type = "i64";
        dynamo::SsaInstruction add;
        add.op = "add";
        add.result = "t";
        add.type = "i32";
        add.args = {value("x"), value("y")};
        p.blocks = {{"entry", {add}}};
        BridgeReport r = from_ssa_program(p, catalog);
        check(!r.ok(), "SSA operand type mismatch rejected");
        check(has_rejection_item(r, "ssa.operand-type", "add"),
              "SSA operand type rejection named");
    }

    // 3. Unsupported SSA type.
    {
        dynamo::SsaProgram p = base();
        p.parameters[0].type = "i128";
        BridgeReport r = from_ssa_program(p, catalog);
        check(!r.ok(), "SSA unsupported type rejected");
        check(has_rejection(r, "ssa.unsupported-type"),
              "SSA unsupported type rejection code");
    }

    // 4. Missing result type.
    {
        dynamo::SsaProgram p = base();
        dynamo::SsaInstruction add;
        add.op = "add";
        add.result = "t";
        add.args = {value("x"), value("y")};
        p.blocks = {{"entry", {add}}};
        BridgeReport r = from_ssa_program(p, catalog);
        check(!r.ok(), "SSA missing result type rejected");
        check(has_rejection_item(r, "ssa.missing-result-type", "t"),
              "SSA missing result type named");
    }

    // 5. Result type mismatch.
    {
        dynamo::SsaProgram p = base();
        dynamo::SsaInstruction add;
        add.op = "add";
        add.result = "t";
        add.type = "i64";
        add.args = {value("x"), value("y")};
        p.blocks = {{"entry", {add}}};
        BridgeReport r = from_ssa_program(p, catalog);
        check(!r.ok(), "SSA result type mismatch rejected");
        check(has_rejection_item(r, "ssa.result-type", "add"),
              "SSA result type rejection named");
    }

    // 6. Duplicate value definition.
    {
        dynamo::SsaProgram p = base();
        p.parameters = {{"x", "i32"}, {"x", "i32"}};
        BridgeReport r = from_ssa_program(p, catalog);
        check(!r.ok(), "SSA duplicate definition rejected");
        check(has_rejection_item(r, "ssa.duplicate-definition", "x"),
              "SSA duplicate definition named");
    }

    // 7. Operand arity mismatch.
    {
        dynamo::SsaProgram p = base();
        dynamo::SsaInstruction add;
        add.op = "add";
        add.result = "t";
        add.type = "i32";
        add.args = {value("x")};
        p.blocks = {{"entry", {add}}};
        BridgeReport r = from_ssa_program(p, catalog);
        check(!r.ok(), "SSA operand count mismatch rejected");
        check(has_rejection_item(r, "ssa.operand-count", "add"),
              "SSA operand count rejection named");
    }

    std::cout << "[PASS] SSA unsupported constructs rejected explicitly\n";
}

void test_legacy_model() {
    using namespace dynamo::sem;
    using namespace dynamo::sem::bridge;

    BridgeReport ccamr = from_ccamr_declaration(kCcamr);
    BridgeCatalog catalog = BridgeCatalog::from_model(ccamr.model);

    LegacyModelView view = legacy_model_view(
        "legacy-demo", "graphical",
        {dynamo::Operation{"add", {"a", "b"}, std::string("r")}});

    BridgeReport r = from_legacy_model(view, catalog);
    check(r.ok(), "legacy Model bridges cleanly: " + r.detail);
    check(r.source == SourceKind::LegacyModel, "legacy source kind");
    check(r.count() == 1, "legacy one operation bridged");
    const OperationDecl *add = r.model.find("add");
    check(add != nullptr, "legacy add exists");
    check(add->operands.size() == 2 && add->results.size() == 1,
          "legacy arity preserved");
    check(add->operands[0].name == "a" && add->operands[1].name == "b" &&
              add->results[0].name == "r",
          "legacy operand/result names preserved");
    check(add->effects.has(Effect::Pure), "legacy effect preserved");
    check(expr_to_sexp(add->semantics) ==
              expr_to_sexp(ccamr.model.find("add")->semantics),
          "legacy bridge reuses canonical semantics verbatim");

    // Refuse to rename a legacy operand; this is not a cosmetic difference.
    LegacyModelView renamed = legacy_model_view(
        "legacy-demo", "graphical",
        {dynamo::Operation{"add", {"lhs", "rhs"}, std::string("r")}});
    BridgeReport rn = from_legacy_model(renamed, catalog);
    check(!rn.ok(), "legacy operand rename rejected");
    check(has_rejection_item(rn, "legacy.operand-name", "add"),
          "legacy operand rename named");

    // Unbound legacy operation: names alone are not semantics.
    LegacyModelView unbound = legacy_model_view(
        "legacy-demo", "graphical",
        {dynamo::Operation{"mystery", {"a"}, std::nullopt}});
    BridgeReport ru = from_legacy_model(unbound, catalog);
    check(!ru.ok(), "unbound legacy operation rejected");
    check(has_rejection_item(ru, "legacy.unbound-operation", "mystery"),
          "unbound legacy operation named");

    std::cout << "[PASS] legacy Model -> canonical model (catalog semantics)\n";
}

void test_register_vm() {
    using namespace dynamo::sem;
    using namespace dynamo::sem::bridge;

    BridgeCatalog catalog;
    check(catalog.add(add_decl(64)), "register catalog add");
    catalog.bind("i64.add.checked", "add");

    dynamo::RegisterVmProfile p;
    p.register_type = "Other.Reg";
    p.register_count = 8;
    p.state = {{"registers", "Other.Reg"}, {"memory", "i64"}, {"pc", "i64"}};
    p.operations = {"iadd"};
    p.semantics = {{"iadd", "i64.add.checked"}};

    BridgeReport r = from_register_vm(p, catalog);
    check(r.ok(), "register VM profile bridges cleanly: " + r.detail);
    check(r.source == SourceKind::RegisterVmProfile, "register VM source kind");
    check(r.count() == 1, "register VM one op bridged");
    const OperationDecl *add = r.model.find("add");
    check(add != nullptr && add->operands.size() == 2 &&
              add->results.size() == 1,
          "register VM signature preserved");
    check(add->operands[0].type == t_int(64) && add->results[0].type == t_int(64),
          "register VM i64 types preserved");
    check(!r.notes.empty(), "register/state metadata is reported as out of scope");

    // Two profile names may share one canonical operation (alias), which is not
    // a failure: the canonical model describes operations, not mnemonics.
    dynamo::RegisterVmProfile alias = p;
    alias.operations = {"iadd", "iadd.alias"};
    alias.semantics.push_back({"iadd.alias", "i64.add.checked"});
    dynamo::sem::bridge::BridgeReport ra = from_register_vm(alias, catalog);
    check(ra.ok(), "register VM alias mapping bridges cleanly: " + ra.detail);
    check(ra.count() == 1, "register VM alias keeps one canonical operation");

    // Documentation-only operation: explicit rejection, not a guessed meaning.
    dynamo::RegisterVmProfile p2 = p;
    p2.operations = {"iadd", "idoc"};
    BridgeReport r2 = from_register_vm(p2, catalog);
    check(!r2.ok(), "unbound register VM op rejected");
    check(r2.model.size() == 1, "bound register VM op still bridged");
    check(has_rejection_item(r2, "register-vm.unbound-semantics", "idoc"),
          "unbound register VM op named");

    // Opaque binding with no catalog mapping.
    dynamo::RegisterVmProfile p3 = p;
    p3.semantics = {{"iadd", "i256.magic"}};
    BridgeReport r3 = from_register_vm(p3, catalog);
    check(!r3.ok(), "unknown register VM binding rejected");
    check(has_rejection_item(r3, "register-vm.unknown-binding", "iadd"),
          "unknown register VM binding named");

    std::cout << "[PASS] register VM profile -> canonical model\n";
}

void test_stack_vm() {
    using namespace dynamo::sem;
    using namespace dynamo::sem::bridge;

    BridgeCatalog catalog;
    check(catalog.add(add_decl(32)), "stack catalog add");
    BridgeDecl c;
    c.name = "const";
    c.results = {{"r", "int:32"}};
    c.traits = {"Pure"};
    c.effects = {"Pure"};
    c.semantics = "(Const 32 7)";
    check(catalog.add(c), "stack catalog const");
    catalog.bind("i32.add.checked", "add");
    catalog.bind("i32.const", "const");

    dynamo::StackVmProfile p;
    p.value_type = "i32";
    p.verification = "height";
    p.state = {{"operand_stack", "i32"}};
    p.instructions = {
        dynamo::StackVmInstruction{"iconst", {std::uint8_t{0x10}}, 0, 1, "i32.const"},
        dynamo::StackVmInstruction{"iadd", {std::uint8_t{0x11}}, 2, 1, "i32.add.checked"}};

    BridgeReport r = from_stack_vm(p, catalog);
    check(r.ok(), "stack VM profile bridges cleanly: " + r.detail);
    check(r.source == SourceKind::StackVmProfile, "stack VM source kind");
    check(r.count() == 2, "stack VM two ops bridged");
    check(r.model.find("add") != nullptr && r.model.find("const") != nullptr,
          "stack VM ops exist");
    check(r.model.find("add")->operands.size() == 2 &&
              r.model.find("add")->results.size() == 1,
          "stack VM add signature matches pop/push");
    check(r.model.find("const")->operands.empty() &&
              r.model.find("const")->results.size() == 1,
          "stack VM const signature matches pop/push");

    // An alias mnemonic with the same semantics is not a duplicate failure.
    dynamo::StackVmProfile alias = p;
    alias.instructions.push_back(
        dynamo::StackVmInstruction{"push7", {std::uint8_t{0x14}}, 0, 1,
                                   "i32.const"});
    dynamo::sem::bridge::BridgeReport ra = from_stack_vm(alias, catalog);
    check(ra.ok(), "stack VM alias mapping bridges cleanly: " + ra.detail);
    check(ra.count() == 2, "stack VM alias keeps one canonical operation");

    // pop/push mismatch: the declared stack effect disagrees with the canonical
    // signature. Refuse instead of silently choosing one.
    dynamo::StackVmProfile bad = p;
    bad.instructions.push_back(
        dynamo::StackVmInstruction{"iadddup", {std::uint8_t{0x12}}, 1, 2,
                           "i32.add.checked"});
    BridgeReport rb = from_stack_vm(bad, catalog);
    check(!rb.ok(), "stack effect mismatch rejected");
    check(has_rejection_item(rb, "stack-vm.stack-effect", "iadddup"),
          "stack effect mismatch named");

    // Missing semantics: documentation-only instruction is not bridged.
    dynamo::StackVmProfile unbound = p;
    unbound.instructions.push_back(
        dynamo::StackVmInstruction{"ipop", {std::uint8_t{0x13}}, 1, 0, std::nullopt});
    BridgeReport ru = from_stack_vm(unbound, catalog);
    check(!ru.ok(), "unbound stack op rejected");
    check(has_rejection_item(ru, "stack-vm.unbound-semantics", "ipop"),
          "unbound stack op named");

    std::cout << "[PASS] stack VM profile -> canonical model\n";
}

void test_declaration_rejections() {
    using namespace dynamo::sem::bridge;

    auto run = [](std::vector<BridgeDecl> ds) {
        return from_declarations(ds, "decl-demo");
    };

    // Unknown/canonical-mismatched type: "i32" is SSA shorthand, not canonical.
    {
        BridgeDecl d = add_decl();
        d.operands[0].type = "i32";
        BridgeReport r = run({d});
        check(!r.ok(), "non-canonical type rejected");
        check(has_rejection_item(r, "decl.unknown-type", "add"),
              "non-canonical type named");
    }
    // Unknown trait.
    {
        BridgeDecl d = add_decl();
        d.traits = {"Telepathic"};
        BridgeReport r = run({d});
        check(has_rejection_item(r, "decl.unknown-trait", "add"),
              "unknown trait named");
    }
    // Unknown effect.
    {
        BridgeDecl d = add_decl();
        d.effects = {"Glows"};
        BridgeReport r = run({d});
        check(has_rejection_item(r, "decl.unknown-effect", "add"),
              "unknown effect named");
    }
    // Unknown semantics op tag must not become Op::Undef.
    {
        BridgeDecl d = add_decl();
        d.semantics = "(Frobnicate 32 (Var 32 \"a\"))";
        BridgeReport r = run({d});
        check(has_rejection_item(r, "decl.unsupported-semantics", "add"),
              "unknown semantics op named");
        check(r.model.size() == 0, "unknown semantics not approximated");
    }
    // Malformed semantics arity.
    {
        BridgeDecl d = add_decl();
        d.semantics = "(Add 32)";
        BridgeReport r = run({d});
        check(has_rejection_item(r, "decl.malformed-semantics", "add"),
              "malformed semantics named");
    }
    // Missing semantics: names alone are not a meaning.
    {
        BridgeDecl d = add_decl();
        d.semantics.clear();
        BridgeReport r = run({d});
        check(has_rejection_item(r, "decl.missing-semantics", "add"),
              "missing semantics named");
    }
    // WidthIn constraint cannot be preserved through canonical to_string().
    {
        BridgeDecl d = add_decl();
        d.constraints = {"WidthIn(0,32)"};
        BridgeReport r = run({d});
        check(has_rejection_item(r, "decl.unsupported-constraint", "add"),
              "lossy constraint named");
    }
    // Duplicate declaration.
    {
        BridgeReport r = run({add_decl(), add_decl()});
        check(has_rejection_item(r, "decl.duplicate", "add"),
              "duplicate declaration named");
        check(r.model.size() == 1, "first declaration kept, duplicate rejected");
    }

    std::cout << "[PASS] declaration defects rejected explicitly\n";
}

void test_declarations_order_independent() {
    using namespace dynamo::sem::bridge;

    BridgeDecl ret = ret_decl();
    BridgeDecl add = add_decl();
    BridgeReport a = from_declarations({add, ret}, "order-demo");
    BridgeReport b = from_declarations({ret, add}, "order-demo");
    check(a.ok() && b.ok(), "both declaration orders bridge");
    check(a.model.to_json() == b.model.to_json(),
          "model serialization is order-independent");
    check(a.to_json() == b.to_json(),
          "report serialization is order-independent");
    check(a.canonical_hash() == b.canonical_hash(),
          "report hash is order-independent");
    std::cout << "[PASS] declaration order does not affect serialization\n";
}

} // namespace

int main() {
    try {
        test_ccamr_declaration();
        test_ccamr_unsupported_is_explicit();
        test_ssa_program();
        test_ssa_rejections();
        test_legacy_model();
        test_register_vm();
        test_stack_vm();
        test_declaration_rejections();
        test_declarations_order_independent();
        std::cout << "bridge_test: " << passed << " checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "bridge_test FAILED: " << e.what() << "\n";
        return 1;
    }
}
