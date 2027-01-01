#include "semantic.hpp"
#include "tokens.hpp"

#include <bit>
#include <limits>
#include <optional>
#include <tuple>

namespace {
enum class Form { unknown, noValue, integer, floating, record, enumeration, nullptrType,
                  pointer, array, function };
enum Qualifier { constant = 1, volatileType = 2, restricted = 4, atomic = 8 };
enum Storage { automatic = 1, compileTime = 2, external = 4, reg = 8, internal = 16,
               thread = 32, alias = 64 };

struct Record;
struct Type;
using Ty = const Type *;
struct Type {
    Form form;
    string_view name;
    string tag;
    Record *record = nullptr;
    Ty inner = nullptr;
    unsigned qualifiers = 0;
    std::optional<uint64_t> size; // Literal array bound or _BitInt width, when known.
    bool bounded = false;
    sh_id arrayBound = SH_NONE;
    vector<Ty> parameters;
    bool variadic = false;
    sh_id nominalOrigin = SH_NONE;

    explicit Type(Form kind, string_view spelling = {}, Ty innerType = nullptr)
        : form(kind), name(spelling), inner(innerType) {}
};

struct Member {
    Ty type;
    bool bitField;
    sh_id width = SH_NONE;
    string name;
    sh_id origin = SH_NONE;
    std::optional<size_t> explicitAlignment{0};
};

struct Record {
    std::map<string, Member> members;
    std::set<string> memberNames; // includes promoted anonymous-record members
    vector<string> memberOrder;
    bool complete = false;
    bool opaqueMembers = false;
    bool constMember = false;
    vector<sh_id> flexibleMembers;
    vector<sh_id> memberIds;
    vector<Member> orderedMembers;
    sh_c23_layout layout{};
    vector<size_t> offsets;
};

const Type unknown{Form::unknown}, integer{Form::integer}, floating{Form::floating},
    boolean{Form::integer, "bool"}, characterType{Form::integer, "char"},
    nullType{Form::nullptrType, "nullptr_t"};

const Type integerTypes[] = {
    Type(Form::integer, "int"), Type(Form::integer, "unsigned int"),
    Type(Form::integer, "long"), Type(Form::integer, "unsigned long"),
    Type(Form::integer, "long long"), Type(Form::integer, "unsigned long long"),
};


enum class Null { no, maybe, yes };
enum class Lvalue { unknown, no, yes };
struct Value {
    Ty type = &unknown;
    Null null = Null::maybe;
    Lvalue lvalue = Lvalue::unknown;
    bool bitField = false;
};

unsigned qualifier(string_view name) {
    if (one(name, {"const", "__const"})) return constant;
    if (one(name, {"volatile", "__volatile__"})) return volatileType;
    if (one(name, {"restrict", "__restrict", "__restrict__"})) return restricted;
    if (name == "_Atomic") return atomic;
    return 0;
}

unsigned storage(string_view name) {
    if (name == "auto") return automatic;
    if (name == "constexpr") return compileTime;
    if (name == "extern") return external;
    if (name == "register") return reg;
    if (name == "static") return internal;
    if (one(name, {"thread_local", "_Thread_local"})) return thread;
    if (name == "typedef") return alias;
    return 0;
}

bool arithmetic(Ty type) {
    return type->form == Form::integer || type->form == Form::floating ||
           type->form == Form::enumeration;
}
bool integerType(Ty type) {
    return type->form == Form::integer || type->form == Form::enumeration;
}

bool scalar(Ty type) {
    return arithmetic(type) || type->form == Form::pointer || type->form == Form::nullptrType;
}

// Shiba30 uses host C integer widths. Leave enum, extended and bit-precise
// promotions unresolved when this table cannot establish their result.

bool floatingLiteral(string_view text) {
    auto exp = text.starts_with("0x") || text.starts_with("0X") ? "pP" : "eE";
    return text.find('.') != string_view::npos || text.find_first_of(exp) != string_view::npos;
}

struct IntegerLiteral {
    uint64_t magnitude;
    string_view suffix;
    bool decimal;
};

// The parser has already checked token syntax. A value larger than this
// model can represent remains unknown.
std::optional<IntegerLiteral> integerLiteral(string_view text) {
    if (text.empty() || floatingLiteral(text)) return {};
    unsigned base = text[0] == '0' ? 8 : 10;
    if (text.starts_with("0x") || text.starts_with("0X")) {
        base = 16;
        text.remove_prefix(2);
    } else if (text.starts_with("0b") || text.starts_with("0B")) {
        base = 2;
        text.remove_prefix(2);
    }
    uint64_t value = 0;
    size_t i = 0;
    for (; i < text.size(); ++i) {
        char c = text[i];
        if (c == '\'') continue;
        unsigned digit = c >= '0' && c <= '9' ? c - '0' :
                         c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                         c >= 'A' && c <= 'F' ? c - 'A' + 10 : base;
        if (digit >= base) break;
        if (value > (std::numeric_limits<uint64_t>::max() - digit) / base) return {};
        value = value * base + digit;
    }
    return IntegerLiteral{value, text.substr(i), base == 10};
}

unsigned qualifications(Ty type) {
    while (type->form == Form::array) type = type->inner;
    return type->qualifiers;
}

bool constObject(Ty type) {
    while (type->form == Form::array) type = type->inner;
    return (type->qualifiers & constant) ||
           (type->record && !(type->qualifiers & atomic) && type->record->constMember);
}

bool incompatible(Ty left, Ty right, bool ignoreQualifiers = false, unsigned depth = 0) {
    if (left == right || left->form == Form::unknown || right->form == Form::unknown ||
        depth == 128)
        return false;
    if (!ignoreQualifiers && qualifications(left) != qualifications(right)) return true;
    // An enum can be compatible with an implementation-selected integer type.
    if ((left->form == Form::enumeration && right->form == Form::integer) ||
        (left->form == Form::integer && right->form == Form::enumeration))
        return false;
    if (left->form != right->form) return true;
    if (left->form == Form::pointer)
        return incompatible(left->inner, right->inner, false, depth + 1);
    if (left->form == Form::array)
        return (left->size && right->size && left->size != right->size) ||
               incompatible(left->inner, right->inner, ignoreQualifiers, depth + 1);
    if (left->form == Form::function) {
        if (left->variadic != right->variadic || left->parameters.size() != right->parameters.size() ||
            incompatible(left->inner, right->inner, false, depth + 1))
            return true;
        for (size_t i = 0; i < left->parameters.size(); ++i)
            if (incompatible(left->parameters[i], right->parameters[i], true, depth + 1))
                return true;
        return false;
    }
    return (!left->tag.empty() && !right->tag.empty() && left->tag != right->tag) ||
           (!left->name.empty() && !right->name.empty() && left->name != right->name) ||
           (left->size && right->size && left->size != right->size);
}

enum class SymbolKind { ordinary, typedefName, enumerator };
enum class Linkage { none, internal, external };
struct Symbol {
    Ty type;
    SymbolKind kind;
    bool local = false;  // Identifier with no linkage.
    bool definition = false;
    Linkage linkage = Linkage::none;
    bool threadLocal = false;
    bool constantExpression = false;
    sh_id declarationId = SH_NONE;
    Ty enumeration = nullptr;
};
struct Scope {
    std::map<string, Symbol> symbols;
    std::map<string, Ty> tags;
};

struct Specifiers {
    Ty type = &unknown;
    unsigned storage = 0;
    bool inferred = false;
    unsigned qualifiers = 0;
};

struct Derivation {
    sh_id origin;
    Type type;
};

struct UnfinishedDefinition {
    string name;
    size_t scope;
};

struct NestingLimit {};
struct Nesting {
    size_t &depth;
    explicit Nesting(size_t &level) : depth(level) {
        if (depth == 384) throw NestingLimit{};
        ++depth;
    }
    ~Nesting() { --depth; }
};

class Types {
    const Tree &tree;
    const SemanticReport &report;
    const SemanticReport &warning;
    SemanticFacts &facts;
    vector<UnfinishedDefinition> unfinishedDefinitions;
    std::deque<Type> types;
    std::deque<Record> records;
    vector<Scope> scopes{{}};
    std::map<string, std::array<std::optional<Symbol>, 2>> linked;
    struct EnumDefinition {
        Ty underlying = nullptr;
        std::map<string, sh_id> members;
    };
    std::map<Ty, EnumDefinition> enums;
    std::map<sh_id, Ty> enumBases;
    std::set<sh_id> completeEnums;
    std::map<sh_id, Ty> nodeTypes;
    std::map<Ty, sh_c23_type_id> typeIds;
    Ty returnType = &unknown;
    size_t depth = 0;

    static uint64_t integerLimitFor(unsigned width, bool uns) {
        if (!width || width > 64) return UINT64_MAX;
        auto valueBits = width - !uns;
        return valueBits == 64 ? UINT64_MAX : (uint64_t(1) << valueBits) - 1;
    }
    uint64_t integerLimit(size_t i) const {
        unsigned width = i < 2 ? facts.target.int_bits : i < 4 ? facts.target.long_bits : facts.target.long_long_bits;
        return integerLimitFor(width, i % 2 != 0);
    }
size_t promotedIntegerIndex(Ty type) {
    if(type->form==Form::enumeration)
        if(auto it=enumBases.find(type->nominalOrigin);it!=enumBases.end())return promotedIntegerIndex(it->second);
    if (type->form == Form::integer) {
        for (size_t i = 0; i < std::size(integerTypes); ++i)
            if (type->name == integerTypes[i].name) return i;
        if (one(type->name, {"bool", "signed char", "short"})) return 0;
        if (type->name == "char")
            return integerLimitFor(facts.target.char_bits, !facts.target.char_is_signed) <= integerLimit(0) ? 0 : 1;
        if (type->name == "unsigned char")
            return integerLimitFor(facts.target.char_bits, true) <= integerLimit(0) ? 0 : 1;
        if (type->name == "unsigned short")
            return integerLimitFor(facts.target.short_bits, true) <= integerLimit(0) ? 0 : 1;
    }
    return std::size(integerTypes);
}

Ty promotedInteger(Ty type) {
    if (one(type->name, {"_BitInt", "unsigned _BitInt"})) return type;
    auto index = promotedIntegerIndex(type);
    return index == std::size(integerTypes) ? &integer : &integerTypes[index];
}

Ty commonArithmetic(Ty left, Ty right) {
    if (left->form == Form::floating || right->form == Form::floating) {
        if (left->form != Form::floating) return right;
        if (right->form != Form::floating || left->name == right->name) return left;
        for (const auto &family : {std::array<string_view, 3>{"float", "double", "long double"},
                                   std::array<string_view, 3>{"_Decimal32", "_Decimal64", "_Decimal128"}}) {
            auto a = std::find(family.begin(), family.end(), left->name);
            auto b = std::find(family.begin(), family.end(), right->name);
            if (a != family.end() && b != family.end()) return a > b ? left : right;
        }
        return &floating;
    }
    auto a = promotedIntegerIndex(left), b = promotedIntegerIndex(right);
    if (a > b) std::swap(a, b);
    if (b == std::size(integerTypes)) return &integer;
    // Signed and unsigned counterparts occupy adjacent slots.
    if (a % 2 && !(b % 2) && integerLimit(b) < integerLimit(a)) ++b;
    return &integerTypes[b];
}

    const Node &node(sh_id id) const { return tree.nodes[id]; }
    sh_id child(sh_id id, string_view kind) const {
        for (auto part : node(id).children)
            if (node(part).kind == kind) return part;
        return SH_NONE;
    }
    Ty save(Type type) {
        types.push_back(std::move(type));
        return &types.back();
    }
    Ty qualified(Ty type, unsigned qualifiers, unsigned depth = 0) {
        if (type->form == Form::unknown || type->form == Form::function ||
            qualifications(type) == qualifiers || depth == 128)
            return type;
        Type updated = *type;
        if (updated.form == Form::array)
            updated.inner = qualified(updated.inner, qualifiers, depth + 1);
        else
            updated.qualifiers = qualifiers;
        return save(std::move(updated));
    }
    bool implementationAttribute(sh_id id) const {
        for (auto part : node(id).children) {
            const auto &attr = node(part);
            if (attr.kind == "attribute" &&
                (attr.text.starts_with("__") || attr.text.find("::") != string::npos))
                return true;
        }
        return false;
    }
    const Symbol *lookup(string_view name) const {
        auto key = identifier_key(name);
        for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope) {
            auto found = scope->symbols.find(key);
            if (found != scope->symbols.end()) return &found->second;
        }
        return nullptr;
    }
    Ty retainArrayBounds(Ty previous, Ty type, unsigned depth = 0) {
        if (previous->form != type->form || !type->inner || depth == 128)
            return type;
        auto inner = retainArrayBounds(previous->inner, type->inner, depth + 1);
        bool addsBound = type->form == Form::array &&
                         ((!type->size && previous->size) || (!type->bounded && previous->bounded));
        if (inner == type->inner && !addsBound) return type;
        Type composite = *type;
        if (!composite.size) composite.size = previous->size;
        composite.bounded |= previous->bounded;
        composite.inner = inner;
        return save(std::move(composite));
    }
    Linkage linkage(sh_id id, Ty type, unsigned storage, bool global) const {
        if (global && (storage & (internal | compileTime))) return Linkage::internal;
        if ((storage & external) || type->form == Form::function) {
            if (const auto *visible = lookup(node(id).text);
                visible && visible->linkage != Linkage::none)
                return visible->linkage;
            return Linkage::external;
        }
        return global ? Linkage::external : Linkage::none;
    }

    void bindLinked(sh_id id, const string &key, Symbol symbol) {
        auto &declarations = linked[key];
        auto index = symbol.linkage == Linkage::internal ? 0u : 1u;
        auto &previous = declarations[index];
        if (!previous && declarations[1 - index]) {
            facts.incomplete = true;
            warning(id, "identifier '" + node(id).text + "' has both internal and external linkage");
        }
        if (previous) {
            if (previous->threadLocal != symbol.threadLocal)
                report(id, "thread_local must appear in every declaration of the same object");
            if (incompatible(previous->type, symbol.type)) {
                facts.incomplete = true;
                warning(id, "conflicting types across declarations of linked identifier '" +
                                node(id).text + "'");
            } else if (symbol.type->form == Form::unknown)
                symbol.type = previous->type;
            else
                symbol.type = retainArrayBounds(previous->type, symbol.type);
        }
        previous = symbol;
    }

    void recordType(sh_id id, Ty type) {
        nodeTypes[id] = type;
        auto layout = layoutOf(type);
        facts.c23Layouts[id] = layout;
        if (layout.has_alignment) facts.typeAlignments[id] = layout.alignment;
        else facts.typeAlignments.erase(id);
        if (type->form == Form::unknown) return;
        SemanticTypeFact fact;
        fact.readOnly = constObject(type);
        while (type->form == Form::pointer || type->form == Form::array || type->form == Form::function) {
            if (type->form == Form::pointer) ++fact.pointers;
            if (type->form == Form::array && !fact.extent && type->size && *type->size <= SIZE_MAX)
                fact.extent = static_cast<size_t>(*type->size);
            type = type->inner;
        }
        if (type->form == Form::unknown) return;
        fact.spelling = string(type->name);
        if (!type->tag.empty()) fact.spelling += (fact.spelling.empty() ? "enum " : " ") + type->tag;
        if (fact.spelling.empty()) return;
        fact.isUnsigned = type->name.starts_with("unsigned");
        facts.types.insert_or_assign(id, std::move(fact));
    }

    void bind(sh_id id, Symbol symbol, unsigned storageClasses = 0,
              sh_c23_definition definition = SH_C23_DECL_ONLY) {
        recordType(id, symbol.type);
        if (node(id).text.empty()) return;
        symbol.declarationId = id;
        facts.declarations.insert_or_assign(id, id);
        auto key = identifier_key(node(id).text);
        auto [found, inserted] = scopes.back().symbols.try_emplace(key, symbol);
        if (!inserted) {
            auto &previous = found->second;
            if (previous.kind == SymbolKind::enumerator && symbol.kind == SymbolKind::enumerator &&
                previous.enumeration && previous.enumeration == symbol.enumeration)
                return; // Same enum: the repeated definition is checked separately.
            if (previous.kind != symbol.kind || previous.local || symbol.local ||
                (previous.definition && symbol.definition)) {
                report(id, "conflicting declaration of identifier");
            } else if (incompatible(previous.type, symbol.type)) {
                report(id, "conflicting types in redeclaration");
            } else {
                symbol.type = retainArrayBounds(previous.type, symbol.type);
            }
            // Do not retain earlier type facts when a later declaration is opaque.
            symbol.definition |= previous.definition;
            previous = symbol;
        }
        if (symbol.linkage != Linkage::none) bindLinked(id, key, symbol);
        recordType(id, symbol.type);
        facts.c23Declarations[id] = {SH_C23_TYPE_NONE,
            static_cast<sh_c23_linkage>(symbol.linkage), storageClasses, definition,
            symbol.kind == SymbolKind::typedefName, symbol.kind == SymbolKind::enumerator};
    }

    void checkQualifiers(Ty type, unsigned quals, sh_id id) {
        if (!quals || type->form == Form::unknown) return;
        if ((quals & atomic) && (type->form == Form::array || type->form == Form::function))
            report(id, "_Atomic qualifier cannot qualify an array or function type");
        if (quals & restricted) {
            auto element = type;
            while (element->form == Form::array) element = element->inner;
            // The library declarations use restrict-qualified void pointers.
            if (element->form != Form::unknown &&
                (element->form != Form::pointer || element->inner->form == Form::function))
                report(id, "restrict requires a pointer to an object type");
        }
    }

    Ty aggregateType(sh_id id, const Node &spec, bool declaresHere) {
        auto form = spec.kind == "enum" ? Form::enumeration : Form::record;
        string_view kind = form == Form::record ? string_view(spec.kind) : string_view{};
        auto tag = identifier_key(spec.text);
        if (!tag.empty()) {
            for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope) {
                if (auto found = scope->tags.find(tag); found != scope->tags.end()) {
                    Ty visible = found->second;
                    if (visible->form != form || visible->name != kind) {
                        report(id, "tag previously declared as a different kind");
                        return &unknown;
                    }
                    return visible;
                }
                if (declaresHere) break;
            }
        }
        Type type(form, kind);
        type.nominalOrigin = id;
        type.tag = std::move(tag);
        if (form == Form::record) type.record = &records.emplace_back();
        Ty result = save(std::move(type));
        if (!result->tag.empty())
            scopes.back().tags.emplace(result->tag, result);
        return result;
    }

    Ty aggregateSpecifier(sh_id id, bool tagOnly) {
        Nesting guard(depth);
        const auto &spec = node(id);
        // An empty extension definition has no AST body to distinguish it
        // from a bare tag reference, so it does not establish completeness.
        bool hasContent = std::any_of(spec.children.begin(), spec.children.end(), [&](sh_id part) {
            return node(part).kind != "attribute";
        });
        const bool enumeration = spec.kind == "enum";
        Ty type = aggregateType(id, spec, hasContent || (tagOnly && !enumeration));
        Record definition;
        definition.opaqueMembers = implementationAttribute(id);
        std::map<string, sh_id> enumMembers;
        Ty underlyingType = nullptr;
        for (auto part : spec.children) {
            const auto &kind = node(part).kind;
            if (enumeration && kind == "specifiers") {
                Ty underlying = specifiers(part).type;
                underlyingType = underlying;
                if(type->form==Form::enumeration && underlying->form==Form::integer) {
                    enumBases[type->nominalOrigin]=underlying;
                    completeEnums.insert(type->nominalOrigin);
                }
                if (underlying->form != Form::unknown &&
                    (underlying->form != Form::integer || underlying->size ||
                     one(underlying->name, {"_BitInt", "unsigned _BitInt"})))
                    report(part, "enum underlying type must be a non-bit-precise integer type");
            } else if (enumeration && kind == "enumerator") {
                auto name = identifier_key(node(part).text);
                if (!enumMembers.emplace(name, part).second)
                    report(part, "duplicate enumerator '" + node(part).text + "'");
                for (auto operand : node(part).children) visit(operand);
                Symbol symbol{underlyingType && type->form==Form::enumeration ? type : &unknown,
                              SymbolKind::enumerator, true};
                symbol.enumeration = type->form == Form::enumeration ? type : nullptr;
                bind(part, symbol);
            } else if (!enumeration && kind == "declaration") {
                declaration(part, &definition);
            } else {
                if (!enumeration && !one(kind, {"attribute", "static-assert"}) &&
                    (kind != "empty-declaration" || implementationAttribute(part)))
                    definition.opaqueMembers = true;
                visit(part);
            }
        }
        if (!enumeration && !definition.opaqueMembers) {
            for (auto member : definition.flexibleMembers) {
                if (spec.kind != "struct" || definition.memberOrder.size() < 2 ||
                    definition.memberIds.empty() || definition.memberIds.back() != member)
                    report(member, "flexible array member requires a structure with another named member and must be last");
            }
        }
        // The tag is visible within its definition. C23 permits a repeated
        // complete definition only when it describes the same type. Compare
        // ordered fields and bit-field widths rather than silently accepting
        // a second, incompatible body.
        if (type->record && hasContent) {
            if (!type->record->complete) {
                definition.complete = true;
                *type->record = std::move(definition);
                layoutRecord(*type->record, spec.kind == "union");
            } else {
                const auto& prior = *type->record;
                if (prior.opaqueMembers || definition.opaqueMembers) {
                    facts.incomplete = true;
                } else if (prior.memberOrder != definition.memberOrder ||
                           prior.orderedMembers.size() != definition.orderedMembers.size()) {
                    report(id, "incompatible redefinition of structure or union tag");
                } else {
                    for (size_t i = 0; i < definition.orderedMembers.size(); ++i) {
                        auto a = prior.orderedMembers[i], b = definition.orderedMembers[i];
                        if (a.name != b.name || a.bitField != b.bitField || incompatible(a.type, b.type) ||
                            (a.type->form == Form::record && b.type->form == Form::record &&
                             a.type->tag.empty() && b.type->tag.empty() && a.type->record != b.type->record)) {
                            report(id, "incompatible redefinition of structure or union tag");
                        } else if (a.type->form == Form::unknown || b.type->form == Form::unknown ||
                                   (a.type->form == Form::record && b.type->form == Form::record &&
                                    a.type->record != b.type->record)) {
                            facts.incomplete = true;
                        } else if (a.bitField) {
                            if (a.width != SH_NONE && b.width != SH_NONE)
                                facts.repeatedBitfieldWidths.emplace_back(a.width, b.width);
                            else facts.incomplete = true;
                        }
                    }
                }
            }
        }
        if (enumeration && type->form == Form::enumeration) {
            auto& previous = enums[type];
            if (underlyingType && previous.underlying &&
                incompatible(underlyingType, previous.underlying))
                report(id, "incompatible enum underlying type in redeclaration");
            if ((underlyingType && !previous.underlying && !previous.members.empty()) ||
                (!underlyingType && previous.underlying && !enumMembers.empty()))
                report(id, "enum redeclaration disagrees on fixed underlying type");
            if (underlyingType) {
                previous.underlying = underlyingType;
                enumBases[type->nominalOrigin] = underlyingType;
                completeEnums.insert(type->nominalOrigin);
            }
            if (!enumMembers.empty()) completeEnums.insert(type->nominalOrigin);
            if (!enumMembers.empty()) {
                if (!previous.members.empty()) {
                    if (previous.members.size() != enumMembers.size())
                        report(id, "incompatible enum redefinition");
                    for (const auto& [name, member] : enumMembers) {
                        auto old = previous.members.find(name);
                        if (old == previous.members.end()) report(member, "incompatible enum redefinition");
                        else facts.repeatedEnumeratorValues.emplace_back(old->second, member);
                    }
                } else previous.members = std::move(enumMembers);
            }
        }
        recordType(id, type);
        return type;
    }

    Ty primarySpecifier(sh_id id, string_view sign, unsigned longs, bool complex, bool tagOnly = false) {
        const auto &spec = node(id);
        string_view word = spec.text;
        if (one(spec.kind, {"struct", "union", "enum"})) return aggregateSpecifier(id, tagOnly);
        if (word == "char")
            return sign.empty() ? &characterType : save(Type(Form::integer,
                sign == "signed" ? "signed char" : "unsigned char"));
        if (word == "short")
            return save(Type(Form::integer, sign == "unsigned" ? "unsigned short" : "short"));
        if (word == "bool" || word == "_Bool") return &boolean;
        if (word == "void") return save(Type(Form::noValue, "void"));
        if (word == "float")
            return save(Type(Form::floating, complex ? "float _Complex" : "float"));
        if (word == "double") {
            if (longs)
                return save(Type(Form::floating, complex ? "long double _Complex" : "long double"));
            return save(Type(Form::floating, complex ? "double _Complex" : "double"));
        }
        if (one(word, {"_Decimal32", "_Decimal64", "_Decimal128"}))
            return save(Type(Form::floating, word));
        if (word == "_BitInt" && spec.children.size() == 1) {
            auto width = spec.children[0];
            visit(width);
            Type type(Form::integer, sign == "unsigned" ? "unsigned _BitInt" : "_BitInt");
            type.size = literalSize(width);
            return save(std::move(type));
        }
        if (spec.children.size() == 1) {
            auto operand = visit(spec.children[0]);
            Ty type = operand.type;
            if (one(word, {"typeof", "typeof_unqual", "__typeof__"})) {
                if (operand.bitField) report(id, "typeof cannot be applied to a bit-field");
                return word == "typeof_unqual" ? qualified(type, 0) : type;
            }
            if (word == "_Atomic") {
                if (type->form == Form::array || type->form == Form::function || qualifications(type)) {
                    report(id, "_Atomic type specifier requires an unqualified non-array, non-function type");
                    return &unknown;
                }
                return qualified(type, atomic);
            }
        }
        const auto *symbol = lookup(word);
        return symbol && symbol->kind == SymbolKind::typedefName ? symbol->type : &unknown;
    }

    Specifiers specifiers(sh_id id, bool tagOnly = false) {
        if (id == SH_NONE) return {};
        sh_id primary = SH_NONE;
        string_view sign;
        unsigned longs = 0, quals = 0, storageClasses = 0;
        bool hasInt = false, complex = false, invalid = false, opaque = implementationAttribute(id);
        bool duplicateStorage = false;
        for (auto part : node(id).children) {
            const auto &spec = node(part);
            if (spec.kind == "attribute") continue;
            string_view word = spec.text;
            if (unsigned which = storage(word); spec.kind == "specifier" && which) {
                duplicateStorage |= (storageClasses & which) != 0;
                storageClasses |= which;
            } else if (unsigned which = qualifier(word); spec.kind == "specifier" && which &&
                       spec.children.empty()) {
                quals |= which;
            } else if (spec.kind == "specifier" &&
                       one(word, {"inline", "__inline", "__inline__", "_Noreturn",
                                  "alignas", "_Alignas", "__extension__"})) {
                continue;
            } else if (spec.kind != "specifier") {
                if (primary == SH_NONE) primary = part;
                else invalid = true;
            } else if (word == "signed" || word == "unsigned") {
                invalid |= !sign.empty();
                sign = word;
            } else if (word == "long") {
                ++longs;
            } else if (word == "int") {
                invalid |= hasInt;
                hasInt = true;
            } else if (word == "_Complex") {
                invalid |= complex;
                complex = true;
            } else if (one(word, {"__int128", "__builtin_va_list", "_Float16", "_Float32", "_Float64",
                                  "_Float128", "_Float32x", "_Float64x", "_Float128x"})) {
                opaque = true;
            } else if (primary == SH_NONE) {
                primary = part;
            } else {
                invalid = true;
            }
        }

        unsigned classes = storageClasses & ~automatic;
        if (duplicateStorage || ((classes & (classes - 1)) &&
            classes != (thread | internal) && classes != (thread | external) &&
            classes != (compileTime | reg) && classes != (compileTime | internal)) ||
            ((storageClasses & automatic) && (classes & alias)))
            report(id, "incompatible storage-class specifiers");

        // C23 6.7.3.1 lists unordered multisets of type specifiers. Check
        // modifiers separately from the one primary specifier, when present.
        Ty type = &unknown;
        bool inferred = primary == SH_NONE && !longs && !hasInt && sign.empty() && !complex &&
                        (storageClasses & automatic) && !opaque;
        if (primary == SH_NONE) {
            invalid |= complex || longs > 2;
            if (!inferred) {
                if (!invalid) type = &integerTypes[2 * longs + (sign == "unsigned")];
            }
        } else {
            const auto &spec = node(primary);
            string_view word = spec.kind == "specifier" ? string_view(spec.text) : string_view{};
            if (word == "float" || word == "double")
                invalid |= hasInt || !sign.empty() || longs > (word == "double" ? 1u : 0u);
            else if (word == "short" || word == "char" || word == "_BitInt")
                invalid |= longs || complex || (hasInt && word != "short");
            else
                invalid |= longs || complex || hasInt || !sign.empty();
        }
        for (auto part : node(id).children) {
            const auto &spec = node(part);
            if (part == primary)
                type = primarySpecifier(part, sign, longs, complex, tagOnly);
            else if (spec.kind == "specifier" && one(spec.text, {"alignas", "_Alignas"}))
                for (auto arg : spec.children) visit(arg);
            else if (!spec.children.empty())
                primarySpecifier(part, {}, 0, false);
        }
        if (invalid && !opaque) report(id, "incompatible type specifiers");
        if (invalid || opaque) return {&unknown, storageClasses, inferred, quals};
        checkQualifiers(type, quals, id);
        return {qualified(type, qualifications(type) | quals), storageClasses, inferred, quals};
    }

    std::optional<uint64_t> literalSize(sh_id id) const {
        while (node(id).kind == "group" && node(id).children.size() == 1)
            id = node(id).children[0];
        if (node(id).kind == "number")
            if (auto literal = integerLiteral(node(id).text)) return literal->magnitude;
        return {};
    }

    std::optional<uint64_t> ordinaryStringSize(const Node &literal) const {
        if(literal.kind!="string-literal")return {};
        uint64_t count=1; // one terminator after concatenation
        for(auto part:literal.children) {
            string_view text=node(part).text;
            if(text.size()<2||!text.starts_with("\"")||!text.ends_with("\""))return {};
            text=text.substr(1,text.size()-2);
            size_t i=0;
            while(i<text.size()) {
                auto c=static_cast<unsigned char>(text[i++]);
                if(c>=128)return {};
                if(c=='\\') {
                    if(i==text.size())return {};
                    const char escape=text[i++];
                    if(escape=='x') {
                        const auto first=i;
                        while(i<text.size()&&string_view("0123456789abcdefABCDEF").find(text[i])!=string_view::npos)++i;
                        if(i==first)return {};
                    }else if(escape>='0'&&escape<='7') {
                        for(unsigned k=1;k<3&&i<text.size()&&text[i]>='0'&&text[i]<='7';++k)++i;
                    }else if(string_view("'?\"\\abfnrtv").find(escape)==string_view::npos)return {};
                }
                if(count==UINT64_MAX)return {};
                ++count;
            }
        }
        return count;
    }

    std::optional<uint64_t> inferredArraySize(Ty element, sh_id initializer) const {
        const auto &init=node(initializer);
        bool chars=element->form==Form::integer && one(element->name,{"char","signed char","unsigned char"});
        if(chars && init.kind=="string-literal")return ordinaryStringSize(init);
        if(init.kind!="initializer")return {};
        if(chars && init.children.size()==1 && node(init.children.front()).children.size()==1)
            if(auto n=ordinaryStringSize(node(node(init.children.front()).children.front())))return n;
        // A scalar element consumes exactly one array slot. Nested aggregate
        // brace elision needs a subobject cursor and is not inferred here.
        if(!scalar(element)||init.children.empty())return {};
        uint64_t next=0,extent=0;
        for(auto item:init.children) {
            const auto &parts=node(item).children;
            if(parts.size()==2) {
                const auto &index=node(parts.front());
                if(index.kind!="index"||index.children.size()!=1)return {};
                auto value=literalSize(index.children.front());
                if(!value)return {};
                next=*value;
            }else if(parts.size()!=1)return {};
            if(next==UINT64_MAX)return {};
            extent=std::max(extent,++next);
        }
        return extent;
    }

    Type parameterList(sh_id id, Scope *bodyScope) {
        Type function(Form::function);
        scopes.emplace_back();
        const auto &parts = node(id).children;
        size_t count = std::count_if(parts.begin(), parts.end(), [&](sh_id part) {
            return node(part).kind == "parameter" || node(part).kind == "variadic";
        });
        for (auto part : parts) {
            if (node(part).kind == "variadic") {
                function.variadic = true;
                continue;
            }
            if (node(part).kind != "parameter") continue;
            auto specs = child(part, "specifiers");
            auto spec = specifiers(specs);
            if (spec.storage & ~reg) report(part, "only register is permitted on a parameter");
            auto decl = child(part, "declarator");
            Ty type = declarator(decl, spec.type, !bodyScope);
            if (implementationAttribute(part)) type = &unknown;
            alignment(part, specs, type, true);
            if (type->form == Form::noValue) {
                if (count == 1 && decl == SH_NONE && !spec.storage && !type->qualifiers) {
                    recordType(part, type);
                    continue;
                }
                report(part, "void must be the sole, unnamed parameter");
                type = &unknown;
            }
            if (type->form == Form::array) {
                auto outer = firstDerived(decl);
                Type pointer(Form::pointer, {}, type->inner);
                if (outer != SH_NONE && node(outer).kind == "array") {
                    for (auto q : node(outer).children)
                        if (node(q).kind == "qualifier") pointer.qualifiers |= qualifier(node(q).text);
                    checkQualifiers(&pointer, pointer.qualifiers, outer);
                }
                type = save(std::move(pointer));
            } else if (type->form == Form::function) {
                type = save(Type(Form::pointer, {}, type));
            }
            bind(part, {type, SymbolKind::ordinary, true}, spec.storage,
                 bodyScope ? SH_C23_DECL_DEFINITION : SH_C23_DECL_ONLY);
            function.parameters.push_back(type);
        }
        if (bodyScope) *bodyScope = std::move(scopes.back());
        scopes.pop_back();
        if (implementationAttribute(id)) return Type(Form::unknown);
        return function;
    }

    sh_id firstDerived(sh_id id) {
        if (id == SH_NONE) return SH_NONE;
        Nesting guard(depth);
        sh_id pointer = SH_NONE;
        for (auto part : node(id).children) {
            const auto &kind = node(part).kind;
            if (kind == "declarator") {
                if (auto inner = firstDerived(part); inner != SH_NONE) return inner;
            } else if (kind == "array" || kind == "parameters") {
                return part;
            } else if (kind == "pointer") {
                pointer = part;
            }
        }
        return pointer;
    }

    Type arrayLayer(sh_id id, bool allowStar) {
        Type array(Form::array);
        for (auto bound : node(id).children) {
            const auto &kind = node(bound).kind;
            if (kind == "qualifier" || kind == "attribute") continue;
            array.bounded = true;
            array.arrayBound = bound;
            if (kind == "vla") {
                if (!allowStar) report(bound, "[*] requires a function prototype parameter");
                continue;
            }
            Ty size = visit(bound).type;
            if (size->form != Form::unknown && size->form != Form::integer &&
                size->form != Form::enumeration)
                report(bound, "array bound must have integer type");
            if(integerBits(size).first)array.size = literalSize(bound);
        }
        return implementationAttribute(id) ? Type(Form::unknown) : array;
    }

    void readDeclarator(sh_id id, vector<Derivation> &layers, bool allowStar,
                        sh_id functionParams, Scope *bodyScope) {
        Nesting guard(depth);
        const auto &parts = node(id).children;
        if (implementationAttribute(id)) layers.push_back({id, Type(Form::unknown)});
        // Visit operands in source order: an earlier array bound can declare
        // an enumeration constant used in a later bound in the same scope.
        // Collect type layers in order from the name towards the base type.
        for (auto part : parts) {
            const auto &kind = node(part).kind;
            if (kind == "declarator")
                readDeclarator(part, layers, allowStar, functionParams, bodyScope);
            else if (kind == "parameters")
                layers.push_back({part, parameterList(part, part == functionParams ? bodyScope : nullptr)});
            else if (kind == "array")
                layers.push_back({part, arrayLayer(part, allowStar)});
        }
        for (auto part = parts.rbegin(); part != parts.rend(); ++part) {
            if (node(*part).kind != "pointer") continue;
            Type pointer(implementationAttribute(*part) ? Form::unknown : Form::pointer);
            for (auto q : node(*part).children)
                if (node(q).kind == "qualifier") pointer.qualifiers |= qualifier(node(q).text);
            layers.push_back({*part, std::move(pointer)});
        }
    }

    Ty declarator(sh_id id, Ty base, bool allowStar = false, sh_id functionParams = SH_NONE,
                  Scope *bodyScope = nullptr) {
        if (id == SH_NONE) return base;
        vector<Derivation> layers;
        readDeclarator(id, layers, allowStar, functionParams, bodyScope);
        for (auto layer = layers.rbegin(); layer != layers.rend(); ++layer) {
            auto &type = layer->type;
            type.inner = base;
            if (type.form == Form::function) {
                if (base->form == Form::function || base->form == Form::array) {
                    report(layer->origin, "function cannot return an array or function type");
                    type.inner = &unknown;
                } else {
                    type.inner = qualified(base, 0);
                }
            } else if (type.form == Form::array) {
                if (base->form == Form::noValue || base->form == Form::function ||
                    (base->form == Form::array && !base->bounded) ||
                    (base->form == Form::record && base->record && !base->record->complete))
                    report(layer->origin, "array element type cannot be incomplete or a function type");
            } else if (type.form == Form::pointer) {
                checkQualifiers(&type, type.qualifiers, layer->origin);
            }
            base = type.form == Form::unknown ? &unknown : save(std::move(type));
        }
        return base;
    }

    Ty converted(Ty type) {
        if (type->form == Form::array) return save(Type(Form::pointer, {}, type->inner));
        if (type->form == Form::function) return save(Type(Form::pointer, {}, type));
        return qualified(type, 0);
    }

    Ty expressionType(Value value) {
        return value.bitField ? &integer : converted(value.type);
    }

    Ty literalType(const IntegerLiteral &literal) {
        auto suffix = literal.suffix;
        bool uns = suffix.find_first_of("uU") != string_view::npos;
        if (suffix.starts_with("u") || suffix.starts_with("U")) suffix.remove_prefix(1);
        else if (uns) suffix.remove_suffix(1);
        if (one(suffix, {"wb", "WB"})) {
            Type type(Form::integer, uns ? "unsigned _BitInt" : "_BitInt");
            type.size = std::max(uns ? 1u : 2u,
                                 unsigned(std::bit_width(literal.magnitude)) + !uns);
            return save(std::move(type));
        }
        for (size_t i = 2 * suffix.size(); i < std::size(integerTypes); ++i) {
            bool candidateUnsigned = i % 2 != 0;
            if ((uns ? candidateUnsigned : !literal.decimal || !candidateUnsigned) &&
                literal.magnitude <= integerLimit(i))
                return &integerTypes[i];
        }
        return &integer;
    }

    Ty floatingType(string_view text) {
        static const Type types[] = {
            Type(Form::floating, "float"), Type(Form::floating, "double"),
            Type(Form::floating, "long double"), Type(Form::floating, "_Decimal32"),
            Type(Form::floating, "_Decimal64"), Type(Form::floating, "_Decimal128"),
        };
        if (text.ends_with("df") || text.ends_with("DF")) return &types[3];
        if (text.ends_with("dd") || text.ends_with("DD")) return &types[4];
        if (text.ends_with("dl") || text.ends_with("DL")) return &types[5];
        if (text.ends_with("f") || text.ends_with("F")) return &types[0];
        if (text.ends_with("l") || text.ends_with("L")) return &types[2];
        return &types[1];
    }

    Value visitUnderspecifiedInitializer(sh_id binding, sh_id initializer, Ty type) {
        unfinishedDefinitions.push_back({identifier_key(node(binding).text), scopes.size() - 1});
        auto value = initialize(type, initializer);
        unfinishedDefinitions.pop_back();
        return value;
    }

    void checkInitializerReference(sh_id id) {
        if (unfinishedDefinitions.empty()) return;
        auto key = identifier_key(node(id).text);
        for (auto definition = unfinishedDefinitions.rbegin();
             definition != unfinishedDefinitions.rend(); ++definition) {
            if (definition->name != key) continue;
            // A prototype or another nested scope in the initializer can
            // introduce its own identifier with the same spelling.
            for (size_t scope = scopes.size(); scope > definition->scope + 1; --scope)
                if (scopes[scope - 1].symbols.contains(key)) return;
            report(id, "reference to underspecified identifier in its initializer");
            return;
        }
    }

    // The types need not be compatible to allow assignment conversions.
    // A possible integer null pointer constant is left to constant-expression analysis.
    bool unassignable(Ty destination, Value value) {
        Ty source = converted(value.type);
        if (source->form == Form::unknown || destination->form == Form::unknown) return false;
        if (arithmetic(destination)) {
            if (arithmetic(source)) return false;
            return destination->name != "bool" ||
                   (source->form != Form::pointer && source->form != Form::nullptrType);
        }
        if (destination->form == Form::nullptrType)
            return source->form != Form::nullptrType && value.null == Null::no;
        if (destination->form != Form::pointer)
            return incompatible(destination, source, true);
        if (source->form == Form::nullptrType || value.null == Null::yes) return false;
        if (source->form != Form::pointer)
            return value.null == Null::no || !arithmetic(source);
        auto left = destination->inner;
        auto right = source->inner;
        if (left->form == Form::unknown || right->form == Form::unknown || value.null == Null::maybe)
            return false;
        if (qualifications(right) & ~qualifications(left)) return true;
        if (left->form == Form::noValue && right->form != Form::function) return false;
        if (right->form == Form::noValue && left->form != Form::function) return false;
        return incompatible(left, right, true);
    }

    bool incomplete(Ty type) {
        return type->form == Form::noValue ||
               (type->form == Form::record && type->record && !type->record->complete) ||
               (type->form == Form::array && !type->bounded);
    }

    // Validate known array bounds and member designators. Brace elision across
    // nested aggregates needs a full subobject cursor; when that is ambiguous,
    // keep visiting expressions and checking explicit designators.
    Value initialize(Ty type, sh_id id) {
        if (node(id).kind != "initializer") {
            if(type->form==Form::array && type->size &&
               one(type->inner->name,{"char","signed char","unsigned char"}))
                if(auto n=ordinaryStringSize(node(id));n&&*n-1>*type->size)
                    report(id,"character array is too small for its string initializer");
            return visit(id);
        }
        Nesting guard(depth);
        const auto &items = node(id).children;
        if (scalar(type) && items.size() > 1) report(id, "excess elements in scalar initializer");
        // A character array may be initialized by a string in optional braces.
        if (type->form == Form::array && type->inner->form == Form::integer &&
            one(type->inner->name, {"char", "signed char", "unsigned char"}) &&
            items.size() == 1 && node(items.front()).children.size() == 1) {
            auto expr = node(items.front()).children.front();
            if (node(expr).kind == "string-literal") {
                if(auto n=ordinaryStringSize(node(expr));n&&type->size&&*n-1>*type->size)
                    report(expr,"character array is too small for its string initializer");
                visit(expr);
                return {};
            }
        }
        std::optional<uint64_t> next = 0;
        for (auto item : node(id).children) {
            const auto &parts = node(item).children;
            if (parts.empty()) continue;
            Ty target = type;
            if (parts.size() > 1) {
                for (size_t i = 0; i + 1 < parts.size(); ++i) {
                    const auto &designator = node(parts[i]);
                    if (designator.kind == "index" && designator.children.size() == 1) {
                        auto index = designator.children[0];
                        auto value = visit(index);
                        if (value.type->form != Form::unknown && !integerType(value.type))
                            report(index, "array designator requires an integer index");
                        auto bound = literalSize(index);
                        const auto &indexNode = node(index);
                        if (indexNode.kind == "unary" && indexNode.text == "-" &&
                            indexNode.children.size() == 1 &&
                            !value.type->name.starts_with("unsigned")) {
                            auto magnitude = literalSize(indexNode.children.front());
                            if (magnitude && *magnitude)
                                report(index, "array designator cannot be negative");
                        }
                        if (target->form == Form::array) {
                            if (bound && target->size && *bound >= *target->size)
                                report(index, "array designator exceeds array bound");
                            target = target->inner;
                        } else {
                            if (target->form != Form::unknown)
                                report(parts[i], "array designator requires an array");
                            target = &unknown;
                        }
                        if (i == 0) next = bound;
                    } else if (designator.kind == "field") {
                        if (target->form == Form::record && target->record && target->record->complete) {
                            auto key = identifier_key(designator.text);
                            const auto &record = *target->record;
                            auto member = record.members.find(key);
                            if (member == record.members.end()) {
                                if (!record.opaqueMembers)
                                    report(parts[i], "initializer designates nonexistent member '" + designator.text + "'");
                                target = &unknown;
                            } else {
                                if (i == 0 && !record.opaqueMembers) {
                                    auto pos = std::find(record.memberOrder.begin(), record.memberOrder.end(), key);
                                    next = uint64_t(pos - record.memberOrder.begin());
                                }
                                target = member->second.type;
                            }
                        } else {
                            if (target->form != Form::unknown && target->form != Form::record)
                                report(parts[i], "member designator requires a structure or union");
                            target = &unknown;
                        }
                    }
                }
                if (parts.size() > 2) next.reset();
            } else if (type->form == Form::array) {
                if (next && type->size && *next >= *type->size)
                    report(item, "excess elements in array initializer");
                target = next ? type->inner : &unknown;
            } else if (type->form == Form::record) {
                if (next && type->record && type->record->complete && !type->record->opaqueMembers &&
                    *next < type->record->memberOrder.size())
                    target = type->record->members.at(type->record->memberOrder[*next]).type;
                else target = &unknown;
            }
            auto value = initialize(target, parts.back());
            if (node(parts.back()).kind != "initializer" &&
                target->form != Form::array && target->form != Form::record &&
                unassignable(target, value))
                report(parts.back(), "initializer has incompatible type");
            if ((target->form == Form::array || target->form == Form::record) &&
                node(parts.back()).kind != "initializer") next.reset();
            if (next && *next != UINT64_MAX) ++*next;
            else next.reset();
        }
        return {};
    }

    std::pair<unsigned, std::optional<bool>> integerBits(Ty t) const {
        if (t->form == Form::enumeration) {
            if (auto it=enumBases.find(t->nominalOrigin); it!=enumBases.end()) return integerBits(it->second);
            return {};
        }
        if (t->form != Form::integer) return {};
        const auto &p=facts.target;
        auto name=t->name;
        if(name=="bool")return {1,true};
        if(name=="char")return {p.char_bits,!p.char_is_signed};
        if(one(name, {"signed char","unsigned char"}))return {p.char_bits,name.starts_with("unsigned")};
        if(one(name, {"short","unsigned short"}))return {p.short_bits,name.starts_with("unsigned")};
        if(one(name, {"int","unsigned int"}))return {p.int_bits,name.starts_with("unsigned")};
        if(one(name, {"long","unsigned long"}))return {p.long_bits,name.starts_with("unsigned")};
        if(one(name, {"long long","unsigned long long"}))return {p.long_long_bits,name.starts_with("unsigned")};
        if(one(name, {"_BitInt","unsigned _BitInt"}) && t->size && *t->size<=4096)
            return {static_cast<unsigned>(*t->size),name.starts_with("unsigned")};
        return {};
    }
    static bool addSize(size_t a, size_t b, size_t &result) {
        if (a>SIZE_MAX-b) return false;
        result=a+b;return true;
    }
    static bool roundSize(size_t value,size_t alignment,size_t &result) {
        if(!alignment || (alignment & (alignment-1)))return false;
        const auto rem=value%alignment;
        return addSize(value,rem?alignment-rem:0,result);
    }
    bool representableSize(size_t value) const {
        unsigned bits=facts.representations.size_t_rank==SH_C23_SIZE_T_UINT?facts.target.int_bits:
            facts.representations.size_t_rank==SH_C23_SIZE_T_ULONG?facts.target.long_bits:
            facts.representations.size_t_rank==SH_C23_SIZE_T_ULLONG?facts.target.long_long_bits:0;
        return !bits || bits>=sizeof(size_t)*CHAR_BIT || value<=(size_t(1)<<bits)-1;
    }
    sh_c23_layout layoutOf(Ty t,unsigned depth=0) const {
        if(depth>=128 || t->qualifiers & atomic)return {};
        if(t->form==Form::array) {
            auto out=layoutOf(t->inner,depth+1);
            if(!out.has_size||!t->size||!*t->size||*t->size>SIZE_MAX||
               out.size>SIZE_MAX/static_cast<size_t>(*t->size)) {
                out.size=0;out.has_size=0;
            }else {
                out.size*=static_cast<size_t>(*t->size);
                if(!representableSize(out.size)){out.size=0;out.has_size=0;}
            }
            return out;
        }
        if(t->form==Form::record)return t->record?t->record->layout:sh_c23_layout{};
        if(t->form==Form::enumeration) {
            if(auto it=enumBases.find(t->nominalOrigin);it!=enumBases.end())return layoutOf(it->second,depth+1);
            return {};
        }
        const auto &a=facts.abiAlignments;
        const auto &r=facts.representations;
        size_t size=0, align=0;
        if(t->form==Form::pointer || t->form==Form::nullptrType) {
            bool fn=t->form==Form::pointer && t->inner->form==Form::function;
            size=fn?r.function_pointer_size:facts.target.pointer_bits/facts.target.char_bits;
            align=fn?a.function_pointer_alignment:a.data_pointer_alignment;
        }else if(t->form==Form::integer) {
            if(t->name=="bool"){size=r.bool_size;align=a.bool_alignment;}
            else if(one(t->name,{"char","signed char","unsigned char"})){size=1;align=1;}
            else if(one(t->name,{"short","unsigned short"})){size=facts.target.short_bits/facts.target.char_bits;align=a.short_alignment;}
            else if(one(t->name,{"int","unsigned int"})){size=facts.target.int_bits/facts.target.char_bits;align=a.int_alignment;}
            else if(one(t->name,{"long","unsigned long"})){size=facts.target.long_bits/facts.target.char_bits;align=a.long_alignment;}
            else if(one(t->name,{"long long","unsigned long long"})){size=facts.target.long_long_bits/facts.target.char_bits;align=a.long_long_alignment;}
        }else if(t->form==Form::floating) {
            if(t->name=="float"){size=r.float_size;align=a.float_alignment;}
            else if(t->name=="double"){size=r.double_size;align=a.double_alignment;}
            else if(t->name=="long double"){size=r.long_double_size;align=a.long_double_alignment;}
        }
        // An explicitly inconsistent ABI is not evidence for a layout.
        if((size && align && size%align)||!representableSize(size)) return {};
        return {size,align,size!=0,align!=0};
    }
    void layoutRecord(Record &r,bool isUnion) const {
        if(facts.representations.record_policy!=SH_C23_RECORD_NATURAL ||
           r.opaqueMembers || !r.complete || r.orderedMembers.empty())return;
        size_t size=0, align=1;
        vector<size_t> offsets;
        for(const auto &m:r.orderedMembers) {
            if(m.bitField||!m.explicitAlignment)return;
            bool flexible=m.type->form==Form::array && !m.type->bounded;
            auto layout=layoutOf(flexible?m.type->inner:m.type);
            if(!layout.has_size||!layout.has_alignment)return;
            const size_t fieldAlign=std::max(layout.alignment,*m.explicitAlignment);
            const size_t fieldSize=flexible?0:layout.size;
            align=std::max(align,fieldAlign);
            if(isUnion){
                if(flexible)return;
                offsets.push_back(0);
                size=std::max(size,fieldSize);
            }else {
                size_t offset=0;
                if(!roundSize(size,fieldAlign,offset)||!addSize(offset,fieldSize,size))return;
                offsets.push_back(offset);
            }
        }
        if(!roundSize(size,align,size)||!size||!representableSize(size))return;
        r.layout={size,align,1,1};
        r.offsets=std::move(offsets);
    }
    std::optional<size_t> naturalAlignment(Ty t) const {
        auto layout=layoutOf(t);
        if(layout.has_alignment)return layout.alignment;
        return {};
    }
    std::optional<size_t> explicitAlignment(sh_id specs) const {
        if(specs==SH_NONE)return size_t(0);
        size_t alignment=0;
        for(auto part:node(specs).children) {
            const auto &s=node(part);
            if(s.kind!="specifier"||!one(s.text,{"alignas","_Alignas"})||s.children.size()!=1)continue;
            auto request=s.children[0];
            std::optional<uint64_t> amount;
            if(node(request).kind=="type") {
                if(auto it=facts.typeAlignments.find(request);it!=facts.typeAlignments.end())amount=it->second;
            }else amount=literalSize(request);
            if(!amount||*amount>SIZE_MAX||(*amount && (*amount & (*amount-1))))return {};
            alignment=std::max(alignment,static_cast<size_t>(*amount));
        }
        return alignment;
    }
    sh_c23_type_id publishType(Ty t,unsigned depth=0) {
        if(!t)return SH_C23_TYPE_NONE;
        if(depth>=512){facts.incomplete=true;return SH_C23_TYPE_NONE;}
        if(auto it=typeIds.find(t);it!=typeIds.end())return it->second;
        if(facts.c23Types.size()>=SH_C23_TYPE_NONE){facts.incomplete=true;return SH_C23_TYPE_NONE;}
        auto id=static_cast<sh_c23_type_id>(facts.c23Types.size());
        typeIds.emplace(t,id);
        facts.c23Types.emplace_back(); // reserve before traversing recursive records
        C23TypeFact out;
        auto &info=out.info;
        out.spelling=string(t->name);out.tag=t->tag;
        switch(t->form) {
            case Form::unknown: info.kind=SH_C23_UNKNOWN;break;
            case Form::noValue: info.kind=SH_C23_VOID;break;
            case Form::integer: info.kind=SH_C23_INTEGER;break;
            case Form::floating: info.kind=SH_C23_FLOATING;break;
            case Form::record: info.kind=t->name=="union"?SH_C23_UNION:SH_C23_STRUCT;break;
            case Form::enumeration: info.kind=SH_C23_ENUM;break;
            case Form::nullptrType: info.kind=SH_C23_NULLPTR;break;
            case Form::pointer: info.kind=SH_C23_POINTER;break;
            case Form::array: info.kind=SH_C23_ARRAY;break;
            case Form::function: info.kind=SH_C23_FUNCTION;break;
        }
        info.qualifiers=qualifications(t);
        info.nominal_origin=t->nominalOrigin;
        info.inner=publishType(t->inner,depth+1);
        auto [bits,uns]=integerBits(t);
        info.integer_bits=bits;
        info.signedness_known=bool(uns);info.is_unsigned=uns.value_or(false);
        info.complete=t->form!=Form::unknown && t->form!=Form::noValue && t->form!=Form::function &&
            (t->form!=Form::record || (t->record && t->record->complete)) &&
            (t->form!=Form::array || t->bounded) &&
            (t->form!=Form::enumeration || completeEnums.contains(t->nominalOrigin));
        if(t->form==Form::enumeration)
            if(auto it=enumBases.find(t->nominalOrigin);it!=enumBases.end())info.inner=publishType(it->second,depth+1);
        info.variadic=t->variadic;
        info.has_extent=t->form==Form::array && bool(t->size);
        info.extent=info.has_extent?t->size.value():0;
        info.array_bound=t->form==Form::array?t->arrayBound:SH_NONE;
        info.layout=layoutOf(t);
        for(auto param:t->parameters)out.parameters.push_back(publishType(param,depth+1));
        if(t->record) {
            const auto &r=*t->record;
            for(size_t i=0;i<r.orderedMembers.size();++i) {
                const auto &m=r.orderedMembers[i];
                out.members.push_back({m.name,{nullptr,m.origin,m.width,publishType(m.type,depth+1),
                    i<r.offsets.size(),i<r.offsets.size()?r.offsets[i]:0}});
            }
        }
        info.parameters=out.parameters.size();info.members=out.members.size();
        facts.c23Types[id]=std::move(out);
        return id;
    }
    void publishTypes() {
        for(auto [node,type]:nodeTypes) {
            auto id=publishType(type);
            facts.c23NodeTypes[node]=id;
            if(auto it=facts.c23Declarations.find(node);it!=facts.c23Declarations.end())it->second.type=id;
        }
        facts.c23TypesAvailable=true;
    }

    void alignment(sh_id binding, sh_id specs, Ty type, bool forbidden) {
        if (specs == SH_NONE) return;
        Ids requests;
        for (auto part : node(specs).children) {
            const auto& s = node(part);
            if (s.kind == "specifier" && one(s.text, {"alignas", "_Alignas"}) &&
                s.children.size() == 1) requests.push_back(s.children[0]);
        }
        if (requests.empty()) return;
        if (forbidden || type->form == Form::function)
            report(binding, "alignment specifier is not allowed on this declaration");
        else
            facts.alignments.push_back({binding, std::move(requests), naturalAlignment(type)});
    }

    void declaration(sh_id id, Record *record = nullptr) {
        const auto &decl = node(id);
        auto specId = child(id, "specifiers");
        bool isAlias = decl.kind == "typedef";
        bool hasBinding = child(id, record ? "member" : "binding") != SH_NONE;
        auto spec = specifiers(specId, !record && !isAlias && !hasBinding);
        bool global = scopes.size() == 1;
        if (global && (spec.storage & reg)) report(id, "register is not permitted at file scope");
        if ((spec.storage & automatic) && !spec.inferred &&
            (global || spec.storage != automatic) && spec.type->form != Form::unknown)
            report(id, "auto with file scope or another storage class requires type inference");
        if (spec.inferred && std::count_if(decl.children.begin(), decl.children.end(),
                                          [&](sh_id part) { return node(part).kind == "binding"; }) != 1)
            report(id, "inferred declaration requires exactly one declarator");
        bool declaresTag = false;
        if (specId != SH_NONE)
            for (auto part : node(specId).children) {
                const auto &n = node(part);
                if (one(n.kind, {"struct", "union", "enum"}) &&
                    (!n.text.empty() || (n.kind == "enum" && child(part, "enumerator") != SH_NONE)))
                    declaresTag = true;
            }
        for (auto binding : decl.children) {
            const auto &b = node(binding);
            if (b.kind != "binding" && b.kind != "member") continue;
            auto declId = child(binding, "declarator");
            if (spec.inferred && firstDerived(declId) != SH_NONE)
                report(declId, "inferred declaration requires a plain identifier declarator");
            Ty type = declarator(declId, spec.type);
            bool opaque = implementationAttribute(id) || implementationAttribute(binding);
            if (opaque) type = &unknown;
            if (b.kind == "member") {
                sh_id width = SH_NONE;
                for (auto part : b.children)
                    if (part != declId && node(part).kind != "attribute") width = part;
                bool bitField = width != SH_NONE;
                alignment(binding, specId, type, bitField);
                if (bitField && type->form != Form::unknown && !integerType(type))
                    report(binding, "bit-field must have an integer or enumeration type");
                if (type->form == Form::noValue || type->form == Form::function)
                    report(binding, "member cannot have void or function type");
                if (type->form == Form::record && type->record && !type->record->complete)
                    report(binding, "member requires a complete object type");
                for(auto t=type;t->form==Form::array||t->form==Form::pointer;t=t->inner)
                    if(t->form==Form::array&&t->arrayBound!=SH_NONE)
                        facts.memberArrayBounds.push_back(t->arrayBound);
                recordType(binding, type);
                auto requestedAlignment = explicitAlignment(specId);
                if (record) {
                    record->memberIds.push_back(binding);
                    record->orderedMembers.push_back({type, bitField, width, identifier_key(b.text), binding, requestedAlignment});
                    if (type->form == Form::array && !type->bounded) record->flexibleMembers.push_back(binding);
                }
                if (record && !b.text.empty()) {
                    auto name = identifier_key(b.text);
                    if (!record->memberNames.insert(name).second)
                        report(binding, "duplicate member '" + b.text + "' in structure or union");
                    auto [field, inserted] = record->members.try_emplace(
                        name, Member{type, bitField, width, name, binding, requestedAlignment});
                    if (!inserted) report(binding, "duplicate member '" + b.text + "' in structure or union");
                    else record->memberOrder.push_back(field->first);
                    record->constMember |= constObject(type);
                }
                for (auto part : b.children)
                    if (part != declId) visit(part);
                continue;
            }
            auto initializer = std::find_if(b.children.begin(), b.children.end(), [&](sh_id part) {
                return part != declId && !one(node(part).kind, {"asm-name", "attribute"});
            });
            bool initialized = initializer != b.children.end();
            if (spec.inferred && (!initialized || node(*initializer).kind == "initializer"))
                report(binding, "inferred declaration requires an expression initializer");
            std::optional<Value> initialValue;
            if (initialized && (spec.inferred || (spec.storage & compileTime)))
                initialValue = visitUnderspecifiedInitializer(binding, *initializer, type);
            if (spec.inferred && initialValue && !opaque) {
                type = expressionType(*initialValue);
                checkQualifiers(type, spec.qualifiers, id);
                type = qualified(type, qualifications(type) | spec.qualifiers);
            }
            alignment(binding, specId, type, isAlias || (spec.storage & reg));
            if (!isAlias && (global || (spec.storage & (internal | thread | external)))) {
                for (auto t = type; t->form == Form::array; t = t->inner)
                    if (t->arrayBound != SH_NONE)
                        facts.staticArrayBounds.push_back(t->arrayBound);
            }
            if (!isAlias && type->form == Form::noValue &&
                (spec.inferred || !(spec.storage & external)))
                report(binding, "object cannot be declared with void type");
            if (!isAlias && type->form == Form::function &&
                ((spec.storage & thread) || (!global && (spec.storage & ~external))))
                report(binding, "invalid storage class for function declaration");
            if (spec.storage & compileTime)
                type = qualified(type, qualifications(type) | constant);
            if (!global && (spec.storage & thread) && !(spec.storage & (external | internal)))
                report(binding, "block-scope thread_local requires static or extern");
            if (!global && (spec.storage & external) && initialized)
                report(binding, "block-scope declaration with linkage cannot have an initializer");
            if (spec.storage & compileTime) {
                if (!initialized) report(binding, "constexpr object requires an initializer");
                if (qualifications(type) & (atomic | volatileType | restricted))
                    report(binding, "constexpr object cannot have atomic, volatile, or restrict type");
            }
            if (initialized && type->form == Form::array && !type->bounded) {
                Type complete = *type;
                complete.bounded = true;
                if(node(*initializer).kind=="initializer"&&node(*initializer).children.empty())
                    report(*initializer,"array of unknown size cannot have an empty initializer");
                complete.size=inferredArraySize(complete.inner,*initializer);
                type = save(std::move(complete));
            }
            // An opaque typedef or extension can still denote a function.
            bool local = !global && !isAlias && !(spec.storage & external) &&
                         (spec.inferred ||
                          (type->form != Form::function && type->form != Form::unknown));
            bind(binding, {type, isAlias ? SymbolKind::typedefName : SymbolKind::ordinary, local,
                           global && initialized,
                           isAlias ? Linkage::none : linkage(binding, type, spec.storage, global),
                           bool(spec.storage & thread), bool(spec.storage & compileTime)}, spec.storage,
                           isAlias || type->form == Form::function ? SH_C23_DECL_ONLY :
                           initialized || (!global && !(spec.storage & external)) ? SH_C23_DECL_DEFINITION :
                           (spec.storage & external) ? SH_C23_DECL_ONLY : SH_C23_DECL_TENTATIVE);
            if (auto meta=facts.c23Declarations.find(binding);meta!=facts.c23Declarations.end() &&
                !isAlias && type->form!=Form::function) {
                auto natural=naturalAlignment(type), requested=explicitAlignment(specId);
                if(natural && requested) {
                    meta->second.has_object_alignment=1;
                    meta->second.object_alignment=std::max(*natural,*requested);
                }
            }
            if (initialized) {
                auto part = *initializer;
                auto value = initialValue ? *initialValue : initialize(type, part);
                if (type->form == Form::function)
                    report(part, "function declaration cannot have an initializer");
                else if (!spec.inferred && node(part).kind != "initializer" && type->form != Form::array &&
                         unassignable(type, value))
                    report(part, "initializer has incompatible type");
            }
        }
        // A declarator-less member may introduce promoted names; unsupported
        // anonymous or extended members make a failed lookup inconclusive.
        if (record && !hasBinding) {
            if (spec.type->form == Form::record && spec.type->tag.empty() && spec.type->record &&
                spec.type->record->complete) {
                for (const auto& name : spec.type->record->memberNames)
                    if (!record->memberNames.insert(name).second)
                        report(id, "duplicate promoted member '" + name + "' in structure or union");
            }
            record->opaqueMembers = true;
        }
        if (!record && !hasBinding && !declaresTag && specId != SH_NONE && !implementationAttribute(id) &&
            !implementationAttribute(specId) && spec.type->form != Form::unknown)
            report(id, "declaration does not declare an identifier, tag, or enumerator");
    }

    void function(sh_id id) {
        auto spec = specifiers(child(id, "specifiers"));
        if (spec.storage & ~(external | internal))
            report(id, "invalid storage class for function definition");
        auto decl = child(id, "declarator");
        auto body = child(id, "compound");
        Scope parameters;
        Ty type = declarator(decl, spec.type, false, firstDerived(decl), &parameters);
        alignment(id, child(id, "specifiers"), type, true);
        if (implementationAttribute(id)) type = &unknown;
        // Even an implementation attribute that obscures the function type
        // does not change ordinary storage-class linkage.
        bind(id, {type, SymbolKind::ordinary, false, true,
                  (spec.storage & internal) ? Linkage::internal
                                            : linkage(id, type, spec.storage | external, true)},
             spec.storage, SH_C23_DECL_DEFINITION);
        if (body == SH_NONE) return;
        Ty previous = returnType;
        returnType = type->form == Form::function ? type->inner : &unknown;
        if (returnType->form != Form::unknown && returnType->form != Form::noValue)
            facts.valueReturning.insert(id);
        scopes.push_back(std::move(parameters));
        Type functionName(Form::array, {}, qualified(&characterType, constant));
        functionName.bounded = true;
        scopes.back().symbols.try_emplace("__func__", Symbol{save(std::move(functionName)), SymbolKind::ordinary, true});
        for (auto item : node(body).children) visit(item);
        scopes.pop_back();
        returnType = previous;
    }

    Value call(sh_id id, Value callee) {
        const auto &args = node(id).children;
        Ty target = converted(callee.type);
        if (target->form == Form::pointer) target = target->inner;
        if (target->form == Form::function) {
            size_t count = args.size() - 1;
            if (count < target->parameters.size() ||
                (!target->variadic && count != target->parameters.size()))
                report(id, "incorrect number of arguments in function call");
            for (size_t i = 0; i < count; ++i) {
                auto value = visit(args[i + 1]);
                if (i < target->parameters.size() && unassignable(target->parameters[i], value))
                    report(args[i + 1], "function argument has incompatible type");
            }
            return {target->inner, arithmetic(target->inner) ? Null::no : Null::maybe, Lvalue::no};
        }
        if (target->form != Form::unknown) report(args[0], "called expression is not a function");
        for (size_t i = 1; i < args.size(); ++i) visit(args[i]);
        return {};
    }

    bool expressionChain(sh_id id) const {
        const auto &n = node(id);
        return !n.children.empty() &&
               one(n.kind, {"binary", "conditional", "assignment", "call", "access", "subscript",
                            "postfix"});
    }

    void modifiable(sh_id id, Value value) {
        auto form = value.type->form;
        if (value.lvalue == Lvalue::no || constObject(value.type) ||
            form == Form::array || form == Form::function || form == Form::noValue)
            report(id, "operand must be a modifiable lvalue");
    }

    void increment(sh_id id, Value value) {
        modifiable(id, value);
        auto type = value.type;
        if (type->form == Form::pointer && (incomplete(type->inner) || type->inner->form == Form::function))
            report(id, "pointer arithmetic requires pointer to a complete object type");
        if (type->form != Form::unknown &&
            !(arithmetic(type) && !type->name.ends_with("_Complex")) &&
            type->form != Form::pointer)
            report(id, "increment or decrement requires real or pointer type");
    }

    void compareOperands(sh_id id, string_view op, Value lhs, Value rhs) {
        Ty a = expressionType(lhs), b = expressionType(rhs);
        if (a->form == Form::unknown || b->form == Form::unknown) return;
        bool equality = op == "==" || op == "!=";
        if (arithmetic(a) && arithmetic(b)) {
            if (!equality && (a->name.ends_with("_Complex") || b->name.ends_with("_Complex")))
                report(id, "ordered comparison requires real operands");
            return;
        }
        if (a->form == Form::pointer && b->form == Form::pointer) {
            if (a->inner->form == Form::unknown || b->inner->form == Form::unknown) {
                facts.incomplete = true; return;
            }
            if (equality && ((a->inner->form == Form::noValue && b->inner->form != Form::function) ||
                             (b->inner->form == Form::noValue && a->inner->form != Form::function))) return;
            if (!equality && (a->inner->form == Form::function || b->inner->form == Form::function ||
                              a->inner->form == Form::noValue || b->inner->form == Form::noValue))
                report(id, "ordered pointer comparison requires compatible object types");
            else if (incompatible(a->inner, b->inner, true) &&
                     !(equality && (lhs.null == Null::yes || rhs.null == Null::yes)))
                report(id, "comparison of pointers to incompatible types");
            return;
        }
        if (equality && ((a->form == Form::pointer && integerType(b)) ||
                         (b->form == Form::pointer && integerType(a)))) {
            auto integerValue = a->form == Form::pointer ? rhs : lhs;
            auto integerNode = node(id).children[a->form == Form::pointer ? 1 : 0];
            if (integerValue.null == Null::no)
                report(integerNode, "pointer comparison requires a null pointer constant");
            else if (integerValue.null == Null::maybe)
                facts.pointerNullComparands.push_back(integerNode);
            return;
        }
        if (equality && (a->form == Form::nullptrType || b->form == Form::nullptrType)) {
            auto other = a->form == Form::nullptrType ? b : a;
            auto value = a->form == Form::nullptrType ? rhs : lhs;
            auto otherNode = node(id).children[a->form == Form::nullptrType ? 1 : 0];
            if (other->form == Form::pointer || other->form == Form::nullptrType) return;
            if (integerType(other) && value.null != Null::no) {
                if (value.null == Null::maybe) facts.pointerNullComparands.push_back(otherNode);
                return;
            }
        }
        report(id, "invalid operands to comparison");
    }

    Ty binaryType(sh_id id, string_view op, Ty left, Ty right) {
        if (left->form == Form::unknown || right->form == Form::unknown) return &unknown;
        if (one(op, {"&&", "||"})) {
            if (!scalar(left) || !scalar(right))
                report(id, "logical operator requires scalar operands");
            return &integerTypes[0];
        }
        if (one(op, {"==", "!=", "<", "<=", ">", ">="})) return &integerTypes[0];
        if (one(op, {"%", "<<", ">>", "&", "^", "|"})) {
            if (!integerType(left) || !integerType(right))
                report(id, "operator requires integer operands");
            return one(op, {"<<", ">>"}) ? promotedInteger(left) : commonArithmetic(left, right);
        }
        if (one(op, {"+", "-", "*", "/"})) {
            if (arithmetic(left) && arithmetic(right))
                return commonArithmetic(left, right);
            auto validPointerArithmetic = [&](Ty pointer) {
                auto pointee = pointer->inner;
                if (pointee->form == Form::function || incomplete(pointee))
                    report(id, "pointer arithmetic requires pointer to a complete object type");
            };
            if ((op == "+" || op == "-") && left->form == Form::pointer && integerType(right)) {
                validPointerArithmetic(left); return left;
            }
            if (op == "+" && right->form == Form::pointer && integerType(left)) {
                validPointerArithmetic(right); return right;
            }
            if (op == "-" && left->form == Form::pointer && right->form == Form::pointer) {
                validPointerArithmetic(left); validPointerArithmetic(right);
                if (incompatible(left->inner, right->inner, true)) report(id, "pointer subtraction requires compatible object types");
                return &integer;
            }
            report(id, "invalid operands to arithmetic operator");
        }
        return &unknown;
    }

    Value access(sh_id id, Value base) {
        const auto &n = node(id);
        auto type = base.type;
        bool indirect = n.text == "->";
        if (indirect && type->form != Form::unknown)
            type = (type->form == Form::pointer || type->form == Form::array) ? type->inner : nullptr;
        if (type && type->form == Form::unknown) return {};
        if (!type || type->form != Form::record) {
            report(id, indirect ? "'->' requires a pointer to a structure or union"
                                : "'.' requires a structure or union operand");
            return {};
        }
        if (!type->record || !type->record->complete) return {};
        auto name = n.children[1];
        auto found = type->record->members.find(identifier_key(node(name).text));
        if (found == type->record->members.end()) {
            if (!type->record->opaqueMembers)
                report(name, "structure or union has no member named '" + node(name).text + "'");
            return {};
        }
        const auto &member = found->second;
        auto memberType = qualified(member.type,
                                    qualifications(member.type) | (type->qualifiers & ~atomic));
        // Only direct access to a named or compound literal constant could
        // produce an integer member that is a null pointer constant.
        auto null = !indirect && (integerType(memberType) || memberType->form == Form::record)
                        ? base.null : Null::no;
        return {memberType, null, indirect ? Lvalue::yes : base.lvalue, member.bitField};
    }

    Value expressionTail(sh_id id, Value left) {
        const auto &n = node(id);
        const auto &parts = n.children;
        if (n.kind == "call") return call(id, left);
        if (n.kind == "access" && parts.size() == 2) return access(id, left);
        if (n.kind == "assignment" && parts.size() == 2) {
            auto right = visit(parts[1]);
            modifiable(parts[0], left);
            if (n.text == "=" && unassignable(left.type, right))
                report(parts[1], "assignment has incompatible operand types");
            if (n.text != "=") {
                auto op = string_view(n.text).substr(0, n.text.size() - 1);
                auto type = binaryType(id, op, expressionType(left), expressionType(right));
                if (unassignable(left.type, {type, Null::no}))
                    report(id, "compound assignment result has incompatible type");
            }
            return {converted(left.type), Null::no, Lvalue::no};
        }
        if (n.kind == "subscript" && parts.size() == 2) {
            auto lhs = converted(left.type);
            auto rhs = converted(visit(parts[1]).type);
            auto pointee = lhs->form == Form::pointer && integerType(rhs) ? lhs->inner :
                rhs->form == Form::pointer && integerType(lhs) ? rhs->inner : nullptr;
            if (pointee) {
                if (incomplete(pointee) || pointee->form == Form::function)
                    report(id, "subscript requires pointer to a complete object type");
                return {pointee, Null::no, Lvalue::yes};
            }
            if (lhs->form != Form::unknown && rhs->form != Form::unknown)
                report(id, "subscript requires a pointer and an integer");
            return {};
        }
        if (n.kind == "binary" && parts.size() == 2) {
            auto right = visit(parts[1]);
            if (one(n.text, {"==", "!=", "<", "<=", ">", ">="}))
                compareOperands(id, n.text, left, right);
            auto type = n.text == "," ? expressionType(right)
                                      : binaryType(id, n.text, expressionType(left), expressionType(right));
            return {type, n.text == "," ? Null::no : Null::maybe, Lvalue::no};
        }
        if (n.kind == "conditional" && parts.size() == 3) {
            auto yes = expressionType(visit(parts[1]));
            auto no = expressionType(visit(parts[2]));
            auto type = arithmetic(yes) && arithmetic(no) ? commonArithmetic(yes, no) : &unknown;
            return {type, Null::maybe, Lvalue::no};
        }
        if (n.kind == "postfix") {
            increment(parts[0], left);
            return {converted(left.type), Null::no, Lvalue::no};
        }
        for (size_t i = 1; i < parts.size(); ++i) visit(parts[i]);
        return {};
    }

    Value visitExpressionChain(sh_id id) {
        // Pratt parsing builds left-associated binary and postfix expressions
        // without consuming parser recursion. Walk that spine iteratively,
        // preserving the order of type names and declarations in operands.
        Ids pending;
        do {
            pending.push_back(id);
            id = node(id).children.front();
        } while (expressionChain(id));
        auto value = visit(id);
        for (auto part = pending.rbegin(); part != pending.rend(); ++part) {
            value = expressionTail(*part, value);
            recordType(*part, value.type);
            facts.c23Values[*part] = {static_cast<sh_c23_value_category>(value.lvalue), value.bitField};
        }
        return value;
    }

    Value genericSelection(sh_id id) {
        // Compare only types whose compatibility is fully known here. In
        // particular, enum compatibility and typeof expressions can depend
        // on the target, and a pointer can still have an opaque pointee.
        using Key = std::tuple<Form, string_view, std::optional<uint64_t>, vector<unsigned>>;
        std::set<Key> seen;
        bool defaultSeen = false, possibleMatch = false, uncertain = false;
        Value selected, fallback;
        bool definite = false;
        Ty control = expressionType(visit(node(id).children.front()));
        auto known = [](Ty type) {
            while (type->form == Form::pointer) type = type->inner;
            return one(type->name, {"void", "bool", "char", "signed char", "unsigned char",
                                   "short", "unsigned short", "int", "unsigned int", "long",
                                   "unsigned long", "long long", "unsigned long long", "float",
                                   "double", "long double", "nullptr_t", "_Decimal32", "_Decimal64",
                                   "_Decimal128"}) ||
                   (one(type->name, {"_BitInt", "unsigned _BitInt"}) && type->size);
        };
        for (auto part : node(id).children) {
            const auto &association = node(part);
            if (association.kind != "association" || association.children.size() != 2) {
                continue;
            }
            auto selector = association.children[0];
            if (node(selector).kind == "default") {
                if (defaultSeen) report(selector, "duplicate default generic association");
                defaultSeen = true;
                fallback = visit(association.children[1]);
            } else {
                Ty type = visit(selector).type;
                if (incomplete(type) || type->form == Form::function)
                    report(selector, "generic association requires a complete object type");
                auto value = visit(association.children[1]);
                if (!incompatible(control, type)) {
                    possibleMatch = true;
                    if (known(control) && known(type)) {
                        selected = value;
                        definite = true;
                    } else uncertain = true;
                }
                vector<unsigned> qualifiers;
                while (type->form == Form::pointer) {
                    qualifiers.push_back(type->qualifiers);
                    type = type->inner;
                }
                qualifiers.push_back(type->qualifiers);
                if ((type->form == Form::integer || type->form == Form::floating ||
                     type->form == Form::noValue || type->form == Form::nullptrType) &&
                    !type->name.empty() &&
                    (!one(type->name, {"_BitInt", "unsigned _BitInt"}) || type->size) &&
                    !seen.emplace(type->form, type->name, type->size, std::move(qualifiers)).second)
                    report(selector, "duplicate compatible type in generic association");
            }
        }
        if (!possibleMatch && !defaultSeen)
            report(id, "generic selection has no compatible association and no default");
        if (!possibleMatch && defaultSeen) return fallback;
        if (definite && !uncertain) return selected;
        return {};
    }

    Value unary(sh_id id) {
        const auto &n = node(id);
        auto value = visit(n.children[0]);
        if (n.text == "&") {
            if (value.bitField)
                report(id, "cannot take the address of a bit-field");
            else if (value.lvalue == Lvalue::no && value.type->form != Form::function)
                report(id, "address-of requires an lvalue or function designator");
            return {save(Type(Form::pointer, {}, value.type)), Null::no, Lvalue::no};
        }
        if (n.text == "*") {
            auto type = converted(value.type);
            if (type->form == Form::pointer)
                return {type->inner, Null::no,
                        type->inner->form == Form::function ? Lvalue::no : Lvalue::yes};
            if (type->form != Form::unknown) report(id, "indirection requires a pointer operand");
        } else if (n.text == "__extension__") {
            return value;
        } else if (one(n.text, {"++", "--"})) {
            increment(n.children[0], value);
            return {converted(value.type), Null::no, Lvalue::no};
        } else if (one(n.text, {"!", "sizeof", "alignof", "_Alignof"})) {
            if (n.text == "sizeof" && value.bitField)
                report(id, "sizeof cannot be applied to a bit-field");
            if (n.text != "!" && (incomplete(value.type) || value.type->form == Form::function))
                report(id, n.text + " requires a complete object type");
            auto type = n.text == "!" ? converted(value.type) : &unknown;
            if (type->form != Form::unknown && !scalar(type))
                report(id, "logical negation requires a scalar operand");
            Ty result = &integer;
            switch (facts.representations.size_t_rank) {
                case SH_C23_SIZE_T_UINT: result = &integerTypes[1]; break;
                case SH_C23_SIZE_T_ULONG: result = &integerTypes[3]; break;
                case SH_C23_SIZE_T_ULLONG: result = &integerTypes[5]; break;
                default: break;
            }
            return {n.text == "!" ? &integerTypes[0] : result, Null::maybe, Lvalue::no};
        } else if (one(n.text, {"+", "-", "~"})) {
            if (value.type->form == Form::unknown) return {&unknown, Null::maybe, Lvalue::no};
            if (n.text == "~" ? !integerType(value.type) : !arithmetic(value.type))
                report(id, n.text == "~" ? "operator requires an integer operand"
                                         : "operator requires an arithmetic operand");
            auto type = expressionType(value);
            if (value.type->form == Form::floating) return {type, Null::no, Lvalue::no};
            return {promotedInteger(type), n.text == "~" ? Null::maybe : value.null, Lvalue::no};
        }
        return {};
    }

    void statementScope(sh_id id) {
        const auto &n = node(id);
        scopes.emplace_back();
        for (size_t i = 0; i < n.children.size(); ++i) {
            bool body = n.kind == "do" ? i == 0 : n.kind == "for" ? i + 1 == n.children.size() :
                        n.kind != "compound" && i > 0;
            if (body) scopes.emplace_back();
            visit(n.children[i]);
            if (body) scopes.pop_back();
        }
        scopes.pop_back();
    }

    Value visit(sh_id id) {
        auto value = visitImpl(id);
        // Declaration visitors bind their declared type directly. Their
        // statement result is unknown, not the type of the declaration.
        // Preserve the signature recorded by bind() for function definitions.
        if (!facts.c23Declarations.contains(id)) recordType(id, value.type);
        facts.c23Values[id] = {static_cast<sh_c23_value_category>(value.lvalue), value.bitField};
        return value;
    }
    Value visitImpl(sh_id id) {
        Nesting guard(depth);
        const auto &n = node(id);
        const auto &parts = n.children;
        if (expressionChain(id)) {
            return visitExpressionChain(id);
        } else if (n.kind == "identifier") {
            checkInitializerReference(id);
            const auto *symbol = lookup(n.text);
            if (symbol && symbol->declarationId != SH_NONE)
                facts.declarations.insert_or_assign(id, symbol->declarationId);
            if (symbol && symbol->kind == SymbolKind::ordinary)
                return {symbol->type,
                        symbol->constantExpression || symbol->type->form == Form::unknown
                            ? Null::maybe : Null::no,
                        symbol->type->form == Form::function ? Lvalue::no : Lvalue::yes};
            if (symbol && symbol->kind == SymbolKind::enumerator)
                return {symbol->type->form==Form::unknown ? &integer : symbol->type, Null::maybe, Lvalue::no};
            std::set<string> seen;
            vector<string> visible;
            for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope)
                for (const auto &[name, value] : scope->symbols)
                    if (seen.insert(name).second && value.kind != SymbolKind::typedefName) visible.push_back(name);
            facts.visibleNames.insert_or_assign(id, std::move(visible));
            report(id, "undeclared identifier '" + n.text + "'");
        } else if (n.kind == "number") {
            if (floatingLiteral(n.text)) return {floatingType(n.text), Null::no, Lvalue::no};
            if (auto literal = integerLiteral(n.text))
                return {literalType(*literal), literal->magnitude ? Null::no : Null::yes, Lvalue::no};
            return {&integer, Null::maybe, Lvalue::no};
        } else if (n.kind == "character") {
            // The type and value depend on the encoding prefix and execution character set.
            return {n.text.starts_with("'") ? &integerTypes[0] : &integer, Null::maybe, Lvalue::no};
        } else if (n.kind == "constant") {
            if (n.text == "nullptr") return {&nullType, Null::yes, Lvalue::no};
            return {&boolean, n.text == "false" ? Null::yes : Null::no, Lvalue::no};
        } else if (n.kind == "string-literal") {
            Ty element = &characterType;
            for (auto part : parts)
                if (!node(part).text.starts_with("\"")) element = &unknown;
            Type array(Form::array, {}, element);
            array.bounded = true;
            if(element==&characterType)array.size=ordinaryStringSize(n);
            return {save(std::move(array)), Null::no, Lvalue::yes};
        } else if (n.kind == "type") {
            auto spec = specifiers(child(id, "specifiers"));
            auto type = declarator(child(id, "declarator"), spec.type);
            if (auto a = naturalAlignment(type)) facts.typeAlignments[id] = *a;
            // Only a compound literal type operand can carry constexpr.
            if (spec.storage & compileTime)
                return {qualified(type, qualifications(type) | constant), Null::maybe};
            return {type, Null::no};
        } else if (n.kind == "generic") {
            return genericSelection(id);
        } else if (n.kind == "group" && parts.size() == 1) {
            return visit(parts[0]);
        } else if (n.kind == "unary" && parts.size() == 1) {
            return unary(id);
        } else if (one(n.kind, {"cast", "compound-literal"}) && parts.size() == 2) {
            auto operand = visit(parts[0]);
            auto target = operand.type;
            auto value = n.kind == "compound-literal" ? initialize(target, parts[1]) : visit(parts[1]);
            Null null = n.kind == "compound-literal" ? operand.null : Null::no;
            if (n.kind == "cast" && target->form == Form::pointer &&
                target->inner->form == Form::noValue && !target->inner->qualifiers &&
                !target->qualifiers && arithmetic(value.type))
                null = value.null == Null::yes ? Null::yes : Null::maybe;
            else if (arithmetic(target))
                null = Null::maybe;
            return {target, null, n.kind == "cast" ? Lvalue::no : Lvalue::yes};
        } else if (n.kind == "return") {
            if (parts.empty() && returnType->form != Form::unknown && returnType->form != Form::noValue)
                report(id, "non-void function must return a value");
            if (parts.size() == 1) {
                auto value = visit(parts[0]);
                if (returnType->form == Form::noValue)
                    report(id, "void function cannot return a value");
                else if (unassignable(returnType, value))
                    report(parts[0], "return expression has incompatible type");
            }
        } else if (one(n.kind, {"declaration", "typedef"})) {
            declaration(id);
        } else if (n.kind == "function") {
            function(id);
        } else if (n.kind == "enumerator") {
            for (auto part : parts) visit(part);
            bind(id, {&unknown, SymbolKind::enumerator, true});
        } else if (one(n.kind, {"compound", "if", "while", "switch", "do", "for"})) {
            statementScope(id);
        } else {
            for (auto part : parts) visit(part);
        }
        return {};
    }

  public:
    Types(const Tree &ast, const SemanticReport &diagnostic, const SemanticReport &warning,
          SemanticFacts &facts)
        : tree(ast), report(diagnostic), warning(warning), facts(facts) {}
    void run() {
        try {
            if (tree.root != SH_NONE) visit(tree.root);
            publishTypes();
        } catch (const NestingLimit &) {
            // Stop the pass rather than continuing with an incomplete scope.
            facts.incomplete = true;
        }
    }
};
} // namespace

void sh_semantic_types(const Tree &tree, const SemanticReport &report, const SemanticReport &warning,
                       SemanticFacts &facts) {
    Types(tree, report, warning, facts).run();
}
