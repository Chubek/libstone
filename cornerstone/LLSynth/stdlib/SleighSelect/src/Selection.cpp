// SLEIGH-derived candidate rules and the public C ABI.
//
// `deriveRules` inspects every constructor's p-code body.  A body that is
// exactly one assignment or one export of a pure expression becomes a rule:
// the expression tree is the match pattern, constructor operands named by the
// expression become `$variables`, token-field operands that are not registers
// become `(const $name)` so they fold integer leaves, and the display text
// becomes the assembly template.  Anything else (multiple statements, locals,
// control flow, memory, macro calls, plain copies) is reported in `skipped`
// instead of being guessed at.
#include "SleighSelectApi.h"

#include "Selection.hpp"

#include "SleighInternal.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sleighsel {
namespace {

std::string trimmed(const std::string &text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string lowerAscii(const std::string &text) {
    std::string out = text;
    for (char &character : out) {
        character = static_cast<char>(
            std::tolower(static_cast<unsigned char>(character)));
    }
    return out;
}

std::vector<std::string> splitIncludePaths(const std::string &text) {
    std::vector<std::string> paths;
    std::string current;
    for (char character : text) {
        if (character == ':' || character == '\n') {
            const std::string entry = trimmed(current);
            if (!entry.empty()) {
                paths.push_back(entry);
            }
            current.clear();
        } else {
            current.push_back(character);
        }
    }
    const std::string entry = trimmed(current);
    if (!entry.empty()) {
        paths.push_back(entry);
    }
    return paths;
}

std::string withoutQuotes(const std::string &text) {
    if (text.size() >= 2) {
        const char first = text.front();
        if ((first == '"' || first == '\'') && text.back() == first) {
            return text.substr(1, text.size() - 2);
        }
    }
    return text;
}

std::map<std::string, std::string> parseDefines(const std::string &text) {
    std::map<std::string, std::string> defines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        const std::string line = trimmed(
            text.substr(start, end == std::string::npos ? std::string::npos
                                                        : end - start));
        if (!line.empty() && line[0] != '#') {
            const std::size_t equals = line.find('=');
            if (equals == std::string::npos) {
                defines[line] = "";
            } else {
                const std::string name = trimmed(line.substr(0, equals));
                if (!name.empty()) {
                    defines[name] =
                        withoutQuotes(trimmed(line.substr(equals + 1)));
                }
            }
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return defines;
}

std::string plainMnemonic(const std::string &mnemonic) {
    if (!mnemonic.empty() && mnemonic[0] == ':') {
        return mnemonic.substr(1);
    }
    return mnemonic;
}

bool isIdentifierChar(char character) {
    return std::isalnum(static_cast<unsigned char>(character)) != 0 ||
           character == '_' || character == '.';
}

// Collapse the display spelling into a readable assembly template: drop the
// spaces the SLEIGH display splitter leaves around punctuation, then replace
// operand names with `{name}` placeholders.
std::string displayTemplate(const std::string &display,
                            const std::vector<std::string> &operands) {
    std::string spaced;
    for (char character : display) {
        if (std::isspace(static_cast<unsigned char>(character)) != 0) {
            if (!spaced.empty() && spaced.back() != ' ') {
                spaced += ' ';
            }
            continue;
        }
        const bool dropSpace =
            !spaced.empty() && spaced.back() == ' ' &&
            (character == ',' || character == ')' || character == ']');
        if (dropSpace) {
            spaced.pop_back();
        }
        spaced += character;
        if (character == ',' || character == '(') {
            spaced += ' ';
        }
    }
    spaced = trimmed(spaced);

    std::set<std::string> names(operands.begin(), operands.end());
    std::string out;
    std::size_t index = 0;
    while (index < spaced.size()) {
        const char character = spaced[index];
        if (!isIdentifierChar(character)) {
            out += character;
            ++index;
            continue;
        }
        std::size_t end = index;
        while (end < spaced.size() && isIdentifierChar(spaced[end])) {
            ++end;
        }
        const std::string word = spaced.substr(index, end - index);
        if (names.count(word) != 0) {
            out += '{';
            out += word;
            out += '}';
        } else {
            out += word;
        }
        index = end;
    }
    return out;
}

const std::set<std::string> &pureBinaryOperators() {
    static const std::set<std::string> operators = {
        "+",  "-",  "*",  "/",  "%",  "<<", ">>", "&",  "|",  "^",
        "==", "!=", "<",  "<=", ">",  ">=", "&&", "||", "f+", "f-",
        "f*", "f/",
    };
    return operators;
}

const std::set<std::string> &pureUnaryOperators() {
    static const std::set<std::string> operators = {"-", "~", "!", "f-"};
    return operators;
}

struct FieldIndex {
    std::map<std::string, std::size_t> fieldToken;
    std::set<std::string> registerFields;
    // Subtables whose p-code only reshapes encoded fields (for example the
    // RISC-V `immI` subtable).  Operands naming them are immediate values.
    std::set<std::string> immediateTables;

    void build(const sleigh::Spec &spec) {
        for (std::size_t token = 0; token < spec.tokens.size(); ++token) {
            for (const sleigh::FieldDef &field : spec.tokens[token].fields) {
                fieldToken.emplace(field.name, token);
            }
        }
        for (const sleigh::AttachDef &attachment : spec.attachments) {
            if (attachment.kind != "variables") {
                continue;
            }
            for (const std::string &name : attachment.names) {
                registerFields.insert(name);
            }
        }
        classifyTables(spec);
    }

    void classifyTables(const sleigh::Spec &spec) {
        std::set<std::string> rejected;
        for (const sleigh::ConstructorDef &constructor : spec.constructors) {
            if (constructor.table.empty() || constructor.semantics.empty()) {
                continue;
            }
            std::set<std::string> identifiers;
            bool impure = false;
            for (const sleigh::StmtPtr &statement : constructor.semantics) {
                collectStatement(statement, identifiers, impure);
            }
            if (impure) {
                rejected.insert(constructor.table);
                continue;
            }
            bool anyField = false;
            bool anyRegister = false;
            for (const std::string &identifier : identifiers) {
                if (registerFields.count(identifier) != 0) {
                    anyRegister = true;
                } else if (fieldToken.count(identifier) != 0) {
                    anyField = true;
                }
            }
            if (!anyField || anyRegister) {
                rejected.insert(constructor.table);
            } else {
                immediateTables.insert(constructor.table);
            }
        }
        for (const std::string &name : rejected) {
            immediateTables.erase(name);
        }
    }

    void collectExpression(const sleigh::ExprPtr &expr,
                           std::set<std::string> &out, bool &impure) {
        if (!expr) {
            return;
        }
        switch (expr->kind) {
        case sleigh::ExprKind::Identifier:
            out.insert(expr->text);
            break;
        case sleigh::ExprKind::Deref:
        case sleigh::ExprKind::Call:
        case sleigh::ExprKind::Indirect:
        case sleigh::ExprKind::Label:
            impure = true;
            break;
        default:
            break;
        }
        for (const sleigh::ExprPtr &arg : expr->args) {
            collectExpression(arg, out, impure);
        }
    }

    void collectStatement(const sleigh::StmtPtr &stmt,
                          std::set<std::string> &out, bool &impure) {
        if (!stmt) {
            return;
        }
        if (stmt->kind == sleigh::StmtKind::Build ||
            stmt->kind == sleigh::StmtKind::CrossBuild ||
            stmt->kind == sleigh::StmtKind::Goto ||
            stmt->kind == sleigh::StmtKind::Call) {
            impure = true;
        }
        collectExpression(stmt->target, out, impure);
        collectExpression(stmt->value, out, impure);
        for (const sleigh::StmtPtr &child : stmt->body) {
            collectStatement(child, out, impure);
        }
    }
};

struct ExprConverter {
    const std::set<std::string> &operands;
    const FieldIndex &fields;
    std::string error;

    NodePtr convert(const sleigh::ExprPtr &expr) {
        if (!expr) {
            error = "missing p-code expression";
            return nullptr;
        }
        switch (expr->kind) {
        case sleigh::ExprKind::IntLiteral:
            return makeInt(expr->intValue);
        case sleigh::ExprKind::Identifier: {
            const std::string &name = expr->text;
            if (operands.count(name) == 0) {
                return makeOp(name);
            }
            if (fields.registerFields.count(name) != 0) {
                return makeVar(name);
            }
            if (fields.fieldToken.count(name) != 0 ||
                fields.immediateTables.count(name) != 0) {
                // A non-register token field or an immediate subtable.
                return makeOp("const", {makeVar(name)});
            }
            return makeVar(name);
        }
        case sleigh::ExprKind::Unary: {
            if (expr->args.size() != 1) {
                error = "unary expression has " +
                        std::to_string(expr->args.size()) + " operands";
                return nullptr;
            }
            if (pureUnaryOperators().count(expr->text) == 0) {
                error = "unary operator '" + expr->text +
                        "' is not a pure tree operation";
                return nullptr;
            }
            NodePtr kid = convert(expr->args[0]);
            if (!kid) {
                return nullptr;
            }
            return makeOp(expr->text, {kid});
        }
        case sleigh::ExprKind::Binary: {
            if (expr->args.size() != 2) {
                error = "binary expression has " +
                        std::to_string(expr->args.size()) + " operands";
                return nullptr;
            }
            if (pureBinaryOperators().count(expr->text) == 0) {
                error = "operator '" + expr->text +
                        "' is not a pure tree operation";
                return nullptr;
            }
            NodePtr left = convert(expr->args[0]);
            if (!left) {
                return nullptr;
            }
            NodePtr right = convert(expr->args[1]);
            if (!right) {
                return nullptr;
            }
            return makeOp(expr->text, {left, right});
        }
        case sleigh::ExprKind::Call:
            error = "p-code call '" + expr->text +
                    "' is not a pure tree operation";
            return nullptr;
        case sleigh::ExprKind::Deref:
            error = "memory access is not a pure tree operation";
            return nullptr;
        case sleigh::ExprKind::Sized:
            error = "explicit result sizing is not supported";
            return nullptr;
        case sleigh::ExprKind::BitRange:
            error = "bit-range extraction is not supported";
            return nullptr;
        case sleigh::ExprKind::Indirect:
            error = "indirect operand is not supported";
            return nullptr;
        case sleigh::ExprKind::Label:
            error = "label reference is not supported";
            return nullptr;
        }
        error = "unsupported p-code expression";
        return nullptr;
    }
};

void collectPatternFields(const sleigh::PatternPtr &pattern,
                          std::set<std::string> &out) {
    if (!pattern) {
        return;
    }
    switch (pattern->kind) {
    case sleigh::PatternKind::Constraint:
    case sleigh::PatternKind::Operand:
        if (!pattern->name.empty()) {
            out.insert(pattern->name);
        }
        break;
    default:
        break;
    }
    for (const sleigh::PatternPtr &part : pattern->parts) {
        collectPatternFields(part, out);
    }
}

long long encodingBits(const sleigh::ConstructorDef &constructor,
                       const sleigh::Spec &spec, const FieldIndex &fields) {
    std::set<std::string> names;
    collectPatternFields(constructor.pattern, names);
    std::set<std::size_t> tokens;
    for (const std::string &name : names) {
        auto found = fields.fieldToken.find(name);
        if (found != fields.fieldToken.end()) {
            tokens.insert(found->second);
        }
    }
    long long bits = 0;
    for (std::size_t token : tokens) {
        bits += spec.tokens[token].size;
    }
    return bits;
}

} // namespace

void deriveRules(const sleigh::Spec &spec, DerivedRuleSet &out) {
    out = DerivedRuleSet();
    out.file = spec.file;
    out.constructors = spec.constructors.size();

    FieldIndex fields;
    fields.build(spec);

    std::set<std::string> usedNames;
    std::set<std::string> seenRules;

    for (std::size_t index = 0; index < spec.constructors.size(); ++index) {
        const sleigh::ConstructorDef &constructor = spec.constructors[index];
        const std::string mnemonic =
            plainMnemonic(constructor.mnemonic.empty()
                              ? constructor.display
                              : constructor.mnemonic);
        const auto skip = [&](const std::string &reason) {
            out.skipped.push_back({constructor.display, mnemonic, reason});
        };

        if (constructor.unimpl) {
            skip("constructor is marked unimpl");
            continue;
        }
        if (mnemonic.empty()) {
            skip("constructor has no mnemonic");
            continue;
        }
        if (constructor.semantics.size() != 1) {
            skip("p-code body has " +
                 std::to_string(constructor.semantics.size()) +
                 " statements; only a single assignment or export is derivable");
            continue;
        }

        const sleigh::StmtPtr &statement = constructor.semantics.front();
        std::string destination;
        sleigh::ExprPtr value;
        if (statement->kind == sleigh::StmtKind::Export) {
            value = statement->value;
        } else if (statement->kind == sleigh::StmtKind::Assign) {
            if (statement->target &&
                statement->target->kind == sleigh::ExprKind::Deref) {
                skip("p-code body writes memory");
                continue;
            }
            if (statement->target &&
                statement->target->kind == sleigh::ExprKind::Identifier) {
                const std::string &target = statement->target->text;
                if (std::find(constructor.operands.begin(),
                              constructor.operands.end(),
                              target) != constructor.operands.end()) {
                    destination = target;
                }
            }
            value = statement->value;
        } else {
            skip("p-code body is not a single assignment or export");
            continue;
        }
        if (!value) {
            skip("p-code body has no value expression");
            continue;
        }

        const std::set<std::string> operands(constructor.operands.begin(),
                                             constructor.operands.end());
        ExprConverter converter{operands, fields, std::string()};
        NodePtr pattern = converter.convert(value);
        if (!pattern) {
            skip(converter.error);
            continue;
        }
        if (pattern->kind == NodeKind::Var) {
            skip("p-code body is a plain copy; not a selection rule");
            continue;
        }
        if (pattern->kind == NodeKind::Op && pattern->kids.empty()) {
            skip("p-code body is a bare symbol; not a selection rule");
            continue;
        }
        // A statement destination that the expression also reads is already a
        // pattern variable; no extra destination binding is needed.
        if (!destination.empty() && pattern->kind != NodeKind::Op) {
            destination.clear();
        }

        Rule rule;
        rule.name = mnemonic;
        int suffix = 2;
        while (usedNames.count(rule.name) != 0) {
            rule.name = mnemonic + "#" + std::to_string(suffix++);
        }
        usedNames.insert(rule.name);
        rule.pattern = pattern;
        std::vector<NodePtr> emitOperands;
        for (const std::string &operand : constructor.operands) {
            emitOperands.push_back(makeVar(operand));
        }
        rule.emit = makeOp(mnemonic, emitOperands);
        rule.assembly = displayTemplate(constructor.display,
                                        constructor.operands);
        if (rule.assembly.empty()) {
            rule.assembly = mnemonic;
        }
        rule.table = constructor.table;
        rule.destinationVar = destination;
        rule.lenientPlaceholders = true;
        rule.derived = true;
        rule.order = out.rules.size();
        rule.encodingBits = encodingBits(constructor, spec, fields);
        rule.cost = rule.encodingBits > 0 ? (rule.encodingBits + 7) / 8 : 1;
        if (rule.cost < 1) {
            rule.cost = 1;
        }

        const std::string key = printNode(rule.pattern) + "|" +
                                printNode(rule.emit) + "|" + rule.assembly +
                                "|" + std::to_string(rule.cost);
        if (!seenRules.insert(key).second) {
            skip("duplicate of an already derived rule");
            continue;
        }
        out.rules.push_back(std::move(rule));
    }
}

JsonValue derivedRulesJson(const DerivedRuleSet &derived) {
    JsonValue root = JsonValue::objectValue();
    root.add("format", JsonValue::stringValue("llsynth-sleigh-selection"));
    root.add("version", JsonValue::numberValue(1));
    root.add("file", JsonValue::stringValue(derived.file));
    root.add("constructors",
             JsonValue::numberValue(
                 static_cast<long long>(derived.constructors)));

    JsonValue rules = JsonValue::arrayValue();
    for (const Rule &rule : derived.rules) {
        JsonValue item = JsonValue::objectValue();
        item.add("name", JsonValue::stringValue(rule.name));
        item.add("pattern", JsonValue::stringValue(printNode(rule.pattern)));
        item.add("emit", JsonValue::stringValue(printNode(rule.emit)));
        item.add("constructor",
                 JsonValue::stringValue(rule.emit && rule.emit->kind ==
                                                             NodeKind::Op
                                             ? plainMnemonic(rule.emit->text)
                                             : rule.name));
        item.add("assembly", JsonValue::stringValue(rule.assembly));
        item.add("table", JsonValue::stringValue(rule.table));
        item.add("cost", JsonValue::numberValue(rule.cost));
        item.add("encodingBits", JsonValue::numberValue(rule.encodingBits));
        item.add("destination", JsonValue::stringValue(rule.destinationVar));
        item.add("derived", JsonValue::booleanValue(true));
        rules.push(item);
    }
    root.add("rules", rules);

    JsonValue skipped = JsonValue::arrayValue();
    for (const DerivedRuleSet::Skipped &entry : derived.skipped) {
        JsonValue item = JsonValue::objectValue();
        item.add("constructor", JsonValue::stringValue(entry.constructor));
        item.add("mnemonic", JsonValue::stringValue(entry.mnemonic));
        item.add("reason", JsonValue::stringValue(entry.reason));
        skipped.push(item);
    }
    root.add("skipped", skipped);
    return root;
}

} // namespace sleighsel

namespace {

const char *failure(const std::string &message) {
    return sleigh::storeFailure(message);
}

template <typename Function>
const char *guarded(Function &&function) noexcept {
    try {
        return function();
    } catch (const std::exception &exception) {
        return sleigh::storeFailure(std::string("internal error: ") +
                                    exception.what());
    } catch (...) {
        return sleigh::storeFailure("internal error: unknown exception");
    }
}

bool parseTree(const std::string &text, sleighsel::NodePtr &out,
               std::string &error) {
    const sleighsel::ParseResult parsed = sleighsel::parseSexpr(text);
    if (!parsed.ok) {
        error = "tree: " + parsed.error;
        return false;
    }
    if (parsed.forms.size() != 1) {
        error = "tree must contain exactly one S-expression, found " +
                std::to_string(parsed.forms.size());
        return false;
    }
    out = parsed.forms.front();
    return true;
}

} // namespace

// The implementation above lives in namespace sleighsel; the helpers below use
// short aliases so the C entry points stay readable.
namespace {

using sleighsel::DerivedRuleSet;
using sleighsel::JsonValue;
using sleighsel::NodePtr;
using sleighsel::RuleSet;
using sleighsel::SelectionResult;

bool prepareRuleSet(const std::string &rulesText, RuleSet &ruleSet,
                    std::string &error) {
    if (!sleighsel::parseRuleSet(rulesText, ruleSet, error)) {
        return false;
    }
    return true;
}

bool deriveIntoRuleSet(const std::string &specSource, const std::string &file,
                       const char *includePaths, const char *defines,
                       RuleSet &ruleSet, std::string &error) {
    sleigh::Spec spec;
    if (!sleigh::loadSpec(specSource, file,
                          sleighsel::splitIncludePaths(includePaths
                                                           ? includePaths
                                                           : ""),
                          sleighsel::parseDefines(defines ? defines : ""),
                          spec, error)) {
        return false;
    }
    DerivedRuleSet derived;
    sleighsel::deriveRules(spec, derived);
    if (derived.rules.empty()) {
        error = "the SLEIGH specification produced no selection rules";
        return false;
    }
    ruleSet.rules = derived.rules;
    return true;
}

const char *runSelection(const std::string &specSource,
                         const std::string &file, const char *includePaths,
                         const char *defines, const std::string &treeText,
                         RuleSet &ruleSet) {
    if (treeText.empty()) {
        return failure("select: missing tree");
    }
    std::string error;
    if (ruleSet.rules.empty()) {
        if (specSource.empty()) {
            return failure("select: no rules and no SLEIGH specification");
        }
        if (!deriveIntoRuleSet(specSource, file, includePaths, defines,
                               ruleSet, error)) {
            return failure(error);
        }
    }

    NodePtr tree;
    if (!parseTree(treeText, tree, error)) {
        return failure(error);
    }
    SelectionResult result;
    if (!sleighsel::selectTree(tree, treeText, ruleSet, result, error)) {
        return failure(error);
    }
    return sleigh::storeResult(
        sleighsel::writeJson(sleighsel::selectionJson(result)));
}

} // namespace

extern "C" {

const char *llsynth_sleigh_select_version(void) { return "1.0.0"; }

const char *llsynth_sleigh_select(const char *spec_source,
                                  const char *filename,
                                  const char *include_paths,
                                  const char *defines, const char *tree,
                                  const char *rules) {
    return guarded([&]() -> const char * {
        RuleSet ruleSet;
        std::string error;
        if (!prepareRuleSet(rules ? rules : "", ruleSet, error)) {
            return failure(error);
        }
        return runSelection(spec_source ? spec_source : "",
                            filename ? filename : "", include_paths, defines,
                            tree ? tree : "", ruleSet);
    });
}

const char *llsynth_sleigh_select_file(const char *path,
                                       const char *include_paths,
                                       const char *defines, const char *tree,
                                       const char *rules) {
    return guarded([&]() -> const char * {
        RuleSet ruleSet;
        std::string error;
        if (!prepareRuleSet(rules ? rules : "", ruleSet, error)) {
            return failure(error);
        }
        std::string source;
        std::string file = path ? path : "";
        if (ruleSet.rules.empty()) {
            if (file.empty()) {
                return failure("select_file: missing path and no rules");
            }
            if (!sleigh::readInputFile(file, source, error)) {
                return failure(error);
            }
        }
        return runSelection(source, file, include_paths, defines,
                            tree ? tree : "", ruleSet);
    });
}

const char *llsynth_sleigh_derive_rules(const char *path,
                                        const char *include_paths,
                                        const char *defines) {
    return guarded([&]() -> const char * {
        const std::string file = path ? path : "";
        if (file.empty()) {
            return failure("derive_rules: missing path");
        }
        std::string source;
        std::string error;
        if (!sleigh::readInputFile(file, source, error)) {
            return failure(error);
        }
        sleigh::Spec spec;
        if (!sleigh::loadSpec(
                source, file,
                sleighsel::splitIncludePaths(include_paths ? include_paths
                                                           : ""),
                sleighsel::parseDefines(defines ? defines : ""), spec,
                error)) {
            return failure(error);
        }
        DerivedRuleSet derived;
        deriveRules(spec, derived);
        return sleigh::storeResult(writeJson(derivedRulesJson(derived)));
    });
}

const char *llsynth_sleigh_error(void) {
    return sleigh::lastError().c_str();
}

} // extern "C"
