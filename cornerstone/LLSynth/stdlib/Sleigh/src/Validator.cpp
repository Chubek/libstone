// Structural and semantic validation for the SLEIGH companion.
//
// The validator consumes the normalized `Spec` produced by the parser; it never
// re-reads source text and never duplicates parsing logic.  It performs the
// checks that can be decided reliably from the structural model:
//
//   * duplicate names and malformed bit ranges;
//   * attachment list sizes against the attached field widths;
//   * p-code control flow (locals, labels, <label> targets);
//   * table references (`build`/`crossbuild`, `with` subtable headers);
//   * unresolved pattern operands and suspicious constraints;
//   * duplicate assembly shapes.
//
// It deliberately does not prove pattern disjointness/completeness, encode or
// decode behaviour, or p-code semantics.  See docs/sleigh-validation.md.
#include "SleighApi.h"

#include "SleighInternal.hpp"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdio>
#include <exception>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sleigh {
namespace {

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

std::string trim(const std::string &text) {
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

bool isIdentifierStart(char character) {
    const unsigned char byte = static_cast<unsigned char>(character);
    return std::isalpha(byte) != 0 || character == '_' || character == '.';
}

bool isIdentifierPart(char character) {
    const unsigned char byte = static_cast<unsigned char>(character);
    return std::isalnum(byte) != 0 || character == '_' || character == '.';
}

bool isIdentifier(const std::string &text) {
    if (text.empty() || !isIdentifierStart(text[0])) {
        return false;
    }
    for (char character : text) {
        if (!isIdentifierPart(character)) {
            return false;
        }
    }
    return true;
}

// SLEIGH integer literals in declarations are decimal, 0xHEX, or 0bBINARY.
// Attachment values may additionally carry a leading sign.
bool parseIntegerValue(const std::string &text, long long &value) {
    std::string body = trim(text);
    if (body.empty()) {
        return false;
    }
    bool negative = false;
    std::size_t index = 0;
    if (body[index] == '+' || body[index] == '-') {
        negative = body[index] == '-';
        ++index;
    }
    if (index >= body.size()) {
        return false;
    }
    int base = 10;
    if (body[index] == '0' && index + 1 < body.size() &&
        (body[index + 1] == 'x' || body[index + 1] == 'X')) {
        base = 16;
        index += 2;
    } else if (body[index] == '0' && index + 1 < body.size() &&
               (body[index + 1] == 'b' || body[index + 1] == 'B')) {
        base = 2;
        index += 2;
    }
    const std::size_t digitsBegin = index;
    unsigned long long result = 0;
    for (; index < body.size(); ++index) {
        const char character = body[index];
        int digit = -1;
        if (character >= '0' && character <= '9') {
            digit = character - '0';
        } else if (base == 16 && character >= 'a' && character <= 'f') {
            digit = character - 'a' + 10;
        } else if (base == 16 && character >= 'A' && character <= 'F') {
            digit = character - 'A' + 10;
        } else {
            return false;
        }
        if (digit < 0 || digit >= base) {
            return false;
        }
        result = result * static_cast<unsigned long long>(base) +
                 static_cast<unsigned long long>(digit);
    }
    if (index == digitsBegin) {
        return false;
    }
    if (result > static_cast<unsigned long long>(LLONG_MAX)) {
        // Still a syntactically valid integer; saturate rather than reject.
        value = negative ? LLONG_MIN : LLONG_MAX;
        return true;
    }
    const long long signedValue = static_cast<long long>(result);
    value = negative ? -signedValue : signedValue;
    return true;
}

void addDiagnostic(std::vector<Diagnostic> &out, const std::string &severity,
                   const std::string &code, const std::string &message,
                   const Location &location) {
    Diagnostic diagnostic;
    diagnostic.severity = severity;
    diagnostic.code = code;
    diagnostic.message = message;
    diagnostic.location = location;
    out.push_back(std::move(diagnostic));
}

Location fileLocation(const std::string &file) {
    Location location;
    location.file = file;
    return location;
}

std::string quoted(const std::string &text) {
    return "'" + text + "'";
}

// ---------------------------------------------------------------------------
// Pattern name collection
// ---------------------------------------------------------------------------

struct PatternUse {
    bool constraint = false;
    std::string name;
};

void collectPatternUses(const PatternPtr &pattern,
                        std::vector<PatternUse> &uses) {
    if (!pattern) {
        return;
    }
    if (pattern->kind == PatternKind::Operand) {
        if (!pattern->name.empty()) {
            uses.push_back({false, pattern->name});
        }
    } else if (pattern->kind == PatternKind::Constraint) {
        if (!pattern->name.empty()) {
            uses.push_back({true, pattern->name});
        }
    }
    for (const PatternPtr &part : pattern->parts) {
        collectPatternUses(part, uses);
    }
}

void addIdentifiers(const std::string &text, std::set<std::string> &out) {
    std::size_t index = 0;
    while (index < text.size()) {
        if (!isIdentifierStart(text[index])) {
            ++index;
            continue;
        }
        const std::size_t begin = index;
        ++index;
        while (index < text.size() && isIdentifierPart(text[index])) {
            ++index;
        }
        out.insert(text.substr(begin, index - begin));
    }
}

// ---------------------------------------------------------------------------
// P-code control flow
// ---------------------------------------------------------------------------

void gatherLabels(const std::vector<StmtPtr> &statements,
                  std::map<std::string, int> &counts,
                  std::vector<std::string> &duplicates) {
    for (const StmtPtr &statement : statements) {
        if (!statement) {
            continue;
        }
        if (statement->kind == StmtKind::Label && !statement->name.empty()) {
            const int count = ++counts[statement->name];
            if (count == 2) {
                duplicates.push_back(statement->name);
            }
        }
        gatherLabels(statement->body, counts, duplicates);
    }
}

void checkLocalRedeclaration(const std::vector<StmtPtr> &statements,
                             const std::string &owner,
                             const Location &location,
                             std::vector<Diagnostic> &diagnostics) {
    std::set<std::string> declared;
    for (const StmtPtr &statement : statements) {
        if (!statement) {
            continue;
        }
        if (statement->kind == StmtKind::LocalDecl &&
            !statement->name.empty()) {
            if (!declared.insert(statement->name).second) {
                addDiagnostic(diagnostics, "error", "SLEIGH030",
                              "local " + quoted(statement->name) +
                                  " is redeclared in the same p-code block of " +
                                  owner,
                              location);
            }
        }
        if (!statement->body.empty()) {
            checkLocalRedeclaration(statement->body, owner, location,
                                    diagnostics);
        }
    }
}

void checkJumpTargets(const std::vector<StmtPtr> &statements,
                      const std::set<std::string> &labels,
                      const std::string &owner, const char *section,
                      const Location &location,
                      std::vector<Diagnostic> &diagnostics) {
    for (const StmtPtr &statement : statements) {
        if (!statement) {
            continue;
        }
        if ((statement->kind == StmtKind::Goto ||
             statement->kind == StmtKind::Call) &&
            statement->target &&
            statement->target->kind == ExprKind::Label) {
            const std::string &name = statement->target->text;
            if (!name.empty() && labels.find(name) == labels.end()) {
                const char *what =
                    statement->kind == StmtKind::Goto ? "goto" : "call";
                addDiagnostic(
                    diagnostics, "error", "SLEIGH031",
                    std::string(what) + " target <" + name +
                        "> is not defined in the " + section + " block of " +
                        owner,
                    location);
            }
        }
        if (!statement->body.empty()) {
            checkJumpTargets(statement->body, labels, owner, section, location,
                             diagnostics);
        }
    }
}

void checkPcodeBody(const std::vector<StmtPtr> &statements,
                    const std::string &owner, const char *section,
                    const Location &location,
                    std::vector<Diagnostic> &diagnostics) {
    std::map<std::string, int> counts;
    std::vector<std::string> duplicates;
    gatherLabels(statements, counts, duplicates);
    for (const std::string &name : duplicates) {
        addDiagnostic(diagnostics, "error", "SLEIGH030",
                      "label <" + name + "> is defined more than once in the " +
                          std::string(section) + " block of " + owner,
                      location);
    }

    std::set<std::string> labels;
    for (const auto &entry : counts) {
        labels.insert(entry.first);
    }

    checkLocalRedeclaration(statements, owner, location, diagnostics);
    checkJumpTargets(statements, labels, owner, section, location,
                     diagnostics);
}

// ---------------------------------------------------------------------------
// Table references
// ---------------------------------------------------------------------------

// A `with TABLE : ...` header declares TABLE as a subtable symbol even when no
// nested constructor names it explicitly.  The parser preserves the flattened
// header, so recover the identifier before the first ':'.
std::string tableFromWithHeader(const std::string &header) {
    const std::string text = trim(header);
    if (text.empty()) {
        return std::string();
    }
    const std::size_t colon = text.find(':');
    const std::string head =
        colon == std::string::npos ? text : text.substr(0, colon);
    std::size_t index = 0;
    while (index < head.size() && !isIdentifierStart(head[index])) {
        ++index;
    }
    if (index >= head.size()) {
        return std::string();
    }
    const std::size_t begin = index;
    while (index < head.size() && isIdentifierPart(head[index])) {
        ++index;
    }
    return head.substr(begin, index - begin);
}

void gatherLabelNames(const std::vector<StmtPtr> &statements,
                      std::set<std::string> &names) {
    for (const StmtPtr &statement : statements) {
        if (!statement) {
            continue;
        }
        if (statement->kind == StmtKind::Label && !statement->name.empty()) {
            names.insert(statement->name);
        }
        gatherLabelNames(statement->body, names);
    }
}

// `build TABLE` resolves a subtable symbol.  `crossbuild varnode, NAME`
// resolves a p-code section symbol (declared with `<<NAME>>`), which the
// structural model records as an ordinary label, so those target the union of
// tables and known section labels.  Resolution is intentionally permissive
// between the two sets.
void checkBuildTargets(const std::vector<StmtPtr> &statements,
                       const std::set<std::string> &tables,
                       const std::set<std::string> &sections,
                       const std::string &owner, const Location &location,
                       std::vector<Diagnostic> &diagnostics) {
    for (const StmtPtr &statement : statements) {
        if (!statement) {
            continue;
        }
        if (statement->kind == StmtKind::Build && !statement->name.empty() &&
            tables.find(statement->name) == tables.end()) {
            addDiagnostic(diagnostics, "error", "SLEIGH040",
                          "build references table " + quoted(statement->name) +
                              " which has no constructor definition (" + owner +
                              ")",
                          location);
        } else if (statement->kind == StmtKind::CrossBuild &&
                   !statement->name.empty() &&
                   tables.find(statement->name) == tables.end() &&
                   sections.find(statement->name) == sections.end()) {
            addDiagnostic(diagnostics, "error", "SLEIGH040",
                          "crossbuild references " + quoted(statement->name) +
                              " which is neither a table nor a p-code "
                              "section (" +
                              owner + ")",
                          location);
        }
        if (!statement->body.empty()) {
            checkBuildTargets(statement->body, tables, sections, owner,
                              location, diagnostics);
        }
    }
}

// ---------------------------------------------------------------------------
// Assembly shape warnings
// ---------------------------------------------------------------------------

std::string operandShape(const std::string &operand) {
    const std::string text = trim(operand);
    if (isIdentifier(text)) {
        return "&";
    }
    return text;
}

// Constructors are grouped by a stable assembly-shape key: the subtable, the
// mnemonic, and the operand shape.  The with-block scope is deliberately not
// part of the key so that the same spelling is reported once per table rather
// than once per repeated subtable constructor.  Real Ghidra banks contain many
// such forms because the assembler resolves them by trying constraints, so the
// key is only used to produce an advisory aggregate warning.
std::string constructorShapeKey(const ConstructorDef &constructor) {
    std::string shape;
    for (std::size_t index = 0; index < constructor.operands.size(); ++index) {
        if (index != 0) {
            shape.push_back('\x1f');
        }
        shape += operandShape(constructor.operands[index]);
    }
    std::string key = constructor.table;
    key.push_back('\x1e');
    key += constructor.mnemonic;
    key.push_back('\x1e');
    key += shape;
    return key;
}

std::string locationText(const Location &location) {
    std::string text = location.file;
    if (location.line > 0) {
        if (!text.empty()) {
            text.push_back(':');
        }
        text += std::to_string(location.line);
        if (location.column > 0) {
            text.push_back(':');
            text += std::to_string(location.column);
        }
    }
    return text.empty() ? std::string("unknown location") : text;
}

// ---------------------------------------------------------------------------
// JSON output
// ---------------------------------------------------------------------------

void writeJsonString(std::string &out, const std::string &value) {
    out.push_back('"');
    for (unsigned char byte : value) {
        switch (byte) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (byte < 0x20) {
                char buffer[8];
                std::snprintf(buffer, sizeof(buffer), "\\u%04x", byte);
                out += buffer;
            } else {
                out.push_back(static_cast<char>(byte));
            }
            break;
        }
    }
    out.push_back('"');
}

void writeIndent(std::string &out, int depth) {
    out.append(static_cast<std::size_t>(depth) * 2, ' ');
}

void writeLocationJson(std::string &out, const Location &location, int depth) {
    out += "{\n";
    writeIndent(out, depth + 1);
    out += "\"file\": ";
    writeJsonString(out, location.file);
    out += ",\n";
    writeIndent(out, depth + 1);
    out += "\"line\": ";
    out += std::to_string(location.line);
    out += ",\n";
    writeIndent(out, depth + 1);
    out += "\"column\": ";
    out += std::to_string(location.column);
    out += "\n";
    writeIndent(out, depth);
    out += "}";
}

} // namespace

bool validateSpec(const Spec &spec, std::vector<Diagnostic> &diagnostics) {
    diagnostics.clear();
    const Location root = fileLocation(spec.file);

    // -- Architecture-level completeness warnings --------------------------
    if (spec.endian == Endian::Unspecified) {
        addDiagnostic(diagnostics, "warning", "SLEIGH060",
                      "specification does not declare 'define endian'", root);
    }
    if (spec.alignment < 0) {
        addDiagnostic(diagnostics, "warning", "SLEIGH061",
                      "specification does not declare 'define alignment'",
                      root);
    }
    bool haveDefaultSpace = false;
    for (const SpaceDef &space : spec.spaces) {
        if (space.isDefault) {
            haveDefaultSpace = true;
        }
    }
    if (!haveDefaultSpace) {
        addDiagnostic(diagnostics, "warning", "SLEIGH062",
                      spec.spaces.empty()
                          ? "specification declares no address space"
                          : "no address space is marked 'default'",
                      root);
    }

    // -- Duplicate declarations --------------------------------------------
    {
        std::map<std::string, Location> seen;
        for (const SpaceDef &space : spec.spaces) {
            if (!seen.insert({space.name, space.location}).second) {
                addDiagnostic(diagnostics, "error", "SLEIGH001",
                              "duplicate space name " + quoted(space.name),
                              space.location);
            }
        }
    }
    {
        std::map<std::string, Location> seen;
        for (const TokenDef &token : spec.tokens) {
            if (!seen.insert({token.name, token.location}).second) {
                addDiagnostic(diagnostics, "error", "SLEIGH001",
                              "duplicate token name " + quoted(token.name),
                              token.location);
            }
        }
    }
    {
        // Ghidra context declarations with the same name extend the existing
        // context register (riscv.reg.sinc + an architecture .slaspec commonly
        // reopen CONTEXT).  Only redefining a field is an error.
        std::map<std::string, std::set<std::string>> contextFields;
        for (const ContextDef &context : spec.contexts) {
            std::map<std::string, int> withinDeclaration;
            for (const FieldDef &field : context.fields) {
                const int count = ++withinDeclaration[field.name];
                if (count == 2) {
                    addDiagnostic(diagnostics, "error", "SLEIGH001",
                                  "duplicate field name " + quoted(field.name) +
                                      " in context " + quoted(context.name),
                                  field.location);
                }
                if (count > 1) {
                    continue;
                }
                std::set<std::string> &known = contextFields[context.name];
                if (known.insert(field.name).second) {
                    continue;
                }
                addDiagnostic(diagnostics, "error", "SLEIGH001",
                              "context field " + quoted(field.name) +
                                  " is declared more than once in context " +
                                  quoted(context.name),
                              field.location);
            }
        }
    }
    {
        std::map<std::string, Location> seen;
        for (const PcodeOpDef &op : spec.pcodeops) {
            for (const std::string &name : op.names) {
                if (!seen.insert({name, op.location}).second) {
                    addDiagnostic(diagnostics, "error", "SLEIGH001",
                                  "duplicate pcodeop name " + quoted(name),
                                  op.location);
                }
            }
        }
    }
    for (const TokenDef &token : spec.tokens) {
        std::map<std::string, int> counts;
        for (const FieldDef &field : token.fields) {
            if (++counts[field.name] == 2) {
                addDiagnostic(diagnostics, "error", "SLEIGH001",
                              "duplicate field name " + quoted(field.name) +
                                  " in token " + quoted(token.name),
                              field.location);
            }
        }
    }

    // -- Bit ranges ---------------------------------------------------------
    for (const TokenDef &token : spec.tokens) {
        if (token.size <= 0) {
            addDiagnostic(diagnostics, "error", "SLEIGH010",
                          "token " + quoted(token.name) +
                              " has a non-positive bit width",
                          token.location);
        } else if (spec.alignment >= 1 && token.size % 8 != 0) {
            addDiagnostic(diagnostics, "warning", "SLEIGH011",
                          "token " + quoted(token.name) + " is " +
                              std::to_string(token.size) +
                              " bits wide but the architecture is byte-aligned "
                              "(alignment " +
                              std::to_string(spec.alignment) + ")",
                          token.location);
        }
        for (const FieldDef &field : token.fields) {
            std::string problem;
            if (field.low < 0) {
                problem = "has a negative low bit";
            } else if (field.high < field.low) {
                problem = "has high bit below its low bit";
            } else if (token.size > 0 && field.high >= token.size) {
                problem = "extends past the " + std::to_string(token.size) +
                          "-bit token width";
            }
            if (!problem.empty()) {
                addDiagnostic(diagnostics, "error", "SLEIGH010",
                              "field " + quoted(field.name) + " of token " +
                                  quoted(token.name) + " " + problem,
                              field.location);
            }
        }
    }
    for (const ContextDef &context : spec.contexts) {
        for (const FieldDef &field : context.fields) {
            std::string problem;
            if (field.low < 0) {
                problem = "has a negative low bit";
            } else if (field.high < field.low) {
                problem = "has high bit below its low bit";
            }
            if (!problem.empty()) {
                addDiagnostic(diagnostics, "error", "SLEIGH010",
                              "context field " + quoted(field.name) + " of " +
                                  quoted(context.name) + " " + problem,
                              field.location);
            }
        }
    }

    // -- Endianness ---------------------------------------------------------
    if (spec.endian != Endian::Unspecified) {
        const auto checkEndianAttribute =
            [&](const std::map<std::string, std::string> &attributes,
                const std::string &what, const Location &location) {
                auto entry = attributes.find("endian");
                if (entry == attributes.end()) {
                    return;
                }
                std::string value = entry->second;
                std::transform(value.begin(), value.end(), value.begin(),
                               [](unsigned char character) {
                                   return static_cast<char>(
                                       std::tolower(character));
                               });
                Endian declared = Endian::Unspecified;
                if (value == "big") {
                    declared = Endian::Big;
                } else if (value == "little") {
                    declared = Endian::Little;
                } else {
                    return;
                }
                if (declared != spec.endian) {
                    addDiagnostic(diagnostics, "error", "SLEIGH070",
                                  what + " declares " + value +
                                      " endianness but 'define endian' declares " +
                                      endianName(spec.endian),
                                  location);
                }
            };
        for (const SpaceDef &space : spec.spaces) {
            checkEndianAttribute(space.attributes,
                                 "space " + quoted(space.name), space.location);
        }
        for (const TokenDef &token : spec.tokens) {
            // An explicit `define token ... endian=...` intentionally
            // overrides the architecture endianness and is not a conflict.
            if (token.hasExplicitEndian) {
                continue;
            }
            checkEndianAttribute(token.attributes,
                                 "token " + quoted(token.name), token.location);
        }
    }

    // -- Register / varnode groups -----------------------------------------
    {
        struct RegisterLocation {
            std::string space;
            long long offset = 0;
            long long size = 0;
            Location location;
        };
        std::map<std::string, RegisterLocation> firstLocation;
        for (const VarnodeDef &group : spec.varnodes) {
            if (group.offset < 0 || group.size < 0) {
                addDiagnostic(diagnostics, "error", "SLEIGH071",
                              "register group in space " + quoted(group.space) +
                                  " has a negative offset or size",
                              group.location);
            }
            std::set<std::string> withinGroup;
            for (std::size_t nameIndex = 0; nameIndex < group.names.size();
                 ++nameIndex) {
                const std::string &name = group.names[nameIndex];
                if (name.empty() || name == "_") {
                    continue;
                }
                if (!withinGroup.insert(name).second) {
                    addDiagnostic(diagnostics, "error", "SLEIGH001",
                                  "register " + quoted(name) +
                                      " is listed twice in one define group",
                                  group.location);
                    continue;
                }
                long long offset = group.offset;
                if (group.size > 0 &&
                    static_cast<long long>(nameIndex) <=
                        (LLONG_MAX - group.offset) / group.size) {
                    offset = group.offset +
                             static_cast<long long>(nameIndex) * group.size;
                }
                auto existing = firstLocation.find(name);
                if (existing == firstLocation.end()) {
                    RegisterLocation location;
                    location.space = group.space;
                    location.offset = offset;
                    location.size = group.size;
                    location.location = group.location;
                    firstLocation.insert({name, location});
                    continue;
                }
                if (existing->second.space == group.space &&
                    existing->second.offset == offset &&
                    existing->second.size == group.size) {
                    addDiagnostic(diagnostics, "warning", "SLEIGH002",
                                  "register " + quoted(name) +
                                      " is also declared at the same range in "
                                      "another define group (alias)",
                                  group.location);
                } else {
                    addDiagnostic(
                        diagnostics, "error", "SLEIGH072",
                        "register " + quoted(name) +
                            " is declared at conflicting ranges in space " +
                            quoted(existing->second.space) + " and " +
                            quoted(group.space),
                        group.location);
                }
            }
        }
    }

    // -- Attachments --------------------------------------------------------
    std::map<std::string, long long> fieldWidths;
    for (const TokenDef &token : spec.tokens) {
        for (const FieldDef &field : token.fields) {
            if (field.low >= 0 && field.high >= field.low) {
                fieldWidths.insert(
                    {field.name, field.high - field.low + 1});
            }
        }
    }
    for (const ContextDef &context : spec.contexts) {
        for (const FieldDef &field : context.fields) {
            if (field.low >= 0 && field.high >= field.low) {
                fieldWidths.insert(
                    {field.name, field.high - field.low + 1});
            }
        }
    }
    for (const AttachDef &attachment : spec.attachments) {
        long long width = -1;
        std::string attachedField;
        for (const std::string &name : attachment.names) {
            if (name.empty() || name == "_") {
                continue;
            }
            auto entry = fieldWidths.find(name);
            if (entry == fieldWidths.end()) {
                continue;
            }
            width = entry->second;
            attachedField = name;
            break;
        }
        if (width > 0 && width < 20) {
            const long long expected = 1LL << width;
            if (static_cast<long long>(attachment.values.size()) != expected) {
                addDiagnostic(
                    diagnostics, "error", "SLEIGH020",
                    "attach " + attachment.kind + " list for " +
                        quoted(attachedField) + " has " +
                        std::to_string(attachment.values.size()) +
                        " values but the attached " + std::to_string(width) +
                        "-bit field requires " + std::to_string(expected),
                    attachment.location);
            }
        }
        if (attachment.kind == "values") {
            for (std::size_t index = 0; index < attachment.values.size();
                 ++index) {
                const std::string &value = attachment.values[index];
                if (value == "_") {
                    continue;
                }
                const bool isString =
                    index < attachment.valueIsString.size() &&
                    attachment.valueIsString[index];
                long long parsed = 0;
                if (isString || !parseIntegerValue(value, parsed)) {
                    addDiagnostic(diagnostics, "warning", "SLEIGH021",
                                  "attach values entry " + quoted(value) +
                                      " is not an integer (use '_' for a "
                                      "wildcard)",
                                  attachment.location);
                }
            }
        }
    }

    // -- Tables -------------------------------------------------------------
    std::set<std::string> tables;
    // Ghidra's root table is named "instruction"; `build instruction` is used
    // by a few real architectures (Atmel AVR) to recurse into it.
    tables.insert("instruction");
    for (const TableDef &table : spec.tables) {
        if (!table.name.empty()) {
            tables.insert(table.name);
        }
    }
    for (const WithBlock &block : spec.withBlocks) {
        const std::string name = tableFromWithHeader(block.header);
        if (name.empty()) {
            continue;
        }
        tables.insert(name);
        if (block.constructors.empty()) {
            addDiagnostic(diagnostics, "error", "SLEIGH041",
                          "with block declares table " + quoted(name) +
                              " but defines no constructors for it",
                          block.location);
        }
    }
    for (const ConstructorDef &constructor : spec.constructors) {
        if (!constructor.table.empty() &&
            tables.find(constructor.table) == tables.end()) {
            addDiagnostic(diagnostics, "error", "SLEIGH041",
                          "constructor " + quoted(constructor.display) +
                              " references table " + quoted(constructor.table) +
                              " which is never defined",
                          constructor.location);
        }
    }
    std::set<std::string> sections;
    for (const ConstructorDef &constructor : spec.constructors) {
        gatherLabelNames(constructor.semantics, sections);
        gatherLabelNames(constructor.disassembly, sections);
    }
    for (const MacroDef &macro : spec.macros) {
        gatherLabelNames(macro.statements, sections);
    }

    for (const ConstructorDef &constructor : spec.constructors) {
        checkBuildTargets(constructor.semantics, tables, sections,
                          "constructor " + quoted(constructor.display),
                          constructor.location, diagnostics);
        checkBuildTargets(constructor.disassembly, tables, sections,
                          "constructor " + quoted(constructor.display),
                          constructor.location, diagnostics);
    }
    for (const MacroDef &macro : spec.macros) {
        checkBuildTargets(macro.statements, tables, sections,
                          "macro " + quoted(macro.name), macro.location,
                          diagnostics);
    }

    // -- P-code bodies ------------------------------------------------------
    for (const MacroDef &macro : spec.macros) {
        checkPcodeBody(macro.statements, "macro " + quoted(macro.name),
                       "p-code", macro.location, diagnostics);
    }
    for (const ConstructorDef &constructor : spec.constructors) {
        const std::string owner =
            "constructor " + quoted(constructor.display);
        checkPcodeBody(constructor.semantics, owner, "p-code",
                       constructor.location, diagnostics);
        checkPcodeBody(constructor.disassembly, owner, "disassembly",
                       constructor.location, diagnostics);
    }

    // -- Pattern operands ---------------------------------------------------
    std::set<std::string> fields;
    for (const TokenDef &token : spec.tokens) {
        for (const FieldDef &field : token.fields) {
            fields.insert(field.name);
        }
    }
    for (const ContextDef &context : spec.contexts) {
        for (const FieldDef &field : context.fields) {
            fields.insert(field.name);
        }
    }

    std::set<std::string> withOperands;
    for (const WithBlock &block : spec.withBlocks) {
        std::vector<PatternUse> uses;
        collectPatternUses(block.pattern, uses);
        for (const PatternUse &use : uses) {
            if (isIdentifier(use.name)) {
                withOperands.insert(use.name);
            }
        }
    }

    const std::set<std::string> builtins = {
        "inst_start", "inst_next", "inst_next2", "epsilon", "const",
        "register", "ram", "instruction"};

    std::set<std::string> known = fields;
    for (const VarnodeDef &group : spec.varnodes) {
        for (const std::string &name : group.names) {
            if (!name.empty() && name != "_") {
                known.insert(name);
            }
        }
    }
    for (const SpaceDef &space : spec.spaces) {
        if (!space.name.empty()) {
            known.insert(space.name);
        }
    }
    known.insert(withOperands.begin(), withOperands.end());
    known.insert(tables.begin(), tables.end());
    known.insert(builtins.begin(), builtins.end());
    for (const AttachDef &attachment : spec.attachments) {
        known.insert(attachment.names.begin(), attachment.names.end());
    }

    for (const ConstructorDef &constructor : spec.constructors) {
        std::set<std::string> operands = withOperands;
        for (const std::string &spelling : constructor.operands) {
            addIdentifiers(spelling, operands);
        }
        std::set<std::string> localKnown = known;
        localKnown.insert(operands.begin(), operands.end());

        std::vector<PatternUse> uses;
        collectPatternUses(constructor.pattern, uses);
        std::set<std::string> reportedOperands;
        std::set<std::string> reportedConstraints;
        for (const PatternUse &use : uses) {
            if (use.name.empty() || use.name == "_") {
                continue;
            }
            if (use.constraint) {
                if (fields.find(use.name) != fields.end() ||
                    operands.find(use.name) != operands.end()) {
                    continue;
                }
                if (reportedConstraints.insert(use.name).second) {
                    addDiagnostic(
                        diagnostics, "warning", "SLEIGH051",
                        "pattern constraint on " + quoted(use.name) +
                            " is not a token or context field or a bound "
                            "operand",
                        constructor.location);
                }
                continue;
            }
            if (localKnown.find(use.name) != localKnown.end()) {
                continue;
            }
            if (reportedOperands.insert(use.name).second) {
                addDiagnostic(diagnostics, "warning", "SLEIGH050",
                              "pattern operand " + quoted(use.name) +
                                  " does not resolve to a field, attachment, "
                                  "table, or bound operand in constructor " +
                                  quoted(constructor.display),
                              constructor.location);
            }
        }
    }

    // -- Duplicate assembly shapes -----------------------------------------
    {
        struct ShapeGroup {
            std::size_t count = 0;
            const ConstructorDef *first = nullptr;
        };
        std::map<std::string, ShapeGroup> groups;
        std::vector<std::string> order;
        for (const ConstructorDef &constructor : spec.constructors) {
            if (constructor.mnemonic.empty() &&
                constructor.operands.empty()) {
                continue;
            }
            const std::string key = constructorShapeKey(constructor);
            auto entry = groups.find(key);
            if (entry == groups.end()) {
                ShapeGroup group;
                group.count = 1;
                group.first = &constructor;
                groups.insert({key, group});
                order.push_back(key);
            } else {
                ++entry->second.count;
            }
        }
        for (const std::string &key : order) {
            const ShapeGroup &group = groups[key];
            if (group.count < 2 || !group.first) {
                continue;
            }
            addDiagnostic(
                diagnostics, "warning", "SLEIGH052",
                std::to_string(group.count) +
                    " constructors share assembly shape " +
                    quoted(group.first->display) + " (first: " +
                    locationText(group.first->location) + ")",
                group.first->location);
        }
    }

    // -- Informational summary ---------------------------------------------
    {
        std::size_t unimplemented = 0;
        for (const ConstructorDef &constructor : spec.constructors) {
            if (constructor.unimpl) {
                ++unimplemented;
            }
        }
        if (unimplemented > 0) {
            addDiagnostic(diagnostics, "info", "SLEIGH090",
                          std::to_string(unimplemented) +
                              " constructor(s) are declared 'unimpl' and have "
                              "no p-code semantics",
                          root);
        }
    }

    // -- Normalize and order ------------------------------------------------
    for (Diagnostic &diagnostic : diagnostics) {
        if (diagnostic.location.file.empty()) {
            diagnostic.location.file = spec.file;
        }
    }
    std::stable_sort(diagnostics.begin(), diagnostics.end(),
                     [](const Diagnostic &left, const Diagnostic &right) {
                         if (left.location.file != right.location.file) {
                             return left.location.file < right.location.file;
                         }
                         if (left.location.line != right.location.line) {
                             return left.location.line < right.location.line;
                         }
                         if (left.location.column != right.location.column) {
                             return left.location.column < right.location.column;
                         }
                         if (left.code != right.code) {
                             return left.code < right.code;
                         }
                         return left.message < right.message;
                     });

    std::size_t errors = 0;
    for (const Diagnostic &diagnostic : diagnostics) {
        if (diagnostic.severity == "error") {
            ++errors;
        }
    }
    return errors == 0;
}

std::string validationToJson(const Spec &spec,
                             const std::vector<Diagnostic> &diagnostics) {
    std::size_t errors = 0;
    std::size_t warnings = 0;
    std::size_t infos = 0;
    for (const Diagnostic &diagnostic : diagnostics) {
        if (diagnostic.severity == "error") {
            ++errors;
        } else if (diagnostic.severity == "warning") {
            ++warnings;
        } else {
            ++infos;
        }
    }

    std::string out;
    out.reserve(1024 + diagnostics.size() * 256);
    out += "{\n";
    out += "  \"format\": \"llsynth-sleigh-validation\",\n";
    out += "  \"version\": 1,\n";
    out += "  \"file\": ";
    writeJsonString(out, spec.file);
    out += ",\n";
    out += "  \"valid\": ";
    out += errors == 0 ? "true" : "false";
    out += ",\n";
    out += "  \"counts\": {\n";
    out += "    \"error\": " + std::to_string(errors) + ",\n";
    out += "    \"warning\": " + std::to_string(warnings) + ",\n";
    out += "    \"info\": " + std::to_string(infos) + "\n";
    out += "  },\n";
    out += "  \"diagnostics\": [";
    if (!diagnostics.empty()) {
        out += "\n";
        for (std::size_t index = 0; index < diagnostics.size(); ++index) {
            const Diagnostic &diagnostic = diagnostics[index];
            out += "    {\n";
            out += "      \"severity\": ";
            writeJsonString(out, diagnostic.severity);
            out += ",\n";
            out += "      \"code\": ";
            writeJsonString(out, diagnostic.code);
            out += ",\n";
            out += "      \"message\": ";
            writeJsonString(out, diagnostic.message);
            out += ",\n";
            out += "      \"location\": ";
            writeLocationJson(out, diagnostic.location, 3);
            out += "\n";
            out += "    }";
            if (index + 1 < diagnostics.size()) {
                out += ",";
            }
            out += "\n";
        }
        out += "  ";
    }
    out += "]\n";
    out += "}\n";
    return out;
}

namespace {

// ---------------------------------------------------------------------------
// C ABI plumbing
//
// The include-path and define string grammars are part of the public contract
// documented in SleighApi.h; they are duplicated here because the shared
// helpers in Api.cpp are private to that translation unit.
// ---------------------------------------------------------------------------

bool containsNul(const std::string &text) {
    return text.find('\0') != std::string::npos;
}

std::string withFile(const std::string &file, const std::string &message) {
    return file.empty() ? message : file + ": " + message;
}

std::vector<std::string> splitIncludePaths(const std::string &text) {
    std::vector<std::string> paths;
    std::string current;
    const auto flush = [&]() {
        std::string entry = trim(current);
        current.clear();
        if (!entry.empty()) {
            paths.push_back(entry);
        }
    };
    for (char character : text) {
        if (character == ':' || character == '\n') {
            flush();
        } else {
            current.push_back(character);
        }
    }
    flush();
    return paths;
}

std::string withoutQuotes(const std::string &text) {
    std::string body = trim(text);
    if (body.size() >= 2) {
        const char first = body.front();
        if ((first == '"' || first == '\'') && body.back() == first) {
            return body.substr(1, body.size() - 2);
        }
    }
    return body;
}

std::map<std::string, std::string> parseDefines(const std::string &text) {
    std::map<std::string, std::string> defines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        const std::string line = trim(
            text.substr(start, end == std::string::npos ? std::string::npos
                                                        : end - start));
        if (!line.empty() && line[0] != '#') {
            const std::size_t equals = line.find('=');
            if (equals == std::string::npos) {
                defines[line] = "";
            } else {
                const std::string name = trim(line.substr(0, equals));
                const std::string value =
                    withoutQuotes(line.substr(equals + 1));
                if (!name.empty()) {
                    defines[name] = value;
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

template <typename Function>
const char *guardedValidation(Function &&function) noexcept {
    try {
        return function();
    } catch (const std::exception &exception) {
        return storeFailure(std::string("internal error: ") + exception.what());
    } catch (...) {
        return storeFailure("internal error: unknown exception");
    }
}

} // namespace

} // namespace sleigh

extern "C" {

const char *llsynth_sleigh_validate(const char *source, const char *filename,
                                    const char *include_paths,
                                    const char *defines) {
    return sleigh::guardedValidation([&]() -> const char * {
        const std::string text = source ? source : "";
        const std::string file = filename ? filename : "";
        if (sleigh::containsNul(text)) {
            return sleigh::storeFailure(
                sleigh::withFile(file, "source contains a NUL byte"));
        }
        const std::vector<std::string> paths =
            sleigh::splitIncludePaths(include_paths ? include_paths : "");
        const std::map<std::string, std::string> macros =
            sleigh::parseDefines(defines ? defines : "");
        sleigh::Spec spec;
        std::string error;
        if (!sleigh::loadSpec(text, file, paths, macros, spec, error)) {
            return sleigh::storeFailure(
                error.empty() ? sleigh::withFile(file, "validation failed")
                              : error);
        }
        std::vector<sleigh::Diagnostic> diagnostics;
        sleigh::validateSpec(spec, diagnostics);
        return sleigh::storeResult(
            sleigh::validationToJson(spec, diagnostics));
    });
}

const char *llsynth_sleigh_validate_file(const char *path,
                                         const char *include_paths,
                                         const char *defines) {
    return sleigh::guardedValidation([&]() -> const char * {
        const std::string file = path ? path : "";
        if (file.empty()) {
            return sleigh::storeFailure("validate_file: missing path");
        }
        std::string text;
        std::string error;
        if (!sleigh::readInputFile(file, text, error)) {
            return sleigh::storeFailure(error);
        }
        const std::vector<std::string> paths =
            sleigh::splitIncludePaths(include_paths ? include_paths : "");
        const std::map<std::string, std::string> macros =
            sleigh::parseDefines(defines ? defines : "");
        sleigh::Spec spec;
        if (!sleigh::loadSpec(text, file, paths, macros, spec, error)) {
            return sleigh::storeFailure(
                error.empty() ? sleigh::withFile(file, "validation failed")
                              : error);
        }
        std::vector<sleigh::Diagnostic> diagnostics;
        sleigh::validateSpec(spec, diagnostics);
        return sleigh::storeResult(
            sleigh::validationToJson(spec, diagnostics));
    });
}

} // extern "C"
