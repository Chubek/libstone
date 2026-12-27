#include "semantic.hpp"
#include <Weighstone/CCINT/IntegerSemantics.hpp>
#include <firestone/libtype/TypeLayout.hpp>
#include <bit>
#include <charconv>
#include <optional>

namespace {
// Exact _BitInt arithmetic uses the declared width. This portable fallback
// uses standard C minimum arithmetic widths until the target-specific control
// evaluator can establish the actual value. sizeof and width constraints use
// the selected storage-width profile; no ABI alignments are invented.
enum class Rank {
    unknown,
    boolean,
    plainChar,
    character,
    shortInt,
    int_,
    longInt,
    longLong,
    bitInt
};

struct Type {
    Rank rank = Rank::unknown;
    bool uns = false;
    unsigned width = 0;

    bool exact() const { return rank == Rank::bitInt || rank == Rank::boolean; }
    friend bool operator==(Type, Type) = default;
};

constexpr Type boolType{Rank::boolean, true, 1};
constexpr Type intType{Rank::int_, false, 16};

using BigInt = weighstone::ccint::BigInt;
constexpr unsigned modelBitLimit = 4096;
struct Integer {
    BigInt magnitude;
    bool negative = false;

    Integer(BigInt magnitude, bool negative = false)
        : magnitude(magnitude), negative(negative && magnitude != 0) {}
    BigInt bits() const { return negative ? BigInt(-magnitude) : magnitude; }
};

BigInt mask(unsigned width) {
    return weighstone::ccint::power_of_two(width) - 1;
}

bool fits(Type type, Integer value) {
    if (!type.width) return false;
    if (value.negative) return !type.uns && value.magnitude <= weighstone::ccint::power_of_two(type.width - 1);
    return value.magnitude <= mask(type.width - !type.uns);
}

std::optional<Integer> convert(Integer value, Type type) {
    if (type.rank == Rank::boolean) return Integer(value.magnitude != 0);
    if (type.rank == Rank::plainChar && value.negative) return {};
    if (fits(type, value)) return value;
    if (type.uns && type.exact()) return Integer(value.bits() & mask(type.width));
    return {};
}

Type promote(Type type) {
    if (type.rank == Rank::boolean) return intType;
    if (type.rank == Rank::plainChar) return {};
    if (type.rank == Rank::character || type.rank == Rank::shortInt)
        return type.uns ? Type{} : intType;
    return type;
}

Type commonType(Type left, Type right) {
    left = promote(left);
    right = promote(right);
    if (!left.width || !right.width) return {};
    if (left == right) return left;
    if (left.rank == right.rank && left.width == right.width) return {left.rank, true, left.width};

    // Order by rank. A standard type outranks a bit-precise type of equal
    // width, but the order may depend on the target if the latter is wider
    // than the standard type's minimum.
    if (left.exact() != right.exact()) {
        if (left.exact()) std::swap(left, right);
        if (left.width < right.width) return {};
    } else if (left.rank < right.rank || (left.rank == right.rank && left.width < right.width))
        std::swap(left, right);

    if (left.uns || !right.uns) return left;
    if (!right.exact()) return {};
    if (left.width > right.width) return left;
    if (left.exact()) return {left.rank, true, left.width};
    return {};
}

enum class Form { unknown, integer, noninteger, invalid };

struct Evaluation {
    Form form = Form::unknown;
    Type type{};
    std::optional<Integer> value{};
    sh_id problem = SH_NONE;
    string_view reason{};
};

Evaluation integer(Type type, std::optional<Integer> value = {}) {
    return {Form::integer, type, value};
}

Evaluation invalid(sh_id id, string_view reason) {
    return {Form::invalid, {}, {}, id, reason};
}

Evaluation number(string text) {
    std::erase(text, '\'');
    bool hex = text.starts_with("0x") || text.starts_with("0X");
    bool binary = text.starts_with("0b") || text.starts_with("0B");
    int base = hex ? 16 : binary ? 2 : text.starts_with("0") ? 8 : 10;
    auto start = text.data() + (hex || binary ? 2 : 0);
    auto end = text.data() + text.size();
    if (text.find('.') != string::npos ||
        (!binary && text.find_first_of(hex ? "pP" : "eE") != string::npos)) return {Form::noninteger};
    BigInt magnitude = 0;
    auto cursor = start;
    for (; cursor != end; ++cursor) {
        char c = *cursor;
        int digit = c >= '0' && c <= '9' ? c-'0' : c >= 'a' && c <= 'f' ? c-'a'+10 : c >= 'A' && c <= 'F' ? c-'A'+10 : base;
        if (digit >= base) break;
        magnitude = magnitude * base + digit;
        if (magnitude != 0 && boost::multiprecision::msb(magnitude) >= modelBitLimit) return {};
    }
    if (cursor == start) return {};
    string_view suffix(cursor, size_t(end - cursor));
    bool uns = suffix.starts_with("u") || suffix.starts_with("U") || suffix.ends_with("u") ||
               suffix.ends_with("U");
    if (suffix.starts_with("u") || suffix.starts_with("U"))
        suffix.remove_prefix(1);
    else if (uns)
        suffix.remove_suffix(1);
    if (suffix == "wb" || suffix == "WB") {
        auto width = std::max(uns ? 1u : 2u, (magnitude == 0 ? 0u : unsigned(boost::multiprecision::msb(magnitude)+1)) + !uns);
        if (width > modelBitLimit) return {};
        return integer({Rank::bitInt, uns, width}, Integer(magnitude));
    }

    Type first{Rank::int_, uns, 16};
    if (suffix == "l" || suffix == "L")
        first = {Rank::longInt, uns, 32};
    else if (suffix == "ll" || suffix == "LL")
        first = {Rank::longLong, uns, 64};
    else if (!suffix.empty())
        return {};
    Integer value(magnitude);
    if (fits(first, value)) return integer(first, value);
    // If the first type doesn't necessarily fit, the value may still be
    // portable even though the choice of literal type is not.
    if (fits({Rank::longLong, uns || base != 10, 64}, value)) return integer({}, value);
    return {};
}

Evaluation character(string_view text) {
    Type type = text.starts_with("'")    ? intType
                : text.starts_with("u8") ? Type{Rank::character, true, 8}
                                         : Type{};
    if (!text.starts_with("'\\") || !text.ends_with("'")) return integer(type);
    text.remove_prefix(2);
    text.remove_suffix(1);
    int base = 8;
    if (text.starts_with("x")) {
        text.remove_prefix(1);
        base = 16;
    } else if (text.size() > 3)
        return integer(type);
    unsigned value = 0;
    auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || value > 127)
        return integer(type);
    return integer(intType, Integer(value));
}

Evaluation arithmetic(sh_id id, Type type, Integer value, bool tooLarge = false) {
    if (type.uns && type.exact()) return integer(type, convert(value, type));
    if (!tooLarge && fits(type, value)) return integer(type, value);
    if (type.exact()) return invalid(id, "signed integer overflow in constant expression");
    return integer(type);
}

Evaluation shift(sh_id id, string_view op, Integer left, Integer right, Type type) {
    if (right.negative || (type.exact() && right.magnitude >= type.width))
        return invalid(id, "invalid shift count in constant expression");
    if (op == "<<" && left.negative)
        return invalid(id, "left shift of a negative value in constant expression");
    if (!type.width || right.magnitude >= type.width || left.negative) return integer(type);
    auto a = left.magnitude;
    auto b = right.magnitude.convert_to<unsigned>();
    if (op == ">>") return integer(type, Integer(a >> b));
    return arithmetic(id, type, Integer(a << b));
}

bool comparison(string_view op) {
    return op == "==" || op == "!=" || op == "<" || op == ">" || op == "<=" || op == ">=";
}

bool compare(string_view op, Integer left, Integer right) {
    bool equals = left.negative == right.negative && left.magnitude == right.magnitude;
    bool less = left.negative ? left.magnitude > right.magnitude : left.magnitude < right.magnitude;
    if (left.negative != right.negative) less = left.negative;
    if (op == "==") return equals;
    if (op == "!=") return !equals;
    if (op == "<") return less;
    if (op == ">") return !less && !equals;
    if (op == "<=") return less || equals;
    return !less;
}

Integer fromBits(BigInt bits, Type type) {
    bits &= mask(type.width);
    if (!type.uns && (bits & weighstone::ccint::power_of_two(type.width - 1)))
        return Integer(BigInt(-bits) & mask(type.width), true);
    return Integer(bits);
}

class Constants {
    const Tree &tree;
    const SemanticReport &report;
    SemanticFacts &facts;
    mutable std::map<sh_id, Evaluation> exactConstants;

    Type specifierType(sh_id id, unsigned depth) const {
        unsigned longs = 0, bitWidth = 0;
        bool uns = false, sig = false, shortInt = false, intWord = false;
        Rank rank = Rank::unknown;
        for (auto child : tree.nodes[id].children) {
            const auto &spec = tree.nodes[child];
            if (spec.kind != "specifier") return {};
            string_view word = spec.text;
            if (word == "const" || word == "volatile" || word == "constexpr" || word == "static" || word == "register") continue;
            if (word == "unsigned")
                uns = true;
            else if (word == "signed")
                sig = true;
            else if (word == "long")
                ++longs;
            else if (word == "short")
                shortInt = true;
            else if (word == "int")
                intWord = true;
            else if (rank != Rank::unknown)
                return {};
            else if (word == "bool" || word == "_Bool")
                rank = Rank::boolean;
            else if (word == "char")
                rank = Rank::character;
            else if (word == "_BitInt" && spec.children.size() == 1) {
                rank = Rank::bitInt;
                auto width = eval(spec.children.front(), true, depth);
                if (!width.value || width.value->negative || width.value->magnitude > modelBitLimit) return {};
                bitWidth = width.value->magnitude.convert_to<unsigned>();
            } else
                return {};
        }
        if ((sig && uns) || longs > 2 || (shortInt && longs)) return {};
        if (rank == Rank::unknown) {
            if (longs == 2) return {Rank::longLong, uns, 64};
            if (longs == 1) return {Rank::longInt, uns, 32};
            if (shortInt) return {Rank::shortInt, uns, 16};
            if (sig || uns || intWord) return {Rank::int_, uns, 16};
        }
        if (shortInt || longs || intWord) return {};
        if (rank == Rank::character) return {sig || uns ? rank : Rank::plainChar, uns, 8};
        if (rank == Rank::boolean && !sig && !uns) return boolType;
        if (rank == Rank::bitInt && bitWidth >= (uns ? 1u : 2u)) return {rank, uns, bitWidth};
        return {};
    }

    Type typeName(sh_id id, unsigned depth) const {
        const auto &node = tree.nodes[id];
        if (node.kind != "type" || node.children.size() != 1) return {};
        return specifierType(node.children.front(), depth);
    }

    Evaluation binary(sh_id id, const Node &node, bool live, unsigned depth) const {
        string_view op = node.text;
        if (op == ",")
            return live ? invalid(id, "evaluated comma operator in constant expression") : Evaluation{};
        bool logical = op == "&&" || op == "||";
        bool relation = comparison(op);
        bool shifting = op == "<<" || op == ">>";
        auto left = eval(node.children[0], live, depth);
        bool shortCircuit = logical && left.value && ((left.value->magnitude == 0) == (op == "&&"));
        bool rightLive =
            live && left.form != Form::invalid && (!logical || (left.value && !shortCircuit));
        auto right = eval(node.children[1], rightLive, depth);
        if (left.form == Form::invalid) return left;
        if (right.form == Form::invalid) return right;
        if (left.form != Form::integer || right.form != Form::integer) return {};

        if (shortCircuit && live) return integer(intType, Integer(op == "||"));
        Type type = intType;
        if (shifting)
            type = promote(left.type);
        else if (!logical && !relation)
            type = commonType(left.type, right.type);
        if (!live || !left.value || !right.value) return integer(type);
        if (logical) return integer(type, Integer(right.value->magnitude != 0));
        if (shifting) return shift(id, op, *left.value, *right.value, type);
        if (relation && !left.value->negative && !right.value->negative)
            return integer(intType, Integer(compare(op, *left.value, *right.value)));

        auto common = relation ? commonType(left.type, right.type) : type;
        if ((op == "/" || op == "%") && !right.value->magnitude)
            return invalid(id, "division by zero in constant expression");
        auto lhs = convert(*left.value, common);
        auto rhs = convert(*right.value, common);
        if (!lhs || !rhs) return integer(type);
        if (relation) return integer(intType, Integer(compare(op, *lhs, *rhs)));

        // Exact bit-precise types use CCINT's explicit machine semantics. For
        // standard types the minimum-width portable model remains conservative.
        if (common.exact()) {
            namespace cc = weighstone::ccint;
            std::optional<cc::IntOp> operation;
            if (op == "+") operation = cc::IntOp::add;
            else if (op == "-") operation = cc::IntOp::sub;
            else if (op == "*") operation = cc::IntOp::mul;
            else if (op == "/") operation = cc::IntOp::div;
            else if (op == "%") operation = cc::IntOp::rem;
            else if (op == "&") operation = cc::IntOp::bit_and;
            else if (op == "|") operation = cc::IntOp::bit_or;
            else if (op == "^") operation = cc::IntOp::bit_xor;
            if (operation) {
                const cc::IntegerSemantics policy{common.width, common.uns ? cc::Signedness::unsigned_integer : cc::Signedness::signed_integer,
                    common.uns ? cc::OverflowMode::wrapping : cc::OverflowMode::undefined, cc::ExceptionalMode::undefined};
                auto r = cc::evaluate_integer(policy, *operation, cc::BitVector(common.width, lhs->bits()), cc::BitVector(common.width, rhs->bits()));
                if (!r.defined()) return invalid(id, "signed integer overflow in constant expression");
                return integer(type, fromBits(r.value->unsigned_value(), common));
            }
        }
        auto a = lhs->magnitude;
        auto b = rhs->magnitude;
        if (op == "+" || op == "-") {
            bool negRight = rhs->negative != (op == "-");
            if (lhs->negative == negRight)
                return arithmetic(id, type, Integer(a + b, lhs->negative));
            return arithmetic(id, type,
                              a >= b ? Integer(a - b, lhs->negative) : Integer(b - a, negRight));
        }
        if (op == "*")
            return arithmetic(id, type, Integer(a * b, lhs->negative != rhs->negative));
        if (op == "/" || op == "%") {
            auto quotient = arithmetic(id, type, Integer(a / b, lhs->negative != rhs->negative));
            if (op == "/" || !quotient.value) return quotient;
            return integer(type, Integer(a % b, lhs->negative));
        }
        if (op == "&") return integer(type, fromBits(lhs->bits() & rhs->bits(), type));
        if (op == "|") return integer(type, fromBits(lhs->bits() | rhs->bits(), type));
        if (op == "^") return integer(type, fromBits(lhs->bits() ^ rhs->bits(), type));
        return {};
    }

    Evaluation unary(sh_id id, const Node &node, bool live, unsigned depth) const {
        string_view op = node.text;
        auto child = node.children.front();
        if (op == "sizeof" || op == "alignof" || op == "_Alignof") {
            auto type = typeName(child, depth);
            if (op != "sizeof")
                if (auto found = facts.typeAlignments.find(child); found != facts.typeAlignments.end())
                    return integer({}, Integer(found->second));
            if (type.rank == Rank::character || type.rank == Rank::plainChar)
                return integer({}, Integer(1));
            if (op == "sizeof") {
                // The selected profile specifies storage widths for ordinary
                // integers, but not bool/_BitInt padding or ABI alignments.
                unsigned bits = type.rank == Rank::shortInt ? facts.target.short_bits :
                    type.rank == Rank::int_ ? facts.target.int_bits :
                    type.rank == Rank::longInt ? facts.target.long_bits :
                    type.rank == Rank::longLong ? facts.target.long_long_bits : 0;
                if (bits && facts.target.char_bits && bits % facts.target.char_bits == 0) {
                    const auto bytes = bits / facts.target.char_bits;
                    if (facts.target.char_bits == 8) {
                        // Firestone's layout is in octets. Scalar padding is
                        // already included in the profile's type width; avoid
                        // imposing its generic ABI alignment on C's layout.
                        firestone::type::LayoutPolicy policy;
                        policy.maximum_scalar_alignment = 1;
                        auto layout = firestone::type::layout(firestone::type::Type::atomic(firestone::ir::Type::integer(bits)), policy);
                        return integer({}, Integer(layout.size));
                    }
                    return integer({}, Integer(bytes));
                }
            }
            if (type.width) return integer({});
            return {};
        }
        if (op != "!" && op != "+" && op != "-" && op != "~") return {};
        auto operand = eval(child, live, depth);
        if (operand.form != Form::integer)
            return operand.form == Form::invalid ? operand : Evaluation{};
        if (op == "!") {
            if (!live || !operand.value) return integer(intType);
            return integer(intType, Integer(!operand.value->magnitude));
        }
        auto type = promote(operand.type);
        if (!live) return integer(type);
        if (op == "+") return integer(type, operand.value);
        if (!operand.value || !type.width) return integer(type);
        auto value = *operand.value;
        if (op == "-") return arithmetic(id, type, Integer(value.magnitude, !value.negative));
        if (type.uns && !type.exact()) return integer(type);
        return integer(type, fromBits(~value.bits(), type));
    }

    Evaluation eval(sh_id id, bool live = true, unsigned depth = 0) const {
        if (depth >= 256) return {};
        ++depth;
        const auto &node = tree.nodes[id];
        const auto &children = node.children;
        if (node.kind == "assignment" || node.kind == "call" || node.kind == "postfix" ||
            (node.kind == "unary" && (node.text == "++" || node.text == "--")))
            return live ? invalid(id, "evaluated assignment, call, or update in constant expression")
                        : Evaluation{};
        if (node.kind == "identifier") {
            if (auto declaration = facts.declarations.find(id); declaration != facts.declarations.end())
                if (auto found = exactConstants.find(declaration->second); found != exactConstants.end()) {
                    auto result = found->second;
                    if (!live) result.value.reset();
                    return result;
                }
            if (auto it = facts.namedIntegerValues.find(id); it != facts.namedIntegerValues.end())
                return integer({}, live ? std::optional<Integer>{Integer(it->second.first, it->second.second)} : std::nullopt);
            if (facts.runtimeIdentifiers.contains(id))
                return live ? invalid(id, "evaluated nonconstant integer object in constant expression") : Evaluation{};
        }
        if (node.kind == "number") return number(node.text);
        if (node.kind == "character") return character(node.text);
        if (node.kind == "constant") {
            if (node.text == "true" || node.text == "false")
                return integer(boolType, Integer(node.text == "true"));
            if (node.text == "nullptr") return {Form::noninteger};
        }
        if (node.kind == "string-literal") return {Form::noninteger};
        if (node.kind == "group" && children.size() == 1)
            return eval(children.front(), live, depth);
        if (node.kind == "unary" && children.size() == 1) return unary(id, node, live, depth);
        if (node.kind == "binary" && children.size() == 2) return binary(id, node, live, depth);
        if (node.kind == "cast" && children.size() == 2) {
            auto type = typeName(children.front(), depth);
            if (!type.width) return {};
            auto operand = eval(children.back(), live, depth);
            if (operand.form == Form::invalid) return operand;
            if (operand.form != Form::integer) return {};
            return integer(type, operand.value ? convert(*operand.value, type) : std::nullopt);
        }
        if (node.kind == "conditional" && children.size() == 3) {
            auto condition = eval(children[0], live, depth);
            bool known = live && condition.value.has_value();
            bool takeYes = known && condition.value->magnitude;
            auto yes = eval(children[1], takeYes, depth);
            auto no = eval(children[2], known && !takeYes, depth);
            if (condition.form == Form::invalid) return condition;
            if (condition.form != Form::integer) return {};
            if (yes.form == Form::invalid) return yes;
            if (no.form == Form::invalid) return no;
            if (yes.form != Form::integer || no.form != Form::integer) return {};
            auto type = commonType(yes.type, no.type);
            const auto &selected = takeYes ? yes : no;
            if (!known || !selected.value) return integer(type);
            if (!type.width && !selected.value->negative) return integer(type, selected.value);
            return integer(type, convert(*selected.value, type));
        }
        return {};
    }

    std::optional<Integer> requireInteger(sh_id expression, string_view message,
                                          bool allowVariable = false) const {
        auto result = eval(expression);
        if (result.form == Form::noninteger)
            report(expression, message);
        else if (result.form == Form::invalid && !allowVariable)
            report(result.problem, result.reason);
        return result.value;
    }

    void staticAssert(const Node &node) const {
        auto child = node.children.begin();
        while (child != node.children.end() && tree.nodes[*child].kind == "attribute")
            ++child;
        if (child == node.children.end()) return;
        auto expression = *child++;
        auto value =
            requireInteger(expression, "static assertion requires an integer constant expression");
        if (value && value->magnitude) return;
        if (!value) {
            auto known = facts.constantTruth.find(expression);
            if (known == facts.constantTruth.end()) { facts.incomplete = true; return; }
            if (known->second) return;
        }
        string message = "static assertion failed";
        if (child != node.children.end()) {
            message += ": ";
            for (; child != node.children.end(); ++child) {
                const auto &literal = tree.nodes[*child].text;
                auto quote = literal.find('"');
                if (quote != string::npos && literal.size() > quote + 1)
                    message.append(literal, quote + 1, literal.size() - quote - 2);
            }
        }
        report(expression, message);
    }

    void specifier(const Node &node, sh_id parent) const {
        if (node.children.size() != 1) return;
        auto expression = node.children.front();
        if (node.text == "_BitInt") {
            auto value =
                requireInteger(expression, "_BitInt width requires an integer constant expression");
            if (!value) return;
            const auto &specifiers = tree.nodes[parent].children;
            bool uns = std::any_of(specifiers.begin(), specifiers.end(), [&](sh_id child) {
                const auto &item = tree.nodes[child];
                return item.kind == "specifier" && item.text == "unsigned";
            });
            if (value->magnitude > modelBitLimit) report(expression, "_BitInt width exceeds the 4096-bit semantic model limit");
            if (value->negative || value->magnitude < (uns ? 1u : 2u))
                report(expression, uns ? "unsigned _BitInt width must be at least 1"
                                       : "signed _BitInt width must be at least 2");
        } else if ((node.text == "alignas" || node.text == "_Alignas") &&
                   tree.nodes[expression].kind != "type") {
            auto value =
                requireInteger(expression, "alignment requires an integer constant expression");
            if (value &&
                (value->negative || (value->magnitude && (value->magnitude & (value->magnitude - 1)) != 0)))
                report(expression, "alignment must be zero or a positive power of two");
        }
    }

    void rememberExactConstants(const Node &decl) const {
        sh_id specs = SH_NONE;
        bool constexprObject = false;
        for (auto id : decl.children) if (tree.nodes[id].kind == "specifiers") {
            specs = id;
            for (auto spec : tree.nodes[id].children)
                if (tree.nodes[spec].kind == "specifier" && tree.nodes[spec].text == "constexpr") constexprObject = true;
        }
        if (!constexprObject || specs == SH_NONE) return;
        auto type = specifierType(specs, 0);
        if (!type.exact()) return;
        for (auto id : decl.children) {
            const auto &binding = tree.nodes[id];
            if (binding.kind != "binding") continue;
            bool simple = true;
            sh_id initializer = SH_NONE;
            for (auto child : binding.children) {
                const auto &part = tree.nodes[child];
                if (part.kind == "declarator") simple &= std::all_of(part.children.begin(), part.children.end(), [&](sh_id item) {
                    return tree.nodes[item].kind == "name";
                });
                else if (part.kind != "attribute" && part.kind != "asm-name") initializer = child;
            }
            if (!simple || initializer == SH_NONE || tree.nodes[initializer].kind == "initializer") continue;
            auto value = eval(initializer);
            if (value.value) {
                if (type.rank != Rank::boolean && !fits(type, *value.value)) {
                    report(initializer, "constexpr integer initializer is not representable in its declared type");
                    continue;
                }
                exactConstants.insert_or_assign(id, integer(type, convert(*value.value, type)));
            } else if (value.form != Form::invalid) facts.incomplete = true;
        }
    }

    void staticInitializers(const Node &decl, bool fileScope) const {
        bool needsConstant = fileScope;
        for (auto id : decl.children) {
            const auto &part = tree.nodes[id];
            if (part.kind != "specifiers") continue;
            for (auto spec : part.children) {
                const auto &token = tree.nodes[spec];
                if (token.kind == "specifier" &&
                    (token.text == "static" || token.text == "constexpr" ||
                     token.text == "thread_local" || token.text == "_Thread_local"))
                    needsConstant = true;
            }
        }
        if (!needsConstant) return;

        Ids pending;
        for (auto id : decl.children) {
            const auto &binding = tree.nodes[id];
            if (binding.kind != "binding") continue;
            for (auto part : binding.children) {
                const auto &kind = tree.nodes[part].kind;
                if (kind != "declarator" && kind != "attribute" && kind != "asm-name")
                    pending.push_back(part);
            }
        }
        while (!pending.empty()) {
            auto id = pending.back();
            pending.pop_back();
            const auto &initializer = tree.nodes[id];
            if (initializer.kind == "initializer") {
                for (auto item : initializer.children) {
                    const auto &children = tree.nodes[item].children;
                    if (!children.empty()) pending.push_back(children.back());
                }
            } else if (auto result = eval(id); result.form == Form::invalid) {
                report(result.problem, result.reason);
            }
        }
    }

    void check(sh_id id, sh_id parent) const {
        const auto &node = tree.nodes[id];
        if (node.kind == "static-assert") {
            staticAssert(node);
        } else if (node.kind == "declaration" && parent != SH_NONE) {
            rememberExactConstants(node);
            staticInitializers(node, tree.nodes[parent].kind == "translation-unit");
        } else if (node.kind == "array") {
            for (auto child : node.children) {
                const auto &kind = tree.nodes[child].kind;
                if (kind == "qualifier" || kind == "attribute" || kind == "vla") continue;
                auto value =
                    requireInteger(child, "array bound requires an integer expression", true);
                if (value && (value->negative || !value->magnitude))
                    report(child, "constant array bound must be greater than zero");
            }
        } else if (node.kind == "member" && !node.children.empty()) {
            auto width = node.children.back();
            if (tree.nodes[width].kind == "declarator") return;
            auto value =
                requireInteger(width, "bit-field width requires an integer constant expression");
            if (!value) return;
            if (value->negative)
                report(width, "bit-field width must not be negative");
            else if (!value->magnitude && !node.text.empty())
                report(width, "named bit-field width must be greater than zero");
            else {
                for (auto child : tree.nodes[parent].children) {
                    if (tree.nodes[child].kind != "specifiers") continue;
                    auto type = specifierType(child, 0);
                    unsigned bits = type.exact() ? type.width :
                        type.rank == Rank::character || type.rank == Rank::plainChar ? facts.target.char_bits :
                        type.rank == Rank::shortInt ? facts.target.short_bits : type.rank == Rank::int_ ? facts.target.int_bits :
                        type.rank == Rank::longInt ? facts.target.long_bits : type.rank == Rank::longLong ? facts.target.long_long_bits : 0;
                    if (bits && value->magnitude > bits)
                        report(width, "bit-field width exceeds the width of its type");
                    break;
                }
            }
        } else if (node.kind == "index" && node.children.size() == 1) {
            auto index = node.children.front();
            auto value =
                requireInteger(index, "array designator requires an integer constant expression");
            if (value && value->negative)
                report(index, "array designator index must not be negative");
        } else if (node.kind == "specifier" && parent != SH_NONE &&
                   tree.nodes[parent].kind == "specifiers") {
            specifier(node, parent);
        } else if (node.kind == "label" && node.text == "case" && !node.children.empty()) {
            requireInteger(node.children.front(),
                           "case label requires an integer constant expression");
        } else if (node.kind == "enumerator" && !node.children.empty()) {
            auto expression = node.children.back();
            if (tree.nodes[expression].kind != "attribute")
                requireInteger(expression, "enumerator requires an integer constant expression");
        }
    }

  public:
    Constants(const Tree &tree, const SemanticReport &report, SemanticFacts &facts) : tree(tree), report(report), facts(facts) {}

    void run() const {
        if (tree.root == SH_NONE) return;
        // A flat stack avoids recursion over left-associative expression trees.
        vector<std::pair<sh_id, sh_id>> pending{{tree.root, SH_NONE}};
        while (!pending.empty()) {
            auto [id, parent] = pending.back();
            pending.pop_back();
            check(id, parent);
            const auto &children = tree.nodes[id].children;
            for (auto child = children.rbegin(); child != children.rend(); ++child)
                pending.emplace_back(*child, id);
        }
        // These constraints depend on binding/type facts and exact values.
        // Unknown ABI alignment, constant-expression or enum information is
        // explicitly incomplete rather than a checked assertion.
        for (auto id : facts.pointerNullComparands) {
            auto result = eval(id);
            if (result.form == Form::invalid || result.form == Form::noninteger ||
                (result.value && result.value->magnitude))
                report(id, "pointer comparison requires a null pointer constant");
            else if (!result.value) facts.incomplete = true;
        }
        for (auto id : facts.staticArrayBounds) {
            auto result = eval(id);
            if (nodeKind(id, "vla") || result.form == Form::invalid || result.form == Form::noninteger)
                report(id, "object of static storage duration cannot have variable length array type");
            else if (!result.value) facts.incomplete = true;
        }
        for (auto [old, replacement] : facts.repeatedEnumeratorValues) {
            auto a = facts.enumeratorValues.find(old), b = facts.enumeratorValues.find(replacement);
            if (a == facts.enumeratorValues.end() || b == facts.enumeratorValues.end())
                facts.incomplete = true;
            else if (a->second != b->second)
                report(replacement, "conflicting value in enum redefinition");
        }
        for (auto [old, replacement] : facts.repeatedBitfieldWidths) {
            auto a = eval(old), b = eval(replacement);
            if (!a.value || !b.value) facts.incomplete = true;
            else if (a.value->bits() != b.value->bits())
                report(replacement, "conflicting bit-field width in tag redefinition");
        }
        for (const auto& check : facts.alignments) {
            BigInt strongest = 0;
            bool unknown = false;
            for (auto id : check.requests) {
                if (nodeKind(id, "type")) {
                    auto found = facts.typeAlignments.find(id);
                    if (found == facts.typeAlignments.end()) unknown = true;
                    else strongest = std::max(strongest, BigInt(found->second));
                } else {
                    auto result = eval(id);
                    if (!result.value) unknown = true;
                    else if (!result.value->negative)
                        strongest = std::max(strongest, result.value->magnitude);
                }
            }
            if (unknown || (strongest != 0 && !check.required)) facts.incomplete = true;
            if (!unknown && strongest != 0 && check.required && strongest < *check.required)
                report(check.declaration, "alignment specifier weakens the object's natural alignment");
        }
    }
  private:
    bool nodeKind(sh_id id, string_view kind) const { return tree.nodes[id].kind == kind; }
};
} // namespace

void sh_semantic_constants(const Tree &tree, const SemanticReport &report, SemanticFacts &facts) {
    Constants(tree, report, facts).run();
}
