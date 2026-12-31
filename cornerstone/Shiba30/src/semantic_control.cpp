#include "semantic.hpp"
#include "condition.hpp"
#include <Weighstone/CCINT/IntegerSemantics.hpp>
#include <Weighstone/CCINT/ConstantFold.hpp>
#include <limits>
#include <optional>

namespace {
// Use the same host C data model as the predefined macros. Unknown extended
// types and unresolved expressions are left alone.
enum class Type {
    unknown, voidType, record, pointer, floating, extendedInteger, boolean,
    plainChar, schar, uchar, shortInt, ushort, sint, uint, slong, ulong, sllong, ullong
};

struct Integer {
    Type type;
    uint64_t bits;
};

using Value = std::optional<Integer>;

struct IntegerModel {
    sh_semantic_target target;
    explicit IntegerModel(sh_semantic_target target) : target(target) {}
unsigned width(Type type) const {
    switch (type) {
        case Type::boolean: return 1;
        case Type::plainChar: case Type::schar: case Type::uchar: return target.char_bits;
        case Type::shortInt: case Type::ushort: return target.short_bits;
        case Type::sint: case Type::uint: return target.int_bits;
        case Type::slong: case Type::ulong: return target.long_bits;
        case Type::sllong: case Type::ullong: return target.long_long_bits;
        default: return 0;
    }
}

bool unsignedType(Type type) const {
    return type == Type::boolean || type == Type::uchar || type == Type::ushort ||
           type == Type::uint || type == Type::ulong || type == Type::ullong ||
           (type == Type::plainChar && !target.char_is_signed);
}

uint64_t mask(Type type) const {
    auto bits = width(type);
    return bits >= 64 ? UINT64_MAX : (uint64_t{1} << bits) - 1;
}

uint64_t maxValue(Type type) const {
    return unsignedType(type) ? mask(type) : mask(type) >> 1;
}

bool negative(Integer value) const {
    return !unsignedType(value.type) && value.bits > maxValue(value.type);
}

uint64_t extended(Integer value) const {
    return negative(value) ? value.bits | ~mask(value.type) : value.bits;
}

Integer convert(Integer value, Type type) const {
    return {type, type == Type::boolean ? value.bits != 0 : extended(value) & mask(type)};
}

Type promote(Type type) const {
    if (type >= Type::boolean && type < Type::sint)
        return maxValue(type) <= maxValue(Type::sint) ? Type::sint : Type::uint;
    return type;
}

Type commonType(Type lhs, Type rhs) const {
    lhs = promote(lhs);
    rhs = promote(rhs);
    if (lhs > rhs) std::swap(lhs, rhs);
    if (unsignedType(lhs) && !unsignedType(rhs) && width(lhs) == width(rhs))
        return Type(int(rhs) + 1);
    return rhs;
}

bool floatingLiteral(string_view text) const {
    if (text.starts_with("0b") || text.starts_with("0B")) return false;
    return text.find_first_of(text.starts_with("0x") || text.starts_with("0X")
                                  ? ".pP" : ".eE") != string_view::npos;
}

bool singleOrdinaryCharacter(string_view spelling) const {
    // The preprocessing decoder packs multicharacter constants and decodes
    // non-ASCII source characters without knowing the execution encoding.
    auto body = spelling.substr(1, spelling.size() - 2);
    if (!body.starts_with("\\"))
        return body.size() == 1 && static_cast<unsigned char>(body.front()) < 0x80;
    body.remove_prefix(1);
    if (body.size() == 1) return true; // pp::constant validates the escape.
    if (body.starts_with("x"))
        return body.substr(1).find_first_not_of("0123456789abcdefABCDEF") == string_view::npos;
    return body.size() <= 3 && body.find_first_not_of("01234567") == string_view::npos;
}

Value integerLiteral(const Node &node) const {
    if (node.kind == "character" && node.text.starts_with("'") &&
        !singleOrdinaryCharacter(node.text))
        return {};
    // Reuse literal decoding, but choose the ordinary C literal type.
    // The preprocessor's intmax_t/uintmax_t model cannot evaluate a case.
    pp::Integer value;
    try {
        value = pp::constant(node.text, node.kind == "character");
    } catch (const std::runtime_error &) {
        return {};
    }
    if (node.kind == "character") {
        if (node.text.starts_with("'"))
            return Integer{Type::sint, value.bits & mask(Type::sint)};
        if (node.text.starts_with("u8"))
            return Integer{Type::uchar, value.bits};
        // The exact types of the wide character constants depend on the target.
        return {};
    }
    auto suffix = string_view(node.text).substr(node.text.find_last_not_of("uUlLwWbB") + 1);
    auto bits = string_view(node.text);
    // For a hexadecimal literal the terminal b/B belongs to the digits.
    if (suffix.find_first_of("wW") != string_view::npos) return {};
    while (suffix.starts_with("b") || suffix.starts_with("B")) suffix.remove_prefix(1);
    bool decimal = !bits.starts_with("0");
    bool isUnsigned = suffix.find_first_of("uU") != string_view::npos;
    auto longs = std::count_if(suffix.begin(), suffix.end(), [](char c) {
        return c == 'l' || c == 'L';
    });
    for (auto type : {Type::sint, Type::uint, Type::slong, Type::ulong, Type::sllong, Type::ullong}) {
        if ((int(type) - int(Type::sint)) / 2 < longs ||
            (isUnsigned && !unsignedType(type)) ||
            (!isUnsigned && decimal && unsignedType(type)))
            continue;
        if (value.bits <= maxValue(type)) return Integer{type, value.bits};
    }
    return {};
}

Value binaryValue(string_view op, Integer left, Integer right) const {
    if (op == "<<" || op == ">>") {
        auto type = promote(left.type);
        auto x = convert(left, type);
        if (negative(right) || right.bits >= width(type) || negative(x)) return {};
        auto shift = right.bits;
        if (op == ">>") return Integer{type, x.bits >> shift};
        if (!unsignedType(type) && x.bits > (maxValue(type) >> shift)) return {};
        return Integer{type, (x.bits << shift) & mask(type)};
    }

    Type type = commonType(left.type, right.type);
    auto lhs = convert(left, type);
    auto rhs = convert(right, type);
    uint64_t x = lhs.bits, y = rhs.bits;
    bool less = negative(lhs) != negative(rhs) ? negative(lhs) : x < y;
    if (op == "==") return Integer{Type::sint, x == y};
    if (op == "!=") return Integer{Type::sint, x != y};
    if (op == "<") return Integer{Type::sint, less};
    if (op == "<=") return Integer{Type::sint, less || x == y};
    if (op == ">") return Integer{Type::sint, !less && x != y};
    if (op == ">=") return Integer{Type::sint, !less};
    if (op == "&") return Integer{type, x & y};
    if (op == "|") return Integer{type, x | y};
    if (op == "^") return Integer{type, x ^ y};

    namespace cc = weighstone::ccint;
    std::optional<cc::IntOp> operation;
    if (op == "+") operation = cc::IntOp::add;
    else if (op == "-") operation = cc::IntOp::sub;
    else if (op == "*") operation = cc::IntOp::mul;
    else if (op == "/") operation = cc::IntOp::div;
    else if (op == "%") operation = cc::IntOp::rem;
    if (!operation || !width(type)) return {};
    const cc::IntegerSemantics semantics{width(type), unsignedType(type) ? cc::Signedness::unsigned_integer : cc::Signedness::signed_integer,
        unsignedType(type) ? cc::OverflowMode::wrapping : cc::OverflowMode::undefined,
        cc::ExceptionalMode::undefined};
    const auto result = cc::evaluate_integer(semantics, *operation, cc::BitVector(width(type), x), cc::BitVector(width(type), y));
    if (!result.defined()) return {};
    return Integer{type, result.value->unsigned_value().convert_to<uint64_t>()};
}

};

struct Binding {
    Type type = Type::unknown;
    bool namedConstant = false;
    Value value;
    bool vm = false;
};

struct Range {
    size_t begin, end;
    bool contains(size_t offset) const { return begin <= offset && offset < end; }
};

struct Label {
    std::optional<Range> vm;
};

struct Function {
    std::map<string, Label> labels;
    vector<std::pair<sh_id, string>> jumps;
};

struct Switch {
    size_t begin;
    Type type;
    Value selector;
    sh_id fallback = SH_NONE;
    sh_id match = SH_NONE;
    bool allCasesKnown = true;
    std::set<std::pair<bool, uint64_t>> cases;
};

class Control : private IntegerModel {
    const Tree &tree;
    const SemanticReport &report;
    SemanticFacts &facts;
    vector<std::map<string, Binding>> scopes{{}};
    std::optional<Range> activeVm;
    size_t scopeEnd = 0;
    Function *function = nullptr;
    Switch *selection = nullptr;
    unsigned loops = 0;

    static string_view integerSpelling(Type type) {
        switch(type) {
            case Type::boolean:return "bool";
            case Type::plainChar:return "char";
            case Type::schar:return "signed char";
            case Type::uchar:return "unsigned char";
            case Type::shortInt:return "short";
            case Type::ushort:return "unsigned short";
            case Type::sint:return "int";
            case Type::uint:return "unsigned int";
            case Type::slong:return "long";
            case Type::ulong:return "unsigned long";
            case Type::sllong:return "long long";
            case Type::ullong:return "unsigned long long";
            default:return {};
        }
    }

    const Node &node(sh_id id) const { return tree.nodes[id]; }

    const Binding *lookup(string_view name) const {
        auto key = identifier_key(name);
        for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope)
            if (auto found = scope->find(key); found != scope->end()) return &found->second;
        return nullptr;
    }

    sh_id childOf(const Node &parent, string_view kind) const {
        for (auto child : parent.children)
            if (node(child).kind == kind) return child;
        return SH_NONE;
    }

    bool hasExtensionAttributes(const Node &parent) const {
        return std::any_of(parent.children.begin(), parent.children.end(), [&](sh_id child) {
            const auto &part = node(child);
            if (part.kind != "attribute") return false;
            if (!part.text.starts_with("[")) return true;
            if (part.text.find("::") == string::npos) return false;
            auto tokens = tokenize(part.text);
            return std::any_of(tokens.begin(), tokens.end(), [](const Token &token) {
                return token.is("::");
            });
        });
    }

    void derived(const Node &decl, Ids &types) const {
        vector<const Node *> declarators;
        const auto *part = &decl;
        while (part) {
            declarators.push_back(part);
            auto inner = childOf(*part, "declarator");
            part = inner == SH_NONE ? nullptr : &node(inner);
        }
        for (auto it = declarators.rbegin(); it != declarators.rend(); ++it) {
            const auto &children = (*it)->children;
            for (auto child : children)
                if (one(node(child).kind, {"array", "parameters"})) types.push_back(child);
            for (auto child = children.rbegin(); child != children.rend(); ++child)
                if (node(*child).kind == "pointer") types.push_back(*child);
        }
    }

    Type specType(sh_id id, unsigned depth = 0) const {
        // Implementation attributes can change the scalar type or its width.
        if (id == SH_NONE || depth >= 128 || hasExtensionAttributes(node(id)))
            return Type::unknown;
        bool uns = false, sh = false, hasInt = false, isSigned = false, ch = false;
        unsigned longs = 0;
        for (auto child : node(id).children) {
            const auto &spec = node(child);
            auto text = string_view(spec.text);
            if (spec.kind == "attribute") continue;
            if (spec.kind == "struct" || spec.kind == "union") return Type::record;
            if (spec.kind == "enum") {
                auto underlying = childOf(spec, "specifiers");
                return underlying == SH_NONE ? Type::extendedInteger : specType(underlying, depth + 1);
            }
            if (text == "void") return Type::voidType;
            if (one(text, {"bool", "_Bool"})) return Type::boolean;
            if (text == "char") ch = true;
            if (one(text, {"_BitInt", "__int128"})) return Type::extendedInteger;
            if (one(text, {"float", "double", "_Complex", "_Decimal32", "_Decimal64",
                           "_Decimal128", "_Float16", "_Float32", "_Float64", "_Float128",
                           "_Float32x", "_Float64x", "_Float128x"}))
                return Type::floating;
            if (text == "_Atomic" && !spec.children.empty())
                return typeName(node(spec.children[0]), depth + 1);
            if (one(text, {"typeof", "typeof_unqual", "__typeof__", "__builtin_va_list"}))
                return Type::unknown;
            if (text == "unsigned") uns = true;
            else if (text == "signed") isSigned = true;
            else if (text == "long") ++longs;
            else if (text == "short") sh = true;
            else if (text == "int") hasInt = true;
            else if (auto binding = lookup(text)) return binding->type;
        }
        if (ch) return uns ? Type::uchar : isSigned ? Type::schar : Type::plainChar;
        if (sh) return uns ? Type::ushort : Type::shortInt;
        if (longs == 1) return uns ? Type::ulong : Type::slong;
        if (longs == 2) return uns ? Type::ullong : Type::sllong;
        if (hasInt || uns || isSigned) return uns ? Type::uint : Type::sint;
        return Type::unknown;
    }

    Type typeName(const Node &type, unsigned depth = 0) const {
        if (auto decl = childOf(type, "declarator"); decl != SH_NONE) {
            Ids types;
            derived(node(decl), types);
            if (!types.empty()) return Type::pointer;
        }
        return specType(childOf(type, "specifiers"), depth);
    }

    Type sizeType() const {
        switch(facts.representations.size_t_rank) {
            case SH_C23_SIZE_T_UINT: return Type::uint;
            case SH_C23_SIZE_T_ULONG: return Type::ulong;
            case SH_C23_SIZE_T_ULLONG: return Type::ullong;
            default: return Type::unknown;
        }
    }

    Value evaluate(sh_id id, unsigned depth = 0) const {
        if (depth >= 128) return {};
        const auto &expr = node(id);
        const auto &children = expr.children;
        auto eval = [&](size_t index) { return evaluate(children[index], depth + 1); };
        if (expr.kind == "character" || (expr.kind == "number" && !floatingLiteral(expr.text)))
            return integerLiteral(expr);
        if (expr.kind == "constant" && one(expr.text, {"true", "false"}))
            return Integer{Type::boolean, expr.text == "true"};
        if (expr.kind == "identifier") {
            if (auto binding = lookup(expr.text)) return binding->value;
        } else if (expr.kind == "group" && children.size() == 1) {
            return eval(0);
        } else if (expr.kind == "cast" && children.size() == 2) {
            auto type = typeName(node(children[0]));
            if (auto value = eval(1); value && width(type)) {
                auto result = convert(*value, type);
                // An out-of-range conversion to a signed type is
                // implementation-defined (or raises a signal). Widths alone
                // do not determine its result, so do not feed a guessed
                // two's-complement value into assertions or control flow.
                if (!unsignedType(type) &&
                    (negative(result) != negative(*value) ||
                     extended(result) != extended(*value)))
                    return {};
                return result;
            }
        } else if (expr.kind == "unary" && children.size() == 1 &&
                   one(expr.text, {"sizeof", "alignof", "_Alignof"})) {
            auto type=sizeType();
            auto it=facts.c23Layouts.find(children[0]);
            if(type!=Type::unknown && it!=facts.c23Layouts.end()) {
                const auto layout=it->second;
                bool size=expr.text=="sizeof";
                if(size?layout.has_size:layout.has_alignment) {
                    auto value=size?layout.size:layout.alignment;
                    if(value<=maxValue(type))return Integer{type,static_cast<uint64_t>(value)};
                }
            }
        } else if (expr.kind == "unary" && children.size() == 1 &&
                   one(expr.text, {"+", "-", "~", "!"})) {
            auto value = eval(0);
            if (!value) return {};
            if (expr.text == "!") return Integer{Type::sint, value->bits == 0};
            auto v = convert(*value, promote(value->type));
            if (expr.text == "~") v.bits ^= mask(v.type);
            if (expr.text == "-") {
                if (!unsignedType(v.type) && v.bits == maxValue(v.type) + 1) return {};
                v.bits = -v.bits & mask(v.type);
            }
            return v;
        } else if (expr.kind == "binary" && children.size() == 2) {
            auto lhs = eval(0);
            if (!lhs) return {};
            if (expr.text == "&&" && !lhs->bits) return Integer{Type::sint, 0};
            if (expr.text == "||" && lhs->bits) return Integer{Type::sint, 1};
            if (auto rhs = eval(1)) {
                if (one(expr.text, {"&&", "||"})) return Integer{Type::sint, rhs->bits != 0};
                return binaryValue(expr.text, *lhs, *rhs);
            }
        } else if (expr.kind == "conditional" && children.size() == 3) {
            auto condition = eval(0), yes = eval(1), no = eval(2);
            if (condition && yes && no)
                return convert(condition->bits ? *yes : *no, commonType(yes->type, no->type));
        }
        return {};
    }

    Type expressionType(sh_id id, unsigned depth = 0) const {
        if (depth >= 128) return Type::unknown;
        const auto &expr = node(id);
        const auto &children = expr.children;
        auto typeOf = [&](size_t index) { return expressionType(children[index], depth + 1); };
        if (expr.kind == "identifier") {
            if (auto binding = lookup(expr.text)) return binding->type;
        } else if (expr.kind == "number") {
            if (floatingLiteral(expr.text)) return Type::floating;
            if (auto value = integerLiteral(expr)) return value->type;
        } else if (expr.kind == "character") {
            if (auto value = integerLiteral(expr)) return value->type;
        } else if (expr.kind == "constant") {
            return expr.text == "nullptr" ? Type::pointer : Type::boolean;
        } else if (expr.kind == "string-literal")
            return Type::pointer;
        else if (one(expr.kind, {"cast", "compound-literal"}) && children.size() == 2)
            return typeName(node(children[0]));
        else if (expr.kind == "group" && children.size() == 1)
            return typeOf(0);
        else if (expr.kind == "unary" && children.size() == 1) {
            if (expr.text == "&") return Type::pointer;
            if (expr.text == "!") return Type::sint;
            if (one(expr.text, {"sizeof","alignof","_Alignof"})) return sizeType();
            if (one(expr.text, {"+", "-", "~"})) return promote(typeOf(0));
        } else if (expr.kind == "binary" && children.size() == 2) {
            if (one(expr.text, {"&&", "||", "==", "!=", "<", ">", "<=", ">="}))
                return Type::sint;
            if (expr.text == ",") return typeOf(1);
            auto lhs = typeOf(0), rhs = typeOf(1);
            if (width(lhs) && width(rhs))
                return one(expr.text, {"<<", ">>"}) ? promote(lhs) : commonType(lhs, rhs);
            if ((lhs == Type::floating && (width(rhs) || rhs == Type::floating)) ||
                (rhs == Type::floating && width(lhs)))
                return Type::floating;
        } else if (expr.kind == "conditional" && children.size() == 3) {
            auto yes = typeOf(1), no = typeOf(2);
            if (width(yes) && width(no)) return commonType(yes, no);
            if (yes == no) return yes;
        }
        return Type::unknown;
    }

    bool runtime(sh_id id, unsigned depth = 0) const {
        if (depth >= 128) return false;
        const auto &expr = node(id);
        if (expr.kind == "identifier") {
            auto binding = lookup(expr.text);
            return binding && !binding->namedConstant;
        }
        if (one(expr.kind, {"assignment", "postfix"}) ||
            (expr.kind == "unary" && one(expr.text, {"++", "--"})))
            return true;
        if (expr.kind == "group" ||
            (expr.kind == "unary" && one(expr.text, {"+", "-", "~", "!"})))
            return expr.children.size() == 1 && runtime(expr.children[0], depth + 1);
        if (expr.kind == "binary" && expr.children.size() == 2) {
            if (expr.text == ",") return true;
            if (one(expr.text, {"&&", "||"})) return runtime(expr.children[0], depth + 1);
            return runtime(expr.children[0], depth + 1) || runtime(expr.children[1], depth + 1);
        }
        if (expr.kind == "cast" && expr.children.size() == 2)
            return runtime(expr.children[1], depth + 1);
        if (expr.kind == "conditional" && expr.children.size() == 3)
            return runtime(expr.children[0], depth + 1);
        return false;
    }

    bool declaresEnumerator(sh_id root) const {
        Ids pending{root};
        while (!pending.empty()) {
            auto id = pending.back();
            pending.pop_back();
            const auto &entry = node(id);
            if (entry.kind == "enumerator") return true;
            pending.insert(pending.end(), entry.children.begin(), entry.children.end());
        }
        return false;
    }

    template <class Visit> void block(size_t end, Visit visit) {
        scopes.emplace_back();
        auto previousVm = activeVm;
        auto previousEnd = std::exchange(scopeEnd, end);
        visit();
        scopeEnd = previousEnd;
        activeVm = previousVm;
        scopes.pop_back();
    }

    void bind(const Node &binding, sh_id specs, bool alias, bool attributed = false) {
        auto decl = childOf(binding, "declarator");
        Ids types;
        if (decl != SH_NONE) derived(node(decl), types);
        Binding info;
        info.type = types.empty() ? specType(specs) : Type::pointer;
        if (width(info.type)) {
            if (attributed || hasExtensionAttributes(binding)) info.type = Type::unknown;
            for (auto part = decl; part != SH_NONE; part = childOf(node(part), "declarator"))
                if (hasExtensionAttributes(node(part))) {
                    info.type = Type::unknown;
                    break;
                }
        }
        info.namedConstant = alias;
        if (specs != SH_NONE) {
            for (auto child : node(specs).children) {
                const auto &part = node(child);
                if (part.kind != "specifier") continue;
                if (part.text == "constexpr") info.namedConstant = true;
                if (auto base = lookup(part.text); base && base->vm) info.vm = true;
            }
        }
        bool enumInDeclarator = decl != SH_NONE && declaresEnumerator(decl);
        if (decl != SH_NONE) walk(decl);
        for (auto type : types)
            if (node(type).kind == "array")
                for (auto bound : node(type).children)
                    if (node(bound).kind == "vla" || (!enumInDeclarator && runtime(bound)))
                        info.vm = true;
        if (info.vm && decl != SH_NONE && !binding.text.empty()) {
            if (!scopeEnd) report(decl, "variably modified type must have block or function prototype scope");
            else activeVm = Range{node(decl).end, scopeEnd};
        }
        auto key = identifier_key(binding.text);
        if (!binding.text.empty()) scopes.back()[key] = info;
        for (auto child : binding.children) {
            if (child == decl || child == specs) continue;
            if (!alias && info.namedConstant && width(info.type) &&
                !one(node(child).kind, {"attribute", "asm-name"}) && !declaresEnumerator(child))
                if (auto value = evaluate(child)) {
                    auto converted = convert(*value, info.type);
                    if (info.type != Type::boolean &&
                        (negative(converted) != negative(*value) || extended(converted) != extended(*value)))
                        report(child, "constexpr integer initializer is not representable in its declared type");
                    else info.value = converted;
                }
            walk(child);
        }
        if (!binding.text.empty()) scopes.back()[std::move(key)] = info;
    }

    void enumeration(const Node &enumeration) {
        Type underlying = Type::sint;
        Value next = Integer{Type::sint, 0};
        bool fixed = false, allInt = true, nextOverflow = false;
        vector<string> names;
        for (auto child : enumeration.children) {
            const auto &part = node(child);
            if (part.kind == "specifiers") {
                walk(child);
                fixed = true;
                underlying = specType(child);
                next = width(underlying) ? Value(Integer{underlying, 0}) : Value{};
            } else if (part.kind == "enumerator") {
                auto value = next;
                bool explicitValue=false;
                for (auto operand : part.children) {
                    if (node(operand).kind != "attribute") {
                        explicitValue=true;
                        value = declaresEnumerator(operand) ? Value{} : evaluate(operand);
                    }
                    walk(operand);
                }
                if(fixed && !explicitValue && nextOverflow)
                    report(child, "implicit enumerator exceeds its fixed underlying type");
                if (value && width(underlying)) {
                    auto converted = convert(*value, underlying);
                    if (negative(converted) == negative(*value) &&
                        extended(converted) == extended(*value))
                        value = converted;
                    else {
                        if(fixed)report(child, "enumerator is not representable in its fixed underlying type");
                        value.reset();
                    }
                } else {
                    value.reset();
                }
                if(fixed && !value)facts.incomplete=true;
                if (value) {
                    bool neg = negative(*value);
                    facts.enumeratorValues[child] = {neg ? uint64_t(0) - extended(*value) : value->bits, neg};
                }
                names.push_back(identifier_key(part.text));
                scopes.back()[names.back()] = {value ? underlying : Type::extendedInteger,
                                              true, value, false};
                allInt &= value.has_value();
                next.reset();
                nextOverflow=value && value->bits==maxValue(underlying);
                if (value && !nextOverflow)
                    next = Integer{underlying, (value->bits + 1) & mask(underlying)};
            }
        }
        // The member type of an unfixed enum can change when the definition
        // closes if a member is too large for int (C23 6.7.3.3).
        if (!fixed && !allInt)
            for (const auto &name : names)
                scopes.back()[name] = {Type::extendedInteger, true, {}, false};
    }

    void label(sh_id id, const Node &label) {
        if (one(label.text, {"case", "default"})) {
            if (!selection) {
                report(id, label.text + " label must appear in a switch statement");
                return;
            }
            if (activeVm && activeVm->begin > selection->begin)
                report(id, "switch jumps into the scope of an identifier with variably modified type");
            if (label.text == "default") {
                if (std::exchange(selection->fallback, id) != SH_NONE)
                    report(id, "duplicate default label in switch");
            } else if (!label.children.empty()) {
                auto expression = label.children.front();
                if (declaresEnumerator(expression)) {
                    selection->allCasesKnown = false;
                    return;
                }
                auto type = expressionType(expression);
                if (runtime(expression) || nonInteger(type))
                    report(id, "case label requires an integer constant expression");
                if (auto value = evaluate(expression)) {
                    if (width(selection->type)) value = convert(*value, selection->type);
                    if (!selection->cases.emplace(negative(*value), extended(*value)).second)
                        report(id, "duplicate case value in switch");
                    if (selection->selector && selection->selector->bits == value->bits)
                        selection->match = id;
                } else
                    selection->allCasesKnown = false;
            }
        } else if (function && !label.text.empty() &&
                   !function->labels.emplace(identifier_key(label.text), Label{activeVm}).second) {
            report(id, "duplicate label '" + label.text + "' in function");
        }
    }

    static bool nonInteger(Type type) {
        return type == Type::voidType || type == Type::record ||
               type == Type::pointer || type == Type::floating;
    }

    void walkFunction(const Node &definition) {
        auto spec = childOf(definition, "specifiers");
        auto decl = childOf(definition, "declarator");
        auto body = childOf(definition, "compound");
        if (spec != SH_NONE) walk(spec);
        if (decl == SH_NONE || body == SH_NONE) return;
        Ids types;
        derived(node(decl), types);
        if (types.empty() || node(types.front()).kind != "parameters") return;
        scopes.back()[identifier_key(definition.text)] = {Type::pointer, false, {}, false};
        Function state;
        auto *outer = std::exchange(function, &state);
        auto *outerSwitch = std::exchange(selection, nullptr);
        auto outerLoops = std::exchange(loops, 0);
        block(node(body).end, [&] {
            for (auto param : node(types.front()).children) {
                const auto &p = node(param);
                if (p.kind != "parameter") continue;
                auto paramSpec = childOf(p, "specifiers");
                if (paramSpec != SH_NONE) walk(paramSpec);
                bind(p, paramSpec, false);
            }
            for (auto child : node(body).children) walk(child);
        });
        loops = outerLoops;
        selection = outerSwitch;
        function = outer;
        for (const auto &[id, target] : state.jumps) {
            auto found = state.labels.find(identifier_key(target));
            if (found == state.labels.end())
                report(id, "goto to undefined label '" + target + "'");
            else if (found->second.vm && !found->second.vm->contains(node(id).begin))
                report(id, "goto jumps into the scope of an identifier with variably modified type");
        }
    }

    void control(sh_id id, const Node &statement) {
        auto kind = string_view(statement.kind);
        const auto &children = statement.children;
        if (children.size() < 2) return;
        block(statement.end, [&] {
            bool isLoop = one(kind, {"for", "while", "do"});
            auto body = kind == "do" ? children.front() : children.back();
            auto test = children.front();
            if (kind == "do") test = children.back();
            if (kind == "for") {
                walk(children.front());
                test = SH_NONE;
                const auto &part = node(children[1]);
                if (part.kind == "for-test" && !part.children.empty()) test = part.children.front();
            }
            auto checkTest = [&] {
                if (test != SH_NONE && !declaresEnumerator(test))
                    if (auto value = evaluate(test)) facts.constantTruth[test] = value->bits != 0;
                auto type = test == SH_NONE || declaresEnumerator(test)
                                ? Type::unknown : expressionType(test);
                if (kind == "switch" && nonInteger(type))
                    report(id, "switch requires an integer controlling expression");
                if (kind != "switch" && (type == Type::voidType || type == Type::record))
                    report(id, statement.kind + " statement requires a scalar controlling expression");
                return promote(type);
            };
            Type type = Type::unknown;
            if (kind != "do") type = checkTest();
            if (kind == "if") {
                walk(test);
                for (size_t i = 1; i < children.size(); ++i)
                    block(node(children[i]).end, [&] { walk(children[i]); });
                return;
            }
            Value selector;
            if (kind == "switch" && width(type))
                if (auto value = evaluate(test)) selector = convert(*value, type);
            if (kind != "do")
                for (size_t i = kind == "for" ? 1 : 0; i + 1 < children.size(); ++i)
                    walk(children[i]);
            Switch state{statement.begin, type, selector, SH_NONE, SH_NONE, true, {}};
            auto *outer = selection;
            if (kind == "switch") selection = &state;
            if (isLoop) ++loops;
            block(node(body).end, [&] { walk(body); });
            if (isLoop) --loops;
            selection = outer;
            if (kind == "switch" && state.selector && state.allCasesKnown)
                facts.switchTargets.emplace(id, state.match != SH_NONE ? state.match : state.fallback);
            if (kind == "do") {
                checkTest();
                walk(test);
            }
        });
    }

    // The parser bounds nesting of declarations and statements. Their walks
    // preserve scopes, while ordinary descendants use an explicit stack.
    bool walkScoped(sh_id id) {
        const auto &entry = node(id);
        auto kind = string_view(entry.kind);
        if (kind == "function") {
            walkFunction(entry);
            return true;
        }
        if (kind == "compound") {
            block(entry.end, [&] { for (auto child : entry.children) walk(child); });
            return true;
        }
        if (one(kind, {"if", "switch", "while", "do", "for"})) {
            control(id, entry);
            return true;
        }
        if (one(kind, {"declaration", "typedef"})) {
            auto spec = childOf(entry, "specifiers");
            if (spec != SH_NONE) walk(spec);
            bool attributed = hasExtensionAttributes(entry);
            for (auto child : entry.children) {
                if (node(child).kind == "binding")
                    bind(node(child), spec, kind == "typedef", attributed);
                else if(node(child).kind=="member")
                    walk(child); // member names do not enter the ordinary namespace
            }
            return true;
        }
        if (kind == "enum") {
            enumeration(entry);
            return true;
        }
        if (kind == "parameters") return true; // Prototype scope ends at the declarator.
        if (kind == "label")
            label(id, entry);
        else if (kind == "goto" && function && entry.children.size() == 1 &&
                 node(entry.children.front()).kind == "name")
            function->jumps.emplace_back(id, node(entry.children.front()).text);
        else if (kind == "break" && entry.children.empty() && !loops && !selection)
            report(id, "break statement must appear in a loop or switch body");
        else if (kind == "continue" && entry.children.empty() && !loops)
            report(id, "continue statement must appear in a loop body");
        return false;
    }

  public:
    Control(const Tree &tree, const SemanticReport &report, SemanticFacts &facts)
        : IntegerModel(facts.target), tree(tree), report(report), facts(facts) {}

    void walk(sh_id root) {
        Ids pending{root};
        while (!pending.empty()) {
            auto id = pending.back();
            pending.pop_back();
            const auto &entry = node(id);
            if (entry.kind == "identifier") {
                if (const auto *binding = lookup(entry.text)) {
                    if (binding->namedConstant && binding->value) {
                        const auto value = *binding->value;
                        const bool neg = negative(value);
                        facts.namedIntegerValues[id] = {neg ? uint64_t(0) - extended(value) : value.bits, neg};
                        facts.namedIntegerSpellings[id]=string(integerSpelling(value.type));
                    } else if (!binding->namedConstant && width(binding->type)) {
                        facts.runtimeIdentifiers.insert(id);
                    }
                }
            }
            if(entry.kind=="array")
                for(auto bound:entry.children) {
                    if(one(node(bound).kind,{"qualifier","attribute","vla"})||
                       declaresEnumerator(bound)||runtime(bound))continue;
                    if(auto value=evaluate(bound); value && !negative(*value) && value->bits)
                        facts.knownArrayBounds[bound]=value->bits;
                }
            if (entry.kind == "static-assert") {
                for (auto part : entry.children) {
                    if (node(part).kind == "attribute") continue;
                    if (!declaresEnumerator(part)) if (auto value = evaluate(part))
                        facts.constantTruth[part] = value->bits != 0;
                    break;
                }
            }
            if (walkScoped(id)) continue;
            const auto &children = entry.children;
            pending.insert(pending.end(), children.rbegin(), children.rend());
        }
    }
};
} // namespace

void sh_semantic_control(const Tree &tree, const SemanticReport &report, SemanticFacts &facts) {
    if (tree.root != SH_NONE) Control(tree, report, facts).walk(tree.root);
}
