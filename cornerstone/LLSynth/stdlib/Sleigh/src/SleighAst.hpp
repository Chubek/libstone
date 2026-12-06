// Normalized SLEIGH architecture model shared by the parser and serializers.
//
// The shapes follow DomSLEIGH's lossless top-level model, extended with a
// structured pattern and p-code AST.  All syntax that is not yet modelled is
// preserved in Spec::rawDefinitions so round-tripping never loses text.
#ifndef LLSYNTH_SLEIGH_AST_HPP
#define LLSYNTH_SLEIGH_AST_HPP

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace sleigh {

struct Location {
    std::string file;
    int line = 0;
    int column = 0;
};

enum class Endian { Unspecified, Big, Little };

inline const char *endianName(Endian value) {
    switch (value) {
    case Endian::Big:
        return "big";
    case Endian::Little:
        return "little";
    default:
        return "unspecified";
    }
}

struct FieldDef {
    std::string name;
    long long low = 0;
    long long high = 0;
    std::vector<std::string> attributes;
    Location location;
};

struct SpaceDef {
    std::string name;
    std::string type = "ram";
    long long size = 0;
    long long wordsize = 1;
    bool isDefault = false;
    std::map<std::string, std::string> attributes;
    std::vector<std::string> flags;
    Location location;
};

struct TokenDef {
    std::string name;
    long long size = 0;
    Endian endian = Endian::Unspecified;
    bool hasExplicitEndian = false;
    std::vector<FieldDef> fields;
    std::map<std::string, std::string> attributes;
    std::vector<std::string> flags;
    Location location;
};

struct ContextDef {
    std::string name;
    std::vector<FieldDef> fields;
    std::map<std::string, std::string> attributes;
    std::vector<std::string> flags;
    Location location;
};

struct VarnodeDef {
    std::string space;
    std::vector<std::string> names;
    long long offset = 0;
    long long size = 0;
    Location location;
};

struct BitRangeDef {
    std::string name;
    std::string base;
    long long lsb = 0;
    long long nbits = 0;
    Location location;
};

struct PcodeOpDef {
    std::vector<std::string> names;
    Location location;
};

struct AttachDef {
    // "values", "names", or "variables".
    std::string kind;
    std::vector<std::string> names;
    std::vector<std::string> values;
    std::vector<bool> valueIsString;
    Location location;
};

struct Expr;
using ExprPtr = std::shared_ptr<Expr>;

enum class ExprKind {
    IntLiteral,
    Identifier,
    Sized,
    BitRange,
    Unary,
    Binary,
    Call,
    Deref,
    Label,
    Indirect
};

struct Expr {
    ExprKind kind = ExprKind::Identifier;
    long long intValue = 0;
    std::string text;      // identifier, label, operator, or call name
    std::string space;     // Deref address space; empty means default
    long long size = -1;   // Sized width in bytes, BitRange width in bits
    long long lsb = 0;     // BitRange least-significant bit
    bool hasSpace = false;
    bool hasSize = false;
    std::vector<ExprPtr> args;
    Location location;
};

struct Pattern;
using PatternPtr = std::shared_ptr<Pattern>;

enum class PatternKind {
    Empty,       // matches everything (typically `...`)
    Constraint,  // field/operand op expression
    Operand,     // bare field, context, or subtable reference
    And,         // &
    Or,          // |
    Sequence,    // ; in a with-block header
    Ellipsis     // ... with optional bindings on either side
};

struct Pattern {
    PatternKind kind = PatternKind::Empty;
    std::string name;  // field/operand or constraint operator context
    std::string op;    // "=", "!=", "<", "<=", ">", ">="
    ExprPtr value;     // constraint right-hand expression
    std::vector<PatternPtr> parts;
    bool ellipsisLeft = false;
    bool ellipsisRight = false;
    Location location;
};

struct Stmt;
using StmtPtr = std::shared_ptr<Stmt>;

enum class StmtKind {
    LocalDecl,
    Label,
    Assign,
    ExprStmt,
    If,
    Goto,
    Call,
    Return,
    Build,
    CrossBuild,
    Export
};

struct Stmt {
    StmtKind kind = StmtKind::ExprStmt;
    std::string name;      // local/label name, build table, or export name
    long long size = -1;   // local declaration size
    ExprPtr target;        // assignment target, if condition/target, call target
    ExprPtr value;         // assigned value, built varnode, returned/exported value
    std::vector<StmtPtr> body;  // if-target block (normally one statement)
    Location location;
};

struct MacroDef {
    std::string name;
    std::vector<std::string> arguments;
    std::vector<StmtPtr> statements;
    std::string source;
    Location location;
};

struct ConstructorDef {
    std::string table;           // empty for a tableless constructor
    std::string display;
    std::string mnemonic;
    std::vector<std::string> operands;
    PatternPtr pattern;
    std::vector<StmtPtr> disassembly;  // [ ... ] context block
    std::vector<StmtPtr> semantics;    // { ... } p-code body
    bool unimpl = false;
    bool exported = false;
    std::string withHeader;      // non-empty for nested with-block constructors
    std::string source;
    Location location;
};

struct TableDef {
    std::string name;
    Location location;
};

struct WithBlock {
    std::string header;
    PatternPtr pattern;
    std::vector<ConstructorDef> constructors;
    std::string source;
    Location location;
};

struct Spec {
    Endian endian = Endian::Unspecified;
    long long alignment = -1;
    std::vector<SpaceDef> spaces;
    std::vector<TokenDef> tokens;
    std::vector<ContextDef> contexts;
    std::vector<VarnodeDef> varnodes;
    std::vector<BitRangeDef> bitRanges;
    std::vector<PcodeOpDef> pcodeops;
    std::vector<AttachDef> attachments;
    std::vector<MacroDef> macros;
    std::vector<TableDef> tables;
    std::vector<WithBlock> withBlocks;
    std::vector<ConstructorDef> constructors;
    std::vector<std::string> includes;
    std::map<std::string, std::string> defines;
    std::vector<std::string> rawDefinitions;
    std::string source;
    std::string file;
};

} // namespace sleigh

#endif // LLSYNTH_SLEIGH_AST_HPP
