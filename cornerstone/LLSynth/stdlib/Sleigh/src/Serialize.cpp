// JSON serialization for the normalized SLEIGH model.
//
// The writer is intentionally self-contained: it emits pretty-printed (two
// space) UTF-8 JSON with no dependency on an external JSON library and no
// locale-sensitive formatting.  Every container preserves declaration order;
// only `std::map` members (attributes and caller defines) are sorted, which
// makes the output byte-stable for a given input.
#include "SleighInternal.hpp"

#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace sleigh {
namespace {

constexpr int kIndentWidth = 2;

void indent(std::string &out, int depth) {
    out.append(static_cast<std::size_t>(depth) * kIndentWidth, ' ');
}

void newline(std::string &out, int depth) {
    out.push_back('\n');
    indent(out, depth);
}

// Strings are emitted as UTF-8.  Control characters use the short JSON
// escapes where they exist and \u00XX otherwise; bytes with the high bit set
// are passed through unchanged.
void writeEscaped(std::string &out, const std::string &value) {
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

void writeString(std::string &out, const std::string &value) {
    writeEscaped(out, value);
}

void writeNumber(std::string &out, long long value) {
    out += std::to_string(value);
}

void writeBool(std::string &out, bool value) {
    out += value ? "true" : "false";
}

// Opens an object and tracks whether a separating comma is needed.  The
// caller must invoke close() exactly once.
struct Object {
    std::string &out;
    int depth;
    bool first = true;

    Object(std::string &buffer, int level) : out(buffer), depth(level) {
        out.push_back('{');
    }

    void key(const std::string &name) {
        if (!first) {
            out.push_back(',');
        }
        first = false;
        newline(out, depth + 1);
        writeString(out, name);
        out += ": ";
    }

    void close() {
        if (!first) {
            newline(out, depth);
        }
        out.push_back('}');
    }
};

template <typename T, typename Writer>
void writeArray(std::string &out, const std::vector<T> &items, int depth,
                Writer &&writeItem) {
    out.push_back('[');
    bool first = true;
    for (const T &item : items) {
        if (!first) {
            out.push_back(',');
        }
        first = false;
        newline(out, depth + 1);
        writeItem(out, item, depth + 1);
    }
    if (!first) {
        newline(out, depth);
    }
    out.push_back(']');
}

void writeStringArray(std::string &out, const std::vector<std::string> &items,
                      int depth) {
    writeArray(out, items, depth,
               [](std::string &buffer, const std::string &item, int) {
                   writeString(buffer, item);
               });
}

void writeBoolArray(std::string &out, const std::vector<bool> &items,
                    int depth) {
    out.push_back('[');
    bool first = true;
    for (std::size_t index = 0; index < items.size(); ++index) {
        if (!first) {
            out.push_back(',');
        }
        first = false;
        newline(out, depth + 1);
        writeBool(out, items[index]);
    }
    if (!first) {
        newline(out, depth);
    }
    out.push_back(']');
}

void writeStringMap(std::string &out,
                    const std::map<std::string, std::string> &values,
                    int depth) {
    Object object(out, depth);
    for (const auto &entry : values) {
        object.key(entry.first);
        writeString(out, entry.second);
    }
    object.close();
}

void writeLocation(std::string &out, const Location &location, int depth) {
    Object object(out, depth);
    object.key("file");
    writeString(out, location.file);
    object.key("line");
    writeNumber(out, location.line);
    object.key("column");
    writeNumber(out, location.column);
    object.close();
}

void writeExpr(std::string &out, const ExprPtr &expr, int depth);
void writeExprArray(std::string &out, const std::vector<ExprPtr> &items,
                    int depth) {
    writeArray(out, items, depth,
               [](std::string &buffer, const ExprPtr &item, int level) {
                   writeExpr(buffer, item, level);
               });
}

void writeExpr(std::string &out, const ExprPtr &expr, int depth) {
    if (!expr) {
        out += "null";
        return;
    }
    const Expr &value = *expr;
    Object object(out, depth);
    switch (value.kind) {
    case ExprKind::IntLiteral:
        object.key("kind");
        writeString(out, "int");
        object.key("value");
        writeNumber(out, value.intValue);
        break;
    case ExprKind::Identifier:
        object.key("kind");
        writeString(out, "identifier");
        object.key("name");
        writeString(out, value.text);
        break;
    case ExprKind::Sized:
        object.key("kind");
        writeString(out, "sized");
        object.key("size");
        if (value.size < 0) {
            out += "null";
        } else {
            writeNumber(out, value.size);
        }
        break;
    case ExprKind::BitRange:
        object.key("kind");
        writeString(out, "bitrange");
        object.key("lsb");
        writeNumber(out, value.lsb);
        object.key("size");
        if (value.size < 0) {
            out += "null";
        } else {
            writeNumber(out, value.size);
        }
        break;
    case ExprKind::Unary:
        object.key("kind");
        writeString(out, "unary");
        object.key("op");
        writeString(out, value.text);
        break;
    case ExprKind::Binary:
        object.key("kind");
        writeString(out, "binary");
        object.key("op");
        writeString(out, value.text);
        break;
    case ExprKind::Call:
        object.key("kind");
        writeString(out, "call");
        object.key("name");
        writeString(out, value.text);
        break;
    case ExprKind::Deref:
        object.key("kind");
        writeString(out, "deref");
        object.key("space");
        if (value.hasSpace) {
            writeString(out, value.space);
        } else {
            out += "null";
        }
        object.key("size");
        if (value.hasSize && value.size >= 0) {
            writeNumber(out, value.size);
        } else {
            out += "null";
        }
        break;
    case ExprKind::Label:
        object.key("kind");
        writeString(out, "label");
        object.key("name");
        writeString(out, value.text);
        break;
    case ExprKind::Indirect:
        object.key("kind");
        writeString(out, "indirect");
        break;
    }
    object.key("args");
    writeExprArray(out, value.args, depth + 1);
    object.close();
}

void writePattern(std::string &out, const PatternPtr &pattern, int depth);
void writePatternArray(std::string &out,
                       const std::vector<PatternPtr> &items, int depth) {
    writeArray(out, items, depth,
               [](std::string &buffer, const PatternPtr &item, int level) {
                   writePattern(buffer, item, level);
               });
}

void writePattern(std::string &out, const PatternPtr &pattern, int depth) {
    if (!pattern) {
        out += "null";
        return;
    }
    const Pattern &value = *pattern;
    Object object(out, depth);
    switch (value.kind) {
    case PatternKind::Empty:
        object.key("kind");
        writeString(out, "empty");
        break;
    case PatternKind::Constraint:
        object.key("kind");
        writeString(out, "constraint");
        object.key("name");
        writeString(out, value.name);
        object.key("op");
        writeString(out, value.op);
        object.key("value");
        writeExpr(out, value.value, depth + 1);
        break;
    case PatternKind::Operand:
        object.key("kind");
        writeString(out, "operand");
        object.key("name");
        writeString(out, value.name);
        break;
    case PatternKind::And:
        object.key("kind");
        writeString(out, "and");
        break;
    case PatternKind::Or:
        object.key("kind");
        writeString(out, "or");
        break;
    case PatternKind::Sequence:
        object.key("kind");
        writeString(out, "sequence");
        break;
    case PatternKind::Ellipsis:
        object.key("kind");
        writeString(out, "ellipsis");
        object.key("left");
        writeBool(out, value.ellipsisLeft);
        object.key("right");
        writeBool(out, value.ellipsisRight);
        break;
    }
    object.key("parts");
    writePatternArray(out, value.parts, depth + 1);
    object.close();
}

void writeStmt(std::string &out, const StmtPtr &stmt, int depth);
void writeStmtArray(std::string &out, const std::vector<StmtPtr> &items,
                    int depth) {
    writeArray(out, items, depth,
               [](std::string &buffer, const StmtPtr &item, int level) {
                   writeStmt(buffer, item, level);
               });
}

void writeStmt(std::string &out, const StmtPtr &stmt, int depth) {
    if (!stmt) {
        out += "null";
        return;
    }
    const Stmt &value = *stmt;
    Object object(out, depth);
    switch (value.kind) {
    case StmtKind::LocalDecl:
        object.key("kind");
        writeString(out, "local");
        object.key("name");
        writeString(out, value.name);
        object.key("size");
        if (value.size < 0) {
            out += "null";
        } else {
            writeNumber(out, value.size);
        }
        break;
    case StmtKind::Label:
        object.key("kind");
        writeString(out, "label");
        object.key("name");
        writeString(out, value.name);
        break;
    case StmtKind::Assign:
        object.key("kind");
        writeString(out, "assign");
        object.key("target");
        writeExpr(out, value.target, depth + 1);
        object.key("value");
        writeExpr(out, value.value, depth + 1);
        break;
    case StmtKind::ExprStmt:
        object.key("kind");
        writeString(out, "expr");
        object.key("value");
        writeExpr(out, value.value ? value.value : value.target, depth + 1);
        break;
    case StmtKind::If:
        object.key("kind");
        writeString(out, "if");
        // PcodeParser stores the condition in `value` and the jump target in
        // `target`.
        object.key("condition");
        writeExpr(out, value.value ? value.value : value.target, depth + 1);
        object.key("target");
        writeExpr(out, value.target, depth + 1);
        break;
    case StmtKind::Goto:
        object.key("kind");
        writeString(out, "goto");
        object.key("target");
        writeExpr(out, value.target ? value.target : value.value, depth + 1);
        break;
    case StmtKind::Call:
        object.key("kind");
        writeString(out, "call");
        object.key("target");
        writeExpr(out, value.target ? value.target : value.value, depth + 1);
        break;
    case StmtKind::Return:
        object.key("kind");
        writeString(out, "return");
        object.key("value");
        writeExpr(out, value.value ? value.value : value.target, depth + 1);
        break;
    case StmtKind::Build:
        object.key("kind");
        writeString(out, "build");
        object.key("table");
        writeString(out, value.name);
        break;
    case StmtKind::CrossBuild:
        object.key("kind");
        writeString(out, "crossbuild");
        object.key("table");
        writeString(out, value.name);
        object.key("value");
        writeExpr(out, value.value, depth + 1);
        break;
    case StmtKind::Export:
        object.key("kind");
        writeString(out, "export");
        object.key("name");
        writeString(out, value.name);
        object.key("value");
        writeExpr(out, value.value, depth + 1);
        break;
    }
    object.key("body");
    writeStmtArray(out, value.body, depth + 1);
    object.close();
}

void writeField(std::string &out, const FieldDef &field, int depth) {
    Object object(out, depth);
    object.key("name");
    writeString(out, field.name);
    object.key("low");
    writeNumber(out, field.low);
    object.key("high");
    writeNumber(out, field.high);
    object.key("attributes");
    writeStringArray(out, field.attributes, depth + 1);
    object.key("location");
    writeLocation(out, field.location, depth + 1);
    object.close();
}

void writeFields(std::string &out, const std::vector<FieldDef> &fields,
                 int depth) {
    writeArray(out, fields, depth,
               [](std::string &buffer, const FieldDef &field, int level) {
                   writeField(buffer, field, level);
               });
}

void writeSpace(std::string &out, const SpaceDef &space, int depth) {
    Object object(out, depth);
    object.key("name");
    writeString(out, space.name);
    object.key("type");
    writeString(out, space.type);
    object.key("size");
    writeNumber(out, space.size);
    object.key("wordsize");
    writeNumber(out, space.wordsize);
    object.key("default");
    writeBool(out, space.isDefault);
    object.key("attributes");
    writeStringMap(out, space.attributes, depth + 1);
    object.key("flags");
    writeStringArray(out, space.flags, depth + 1);
    object.key("location");
    writeLocation(out, space.location, depth + 1);
    object.close();
}

void writeToken(std::string &out, const TokenDef &token, int depth) {
    Object object(out, depth);
    object.key("name");
    writeString(out, token.name);
    object.key("size");
    writeNumber(out, token.size);
    object.key("endian");
    writeString(out, endianName(token.endian));
    object.key("hasExplicitEndian");
    writeBool(out, token.hasExplicitEndian);
    object.key("fields");
    writeFields(out, token.fields, depth + 1);
    object.key("attributes");
    writeStringMap(out, token.attributes, depth + 1);
    object.key("flags");
    writeStringArray(out, token.flags, depth + 1);
    object.key("location");
    writeLocation(out, token.location, depth + 1);
    object.close();
}

void writeContext(std::string &out, const ContextDef &context, int depth) {
    Object object(out, depth);
    object.key("name");
    writeString(out, context.name);
    object.key("fields");
    writeFields(out, context.fields, depth + 1);
    object.key("attributes");
    writeStringMap(out, context.attributes, depth + 1);
    object.key("flags");
    writeStringArray(out, context.flags, depth + 1);
    object.key("location");
    writeLocation(out, context.location, depth + 1);
    object.close();
}

void writeVarnode(std::string &out, const VarnodeDef &varnode, int depth) {
    Object object(out, depth);
    object.key("space");
    writeString(out, varnode.space);
    object.key("names");
    writeStringArray(out, varnode.names, depth + 1);
    object.key("offset");
    writeNumber(out, varnode.offset);
    object.key("size");
    writeNumber(out, varnode.size);
    object.key("location");
    writeLocation(out, varnode.location, depth + 1);
    object.close();
}

void writeBitRange(std::string &out, const BitRangeDef &range, int depth) {
    Object object(out, depth);
    object.key("name");
    writeString(out, range.name);
    object.key("base");
    writeString(out, range.base);
    object.key("lsb");
    writeNumber(out, range.lsb);
    object.key("nbits");
    writeNumber(out, range.nbits);
    object.key("location");
    writeLocation(out, range.location, depth + 1);
    object.close();
}

void writePcodeOp(std::string &out, const PcodeOpDef &op, int depth) {
    Object object(out, depth);
    object.key("names");
    writeStringArray(out, op.names, depth + 1);
    object.key("location");
    writeLocation(out, op.location, depth + 1);
    object.close();
}

void writeAttachment(std::string &out, const AttachDef &attachment,
                     int depth) {
    Object object(out, depth);
    object.key("kind");
    writeString(out, attachment.kind);
    object.key("names");
    writeStringArray(out, attachment.names, depth + 1);
    object.key("values");
    writeStringArray(out, attachment.values, depth + 1);
    object.key("valueIsString");
    std::vector<bool> flags(attachment.values.size(), false);
    for (std::size_t index = 0;
         index < attachment.valueIsString.size() && index < flags.size();
         ++index) {
        flags[index] = attachment.valueIsString[index];
    }
    writeBoolArray(out, flags, depth + 1);
    object.key("location");
    writeLocation(out, attachment.location, depth + 1);
    object.close();
}

void writeMacro(std::string &out, const MacroDef &macro, int depth) {
    Object object(out, depth);
    object.key("name");
    writeString(out, macro.name);
    object.key("arguments");
    writeStringArray(out, macro.arguments, depth + 1);
    object.key("statements");
    writeStmtArray(out, macro.statements, depth + 1);
    object.key("source");
    writeString(out, macro.source);
    object.key("location");
    writeLocation(out, macro.location, depth + 1);
    object.close();
}

void writeTable(std::string &out, const TableDef &table, int depth) {
    Object object(out, depth);
    object.key("name");
    writeString(out, table.name);
    object.key("location");
    writeLocation(out, table.location, depth + 1);
    object.close();
}

void writeConstructor(std::string &out, const ConstructorDef &constructor,
                      int depth) {
    Object object(out, depth);
    object.key("table");
    writeString(out, constructor.table);
    object.key("display");
    writeString(out, constructor.display);
    object.key("mnemonic");
    writeString(out, constructor.mnemonic);
    object.key("operands");
    writeStringArray(out, constructor.operands, depth + 1);
    object.key("pattern");
    writePattern(out, constructor.pattern, depth + 1);
    object.key("disassembly");
    writeStmtArray(out, constructor.disassembly, depth + 1);
    object.key("semantics");
    writeStmtArray(out, constructor.semantics, depth + 1);
    object.key("unimpl");
    writeBool(out, constructor.unimpl);
    object.key("exported");
    writeBool(out, constructor.exported);
    object.key("withHeader");
    writeString(out, constructor.withHeader);
    object.key("source");
    writeString(out, constructor.source);
    object.key("location");
    writeLocation(out, constructor.location, depth + 1);
    object.close();
}

void writeWithBlock(std::string &out, const WithBlock &block, int depth) {
    Object object(out, depth);
    object.key("header");
    writeString(out, block.header);
    object.key("pattern");
    writePattern(out, block.pattern, depth + 1);
    object.key("constructors");
    writeArray(out, block.constructors, depth + 1,
               [](std::string &buffer, const ConstructorDef &item, int level) {
                   writeConstructor(buffer, item, level);
               });
    object.key("source");
    writeString(out, block.source);
    object.key("location");
    writeLocation(out, block.location, depth + 1);
    object.close();
}

} // namespace

std::string toJson(const Spec &spec) {
    std::string out;
    out.reserve(8192 + spec.constructors.size() * 512 +
                spec.tokens.size() * 256 + spec.spaces.size() * 256);

    Object root(out, 0);

    root.key("format");
    writeString(out, "llsynth-sleigh");
    root.key("version");
    writeNumber(out, 1);
    root.key("file");
    writeString(out, spec.file);
    root.key("endian");
    writeString(out, endianName(spec.endian));
    root.key("alignment");
    if (spec.alignment < 0) {
        out += "null";
    } else {
        writeNumber(out, spec.alignment);
    }

    root.key("spaces");
    writeArray(out, spec.spaces, 1,
               [](std::string &buffer, const SpaceDef &item, int level) {
                   writeSpace(buffer, item, level);
               });
    root.key("tokens");
    writeArray(out, spec.tokens, 1,
               [](std::string &buffer, const TokenDef &item, int level) {
                   writeToken(buffer, item, level);
               });
    root.key("contexts");
    writeArray(out, spec.contexts, 1,
               [](std::string &buffer, const ContextDef &item, int level) {
                   writeContext(buffer, item, level);
               });
    root.key("varnodes");
    writeArray(out, spec.varnodes, 1,
               [](std::string &buffer, const VarnodeDef &item, int level) {
                   writeVarnode(buffer, item, level);
               });
    root.key("bitRanges");
    writeArray(out, spec.bitRanges, 1,
               [](std::string &buffer, const BitRangeDef &item, int level) {
                   writeBitRange(buffer, item, level);
               });
    root.key("pcodeops");
    writeArray(out, spec.pcodeops, 1,
               [](std::string &buffer, const PcodeOpDef &item, int level) {
                   writePcodeOp(buffer, item, level);
               });
    root.key("attachments");
    writeArray(out, spec.attachments, 1,
               [](std::string &buffer, const AttachDef &item, int level) {
                   writeAttachment(buffer, item, level);
               });
    root.key("macros");
    writeArray(out, spec.macros, 1,
               [](std::string &buffer, const MacroDef &item, int level) {
                   writeMacro(buffer, item, level);
               });
    root.key("tables");
    writeArray(out, spec.tables, 1,
               [](std::string &buffer, const TableDef &item, int level) {
                   writeTable(buffer, item, level);
               });
    root.key("withBlocks");
    writeArray(out, spec.withBlocks, 1,
               [](std::string &buffer, const WithBlock &item, int level) {
                   writeWithBlock(buffer, item, level);
               });
    root.key("constructors");
    writeArray(out, spec.constructors, 1,
               [](std::string &buffer, const ConstructorDef &item, int level) {
                   writeConstructor(buffer, item, level);
               });

    root.key("includes");
    writeStringArray(out, spec.includes, 1);
    root.key("defines");
    writeStringMap(out, spec.defines, 1);
    root.key("rawDefinitions");
    writeStringArray(out, spec.rawDefinitions, 1);

    root.close();
    out.push_back('\n');
    return out;
}

std::string tokensToJson(const std::vector<Token> &tokens) {
    std::string out;
    out.push_back('[');
    bool first = true;
    for (const Token &token : tokens) {
        if (!first) {
            out.push_back(',');
        }
        first = false;
        newline(out, 1);
        Object object(out, 1);
        object.key("kind");
        writeString(out, tokenKindName(token.kind));
        object.key("text");
        writeString(out, token.text);
        object.key("raw");
        writeString(out, token.raw);
        object.key("line");
        writeNumber(out, token.location.line);
        object.key("column");
        writeNumber(out, token.location.column);
        object.close();
    }
    if (!first) {
        newline(out, 0);
    }
    out += "]\n";
    return out;
}

std::string diagnosticJson(const std::string &message,
                           const Location &location) {
    std::string out;
    Object root(out, 0);
    root.key("error");
    writeString(out, message);
    root.key("location");
    writeLocation(out, location, 1);
    root.close();
    out.push_back('\n');
    return out;
}

} // namespace sleigh
