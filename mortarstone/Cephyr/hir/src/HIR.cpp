#include <cephyr/hir/HIR.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <limits>
#include <sstream>
#include <string>
#include <utility>

namespace cephyr::hir {
namespace {

constexpr std::uint64_t fnv_offset = 1469598103934665603ull;
constexpr std::uint64_t fnv_prime = 1099511628211ull;

bool ident_start(unsigned char c)
{
    return std::isalpha(c) || c == '_' || c == '.';
}

bool ident_continue(unsigned char c)
{
    return std::isalnum(c) || c == '_' || c == '.' || c == '$';
}

struct Token {
    enum class Kind { Ident, Local, Symbol, Number, Punct, End };

    Kind kind = Kind::End;
    std::string text;
    unsigned line = 1;
    unsigned column = 1;
};

class Lexer {
  public:
    explicit Lexer(std::string_view text) : text_(text) {}

    Token next()
    {
        skip_space();
        Token token;
        token.line = line_;
        token.column = column_;
        if (position_ >= text_.size()) {
            token.kind = Token::Kind::End;
            return token;
        }
        const char c = text_[position_];
        if (c == '%' || c == '@') {
            const Token::Kind kind = c == '%' ? Token::Kind::Local : Token::Kind::Symbol;
            const std::size_t start = position_++;
            while (position_ < text_.size() &&
                   ident_continue(static_cast<unsigned char>(text_[position_])))
                ++position_;
            token.kind = kind;
            token.text.assign(text_.substr(start, position_ - start));
            advance_columns(start, position_);
            return token;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) ||
            (c == '-' && position_ + 1 < text_.size() &&
             std::isdigit(static_cast<unsigned char>(text_[position_ + 1])))) {
            const std::size_t start = position_++;
            while (position_ < text_.size() &&
                   (std::isalnum(static_cast<unsigned char>(text_[position_])) ||
                    text_[position_] == 'x' || text_[position_] == 'X'))
                ++position_;
            token.kind = Token::Kind::Number;
            token.text.assign(text_.substr(start, position_ - start));
            advance_columns(start, position_);
            return token;
        }
        if (ident_start(static_cast<unsigned char>(c))) {
            const std::size_t start = position_++;
            while (position_ < text_.size() &&
                   ident_continue(static_cast<unsigned char>(text_[position_])))
                ++position_;
            token.kind = Token::Kind::Ident;
            token.text.assign(text_.substr(start, position_ - start));
            advance_columns(start, position_);
            return token;
        }
        constexpr std::string_view punctuation = "{}():,=";
        if (punctuation.find(c) != std::string_view::npos) {
            token.kind = Token::Kind::Punct;
            token.text.assign(1, c);
            ++position_;
            ++column_;
            return token;
        }
        token.kind = Token::Kind::Punct;
        token.text.assign(1, c);
        ++position_;
        ++column_;
        return token;
    }

  private:
    void advance_columns(std::size_t start, std::size_t end)
    {
        for (std::size_t i = start; i < end; ++i)
            ++column_;
    }

    void skip_space()
    {
        while (position_ < text_.size()) {
            const char c = text_[position_];
            if (c == ' ' || c == '\t' || c == '\r') {
                ++position_;
                ++column_;
            } else if (c == '\n') {
                ++position_;
                ++line_;
                column_ = 1;
            } else if (c == '#') {
                while (position_ < text_.size() && text_[position_] != '\n') {
                    ++position_;
                    ++column_;
                }
            } else {
                break;
            }
        }
    }

    std::string_view text_;
    std::size_t position_ = 0;
    unsigned line_ = 1;
    unsigned column_ = 1;
};

bool parse_number(std::string_view text, std::uint64_t &value)
{
    bool negative = false;
    if (!text.empty() && text.front() == '-') {
        negative = true;
        text.remove_prefix(1);
    }
    int base = 10;
    if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        text.remove_prefix(2);
    }
    std::uint64_t parsed = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed, base);
    if (result.ec != std::errc() || result.ptr != text.data() + text.size())
        return false;
    value = negative ? 0 - parsed : parsed;
    return true;
}

class Parser {
  public:
    explicit Parser(std::string_view text) : lexer_(text) { advance(); }

    bool parse(Module &module)
    {
        while (current_.kind != Token::Kind::End) {
            if (is_ident("hir")) {
                advance();
                std::uint64_t version = 0;
                if (!expect_number(version) || version != 1) {
                    error("hir.parse.version", "expected 'hir 1'");
                    return false;
                }
            } else if (is_ident("module")) {
                advance();
                // Module metadata is optional and informational in source form.
                skip_line_numbers();
            } else if (is_ident("declare")) {
                if (!parse_declaration(module))
                    return false;
            } else if (is_ident("function")) {
                if (!parse_function(module))
                    return false;
            } else {
                error("hir.parse.top-level", "expected 'hir', 'module', 'declare' or 'function'");
                return false;
            }
        }
        return errors_.empty();
    }

    std::vector<ParseError> take_errors() { return std::move(errors_); }

  private:
    void advance() { current_ = lexer_.next(); }

    bool is_ident(std::string_view text) const
    {
        return current_.kind == Token::Kind::Ident && current_.text == text;
    }

    bool is_punct(std::string_view text) const
    {
        return current_.kind == Token::Kind::Punct && current_.text == text;
    }

    void error(std::string code, std::string message)
    {
        errors_.push_back({std::move(code), std::move(message), current_.line, current_.column});
    }

    bool expect_punct(std::string_view text)
    {
        if (!is_punct(text)) {
            error("hir.parse.expected-token", "expected '" + std::string(text) + "'");
            return false;
        }
        advance();
        return true;
    }

    bool expect_number(std::uint64_t &value)
    {
        if (current_.kind != Token::Kind::Number || !parse_number(current_.text, value)) {
            error("hir.parse.expected-number", "expected an integer literal");
            return false;
        }
        advance();
        return true;
    }

    bool expect_local(std::string &name)
    {
        if (current_.kind != Token::Kind::Local) {
            error("hir.parse.expected-local", "expected a %value");
            return false;
        }
        name = current_.text;
        advance();
        return true;
    }

    bool expect_symbol(std::string &name)
    {
        if (current_.kind != Token::Kind::Symbol) {
            error("hir.parse.expected-symbol", "expected a @symbol");
            return false;
        }
        name = current_.text;
        advance();
        return true;
    }

    bool expect_type(Type &type)
    {
        if (current_.kind != Token::Kind::Ident) {
            error("hir.parse.expected-type", "expected a type");
            return false;
        }
        const auto parsed = parse_type(current_.text);
        if (!parsed) {
            error("hir.parse.unknown-type", "unknown type '" + current_.text + "'");
            return false;
        }
        type = *parsed;
        advance();
        return true;
    }

    void skip_line_numbers()
    {
        // `module N M` is accepted as informational metadata. Consume up to
        // three decimal counts; the next top-level keyword is not a number.
        for (unsigned i = 0; i < 3 && current_.kind == Token::Kind::Number; ++i)
            advance();
    }

    // Declarations ------------------------------------------------------

    bool parse_declaration(Module &module)
    {
        advance();
        Declaration declaration;
        if (!expect_symbol(declaration.name) || !expect_type(declaration.result) ||
            !expect_punct("(")) {
            return false;
        }
        if (!is_punct(")")) {
            for (;;) {
                Type type;
                if (!expect_type(type))
                    return false;
                declaration.params.push_back(type);
                if (is_punct(",")) {
                    advance();
                    continue;
                }
                break;
            }
        }
        if (!expect_punct(")"))
            return false;
        module.declarations.push_back(std::move(declaration));
        return true;
    }

    // Functions ---------------------------------------------------------

    bool parse_function(Module &module)
    {
        advance();
        Function function;
        if (!expect_symbol(function.name) || !expect_type(function.result) ||
            !expect_punct("(")) {
            return false;
        }
        if (!is_punct(")")) {
            for (;;) {
                Type type;
                std::string name;
                if (!expect_type(type) || !expect_local(name))
                    return false;
                const unsigned id = function.add_value(type, name, no_block, true);
                function.params.push_back(id);
                function.param_names.push_back(name);
                values_[name] = id;
                if (is_punct(",")) {
                    advance();
                    continue;
                }
                break;
            }
        }
        if (!expect_punct(")") || !expect_punct("{"))
            return false;

        while (!is_punct("}") && current_.kind != Token::Kind::End) {
            if (!parse_block(function))
                return false;
            if (current_.kind == Token::Kind::End) {
                error("hir.parse.unterminated-function", "function is missing '}'");
                return false;
            }
        }
        if (!expect_punct("}"))
            return false;
        if (function.blocks.empty())
            error("hir.parse.empty-function", "function has no blocks");
        module.functions.push_back(std::move(function));
        values_.clear();
        return true;
    }

    bool parse_block(Function &function)
    {
        if (current_.kind != Token::Kind::Ident) {
            error("hir.parse.expected-block", "expected a block label");
            return false;
        }
        Block block;
        block.name = current_.text;
        block.line = current_.line;
        advance();
        const unsigned block_index = static_cast<unsigned>(function.blocks.size());
        if (function.block_index.count(block.name)) {
            error("hir.parse.duplicate-block", "duplicate block '" + block.name + "'");
            return false;
        }
        function.block_index[block.name] = block_index;

        if (is_punct("(")) {
            advance();
            if (!is_punct(")")) {
                for (;;) {
                    Type type;
                    std::string name;
                    if (!expect_type(type) || !expect_local(name))
                        return false;
                    const unsigned id = function.add_value(type, name, block_index, true);
                    block.params.push_back(id);
                    if (values_.count(name)) {
                        error("hir.parse.duplicate-value", "duplicate value '" + name + "'");
                        return false;
                    }
                    values_[name] = id;
                    if (is_punct(",")) {
                        advance();
                        continue;
                    }
                    break;
                }
            }
            if (!expect_punct(")"))
                return false;
        }
        if (!expect_punct(":"))
            return false;

        while (current_.kind != Token::Kind::End && !is_punct("}")) {
            if (block.terminated)
                break;
            if (!parse_statement(function, block))
                return false;
        }
        if (!block.terminated) {
            error("hir.parse.missing-terminator", "block '" + block.name + "' has no terminator");
            return false;
        }
        function.blocks.push_back(std::move(block));
        return true;
    }

    // Statements --------------------------------------------------------

    bool parse_statement(Function &function, Block &block)
    {
        const unsigned statement_line = current_.line;
        if (current_.kind == Token::Kind::Local) {
            std::string name;
            if (!expect_local(name))
                return false;
            Type type;
            if (!expect_punct(":") || !expect_type(type) || !expect_punct("="))
                return false;
            Inst inst;
            inst.type = type;
            if (!parse_inst(inst))
                return false;
            if (!op_has_result(inst.op)) {
                error("hir.parse.unexpected-result", "operation has no result");
                return false;
            }
            if (values_.count(name)) {
                error("hir.parse.duplicate-value", "duplicate value '" + name + "'");
                return false;
            }
            const unsigned id = function.add_value(type, name, block_index(function, block), false);
            values_[name] = id;
            inst.result = id;
            inst.has_result = true;
            inst.line = statement_line;
            block.insts.push_back(std::move(inst));
            return true;
        }

        if (is_ident("call")) {
            Inst inst;
            inst.type = Type::void_type();
            if (!parse_inst(inst))
                return false;
            inst.has_result = false;
            inst.line = statement_line;
            block.insts.push_back(std::move(inst));
            return true;
        }

        if (is_ident("store")) {
            advance();
            Inst inst;
            inst.op = Op::Store;
            inst.type = Type::void_type();
            std::string pointer;
            std::string value;
            if (!expect_local(pointer) || !expect_punct(",") || !expect_local(value)) {
                return false;
            }
            inst.args = {resolve(pointer), resolve(value)};
            if (inst.args[0] == missing_value || inst.args[1] == missing_value)
                return false;
            inst.line = statement_line;
            block.insts.push_back(std::move(inst));
            return true;
        }

        if (is_ident("ret")) {
            advance();
            block.terminator = Terminator{};
            block.terminator.line = statement_line;
            if (current_.kind == Token::Kind::Local) {
                std::string value;
                if (!expect_local(value))
                    return false;
                block.terminator.kind = Terminator::Kind::Ret;
                block.terminator.value = resolve(value);
                if (block.terminator.value == missing_value)
                    return false;
            } else {
                block.terminator.kind = Terminator::Kind::RetVoid;
            }
            block.terminated = true;
            return true;
        }

        if (is_ident("br")) {
            advance();
            block.terminator = Terminator{};
            block.terminator.line = statement_line;
            block.terminator.kind = Terminator::Kind::Br;
            if (!parse_edge(block.terminator.target, block.terminator.args))
                return false;
            block.terminated = true;
            return true;
        }

        if (is_ident("cbr")) {
            advance();
            block.terminator = Terminator{};
            block.terminator.line = statement_line;
            block.terminator.kind = Terminator::Kind::CBr;
            std::string condition;
            if (!expect_local(condition))
                return false;
            block.terminator.value = resolve(condition);
            if (block.terminator.value == missing_value || !expect_punct(","))
                return false;
            if (!parse_edge(block.terminator.target, block.terminator.args) ||
                !expect_punct(","))
                return false;
            if (!parse_edge(block.terminator.false_target, block.terminator.false_args))
                return false;
            block.terminated = true;
            return true;
        }

        if (is_ident("trap") || is_ident("unreachable")) {
            advance();
            block.terminator = Terminator{};
            block.terminator.line = statement_line;
            block.terminator.kind = Terminator::Kind::Trap;
            block.terminated = true;
            return true;
        }

        error("hir.parse.expected-statement", "expected an instruction or terminator");
        return false;
    }

    bool parse_edge(std::string &target, std::vector<unsigned> &args)
    {
        if (current_.kind != Token::Kind::Ident) {
            error("hir.parse.expected-block", "expected a branch target");
            return false;
        }
        target = current_.text;
        advance();
        if (!is_punct("("))
            return true;
        advance();
        if (!is_punct(")")) {
            for (;;) {
                std::string value;
                if (!expect_local(value))
                    return false;
                const unsigned id = resolve(value);
                if (id == missing_value)
                    return false;
                args.push_back(id);
                if (is_punct(",")) {
                    advance();
                    continue;
                }
                break;
            }
        }
        return expect_punct(")");
    }

    bool parse_inst(Inst &inst)
    {
        if (current_.kind != Token::Kind::Ident) {
            error("hir.parse.expected-op", "expected an operation");
            return false;
        }
        const std::string name = current_.text;
        advance();
        if (name == "const") {
            inst.op = Op::Const;
            std::uint64_t raw = 0;
            if (!expect_number(raw))
                return false;
            inst.imm = normalize_constant(inst.type, raw);
            return true;
        }
        if (name == "call") {
            inst.op = Op::Call;
            if (!expect_symbol(inst.symbol) || !expect_punct("("))
                return false;
            if (!is_punct(")")) {
                for (;;) {
                    std::string value;
                    if (!expect_local(value))
                        return false;
                    const unsigned id = resolve(value);
                    if (id == missing_value)
                        return false;
                    inst.args.push_back(id);
                    if (is_punct(",")) {
                        advance();
                        continue;
                    }
                    break;
                }
            }
            return expect_punct(")");
        }
        inst.op = parse_op(name);
        if (inst.op == Op::Invalid) {
            error("hir.parse.unknown-op", "unknown operation '" + name + "'");
            return false;
        }
        const unsigned arity = op_arity(inst.op);
        for (unsigned i = 0; i < arity; ++i) {
            std::string value;
            if (!expect_local(value))
                return false;
            const unsigned id = resolve(value);
            if (id == missing_value)
                return false;
            inst.args.push_back(id);
            if (i + 1 != arity && !expect_punct(","))
                return false;
        }
        return true;
    }

    unsigned block_index(Function &function, const Block &block) const
    {
        const auto it = function.block_index.find(block.name);
        return it == function.block_index.end() ? static_cast<unsigned>(-1) : it->second;
    }

    unsigned resolve(std::string_view name)
    {
        const auto it = values_.find(std::string(name));
        if (it == values_.end()) {
            error("hir.parse.unbound-value", "unbound value '" + std::string(name) + "'");
            return missing_value;
        }
        return it->second;
    }

    static constexpr unsigned no_block = static_cast<unsigned>(-1);
    static constexpr unsigned missing_value = static_cast<unsigned>(-1);

    Lexer lexer_;
    Token current_;
    std::vector<ParseError> errors_;
    std::unordered_map<std::string, unsigned> values_;
    Inst inst_buffer_;
};

} // namespace

// Type ------------------------------------------------------------------

Type Type::integer(unsigned bits, bool is_signed)
{
    Type type;
    type.kind = Kind::Int;
    type.bits = static_cast<std::uint16_t>(bits);
    type.is_signed = is_signed;
    return type;
}

unsigned Type::storage_bits() const
{
    switch (kind) {
    case Kind::Void:
        return 0;
    case Kind::Int:
        return bits;
    case Kind::Ptr:
    case Kind::FuncPtr:
        return 64;
    case Kind::F32:
        return 32;
    case Kind::F64:
        return 64;
    }
    return 0;
}

bool operator==(const Type &a, const Type &b)
{
    return a.kind == b.kind && a.bits == b.bits && a.is_signed == b.is_signed;
}

std::string type_name(const Type &type)
{
    switch (type.kind) {
    case Type::Kind::Void:
        return "void";
    case Type::Kind::Ptr:
        return "ptr";
    case Type::Kind::FuncPtr:
        return "func_ptr";
    case Type::Kind::F32:
        return "f32";
    case Type::Kind::F64:
        return "f64";
    case Type::Kind::Int:
        break;
    }
    return std::string(1, type.is_signed ? 'i' : 'u') + std::to_string(type.bits);
}

std::optional<Type> parse_type(std::string_view text)
{
    if (text == "void")
        return Type::void_type();
    if (text == "ptr")
        return Type::pointer();
    if (text == "func_ptr")
        return Type::function_pointer();
    if (text == "f32")
        return Type::f32();
    if (text == "f64")
        return Type::f64();
    if (text == "bool")
        return Type::integer(1, false);
    if (text.size() < 2)
        return std::nullopt;
    const char prefix = text.front();
    if (prefix != 'i' && prefix != 'u')
        return std::nullopt;
    unsigned bits = 0;
    const auto result = std::from_chars(text.data() + 1, text.data() + text.size(), bits);
    if (result.ec != std::errc() || result.ptr != text.data() + text.size())
        return std::nullopt;
    if (bits == 0 || bits > 64)
        return std::nullopt;
    // i1 is the boolean carrier; its sign bit is the value, so treat it as
    // unsigned to keep comparison and select conditions unambiguous.
    return Type::integer(bits, prefix == 'i' && bits != 1);
}

// Op --------------------------------------------------------------------

const char *op_name(Op op)
{
    switch (op) {
    case Op::Const: return "const";
    case Op::Copy: return "copy";
    case Op::Add: return "add";
    case Op::Sub: return "sub";
    case Op::Mul: return "mul";
    case Op::DivS: return "div.s";
    case Op::DivU: return "div.u";
    case Op::RemS: return "rem.s";
    case Op::RemU: return "rem.u";
    case Op::And: return "and";
    case Op::Or: return "or";
    case Op::Xor: return "xor";
    case Op::Shl: return "shl";
    case Op::LShr: return "lshr";
    case Op::AShr: return "ashr";
    case Op::Eq: return "eq";
    case Op::Ne: return "ne";
    case Op::SLt: return "slt";
    case Op::SLtEq: return "sle";
    case Op::ULt: return "ult";
    case Op::ULtEq: return "ule";
    case Op::Select: return "select";
    case Op::ZExt: return "zext";
    case Op::SExt: return "sext";
    case Op::Trunc: return "trunc";
    case Op::PtrAdd: return "ptr.add";
    case Op::Load: return "load";
    case Op::Store: return "store";
    case Op::Call: return "call";
    case Op::Invalid: break;
    }
    return "invalid";
}

Op parse_op(std::string_view name)
{
    static constexpr std::array<std::pair<std::string_view, Op>, 26> table = {{
        {"copy", Op::Copy}, {"add", Op::Add}, {"sub", Op::Sub}, {"mul", Op::Mul},
        {"div.s", Op::DivS}, {"div.u", Op::DivU}, {"rem.s", Op::RemS},
        {"rem.u", Op::RemU}, {"and", Op::And}, {"or", Op::Or}, {"xor", Op::Xor},
        {"shl", Op::Shl}, {"lshr", Op::LShr}, {"ashr", Op::AShr}, {"eq", Op::Eq},
        {"ne", Op::Ne}, {"slt", Op::SLt}, {"sle", Op::SLtEq}, {"ult", Op::ULt},
        {"ule", Op::ULtEq}, {"select", Op::Select}, {"zext", Op::ZExt},
        {"sext", Op::SExt}, {"trunc", Op::Trunc}, {"ptr.add", Op::PtrAdd},
        {"load", Op::Load},
    }};
    for (const auto &entry : table) {
        if (entry.first == name)
            return entry.second;
    }
    return Op::Invalid;
}

unsigned op_arity(Op op)
{
    switch (op) {
    case Op::Const:
    case Op::Copy:
    case Op::ZExt:
    case Op::SExt:
    case Op::Trunc:
    case Op::Load:
        return 1;
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::DivS:
    case Op::DivU:
    case Op::RemS:
    case Op::RemU:
    case Op::And:
    case Op::Or:
    case Op::Xor:
    case Op::Shl:
    case Op::LShr:
    case Op::AShr:
    case Op::Eq:
    case Op::Ne:
    case Op::SLt:
    case Op::SLtEq:
    case Op::ULt:
    case Op::ULtEq:
    case Op::PtrAdd:
    case Op::Store:
        return 2;
    case Op::Select:
        return 3;
    case Op::Call:
    case Op::Invalid:
        return 0;
    }
    return 0;
}

bool op_has_result(Op op)
{
    return op != Op::Store && op != Op::Invalid;
}

bool op_is_terminator(Op) { return false; }

bool op_is_pure(Op op)
{
    switch (op) {
    case Op::Const:
    case Op::Copy:
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::DivS:
    case Op::DivU:
    case Op::RemS:
    case Op::RemU:
    case Op::And:
    case Op::Or:
    case Op::Xor:
    case Op::Shl:
    case Op::LShr:
    case Op::AShr:
    case Op::Eq:
    case Op::Ne:
    case Op::SLt:
    case Op::SLtEq:
    case Op::ULt:
    case Op::ULtEq:
    case Op::Select:
    case Op::ZExt:
    case Op::SExt:
    case Op::Trunc:
        return true;
    case Op::PtrAdd:
    case Op::Load:
    case Op::Store:
    case Op::Call:
    case Op::Invalid:
        return false;
    }
    return false;
}

bool op_is_commutative(Op op)
{
    switch (op) {
    case Op::Add:
    case Op::Mul:
    case Op::And:
    case Op::Or:
    case Op::Xor:
    case Op::Eq:
    case Op::Ne:
        return true;
    default:
        return false;
    }
}

bool op_is_associative(Op op)
{
    switch (op) {
    case Op::Add:
    case Op::Mul:
    case Op::And:
    case Op::Or:
    case Op::Xor:
        return true;
    default:
        return false;
    }
}

bool op_is_memory(Op op)
{
    return op == Op::Load || op == Op::Store || op == Op::Call;
}

// Module ----------------------------------------------------------------

unsigned Function::add_value(Type type, std::string name, unsigned block, bool is_parameter)
{
    const unsigned id = static_cast<unsigned>(values.size());
    values.push_back({type, std::move(name), block, is_parameter});
    return id;
}

std::optional<unsigned> Function::block_of(std::string_view name) const
{
    const auto it = block_index.find(std::string(name));
    if (it == block_index.end())
        return std::nullopt;
    return it->second;
}

const Declaration *Module::find_declaration(std::string_view name) const
{
    for (const auto &declaration : declarations) {
        if (declaration.name == name)
            return &declaration;
    }
    return nullptr;
}

const Function *Module::find_function(std::string_view name) const
{
    for (const auto &function : functions) {
        if (function.name == name)
            return &function;
    }
    return nullptr;
}

Function *Module::find_function(std::string_view name)
{
    for (auto &function : functions) {
        if (function.name == name)
            return &function;
    }
    return nullptr;
}

// Parse -----------------------------------------------------------------

ParseResult parse_module(std::string_view text)
{
    ParseResult result;
    Parser parser(text);
    result.ok = parser.parse(result.module);
    result.errors = parser.take_errors();
    if (!result.errors.empty())
        result.ok = false;
    return result;
}

// Print -----------------------------------------------------------------

std::string print_type(const Type &type)
{
    return type_name(type);
}

std::string print_inst(const Function &function, const Inst &inst)
{
    std::ostringstream out;
    out << op_name(inst.op);
    if (inst.op == Op::Const) {
        out << ' ' << format_constant(inst.type, inst.imm);
        return out.str();
    }
    if (inst.op == Op::Call) {
        out << ' ' << inst.symbol << '(';
        for (std::size_t i = 0; i < inst.args.size(); ++i) {
            if (i)
                out << ", ";
            out << function.values[inst.args[i]].name;
        }
        out << ')';
        return out.str();
    }
    for (std::size_t i = 0; i < inst.args.size(); ++i) {
        if (i)
            out << ", ";
        else
            out << ' ';
        out << function.values[inst.args[i]].name;
    }
    return out.str();
}

std::string print_function(const Function &function)
{
    Module module;
    module.functions.push_back(function);
    return print_module(module);
}

std::string print_module(const Module &module)
{
    std::ostringstream out;
    out << "hir 1\n";
    std::size_t declarations = module.declarations.size();
    out << "module " << module.functions.size() << ' ' << declarations << '\n';
    for (const auto &declaration : module.declarations) {
        out << "declare " << declaration.name << ' ' << print_type(declaration.result) << " (";
        for (std::size_t i = 0; i < declaration.params.size(); ++i) {
            if (i)
                out << ", ";
            out << print_type(declaration.params[i]);
        }
        out << ")\n";
    }

    for (const auto &function : module.functions) {
        out << "function " << function.name << ' ' << print_type(function.result) << " (";
        for (std::size_t i = 0; i < function.params.size(); ++i) {
            if (i)
                out << ", ";
            const auto &value = function.values[function.params[i]];
            out << print_type(value.type) << ' ' << value.name;
        }
        out << ") {\n";

        for (const auto &block : function.blocks) {
            out << "  " << block.name;
            if (!block.params.empty()) {
                out << '(';
                for (std::size_t i = 0; i < block.params.size(); ++i) {
                    if (i)
                        out << ", ";
                    const auto &value = function.values[block.params[i]];
                    out << print_type(value.type) << ' ' << value.name;
                }
                out << ')';
            }
            out << ":\n";
            for (const auto &inst : block.insts) {
                out << "    ";
                if (inst.has_result && inst.result < function.values.size()) {
                    const auto &value = function.values[inst.result];
                    out << value.name << ": " << print_type(value.type) << " = ";
                }
                out << print_inst(function, inst) << '\n';
            }
            switch (block.terminator.kind) {
            case Terminator::Kind::Ret:
                out << "    ret " << function.values[block.terminator.value].name << '\n';
                break;
            case Terminator::Kind::RetVoid:
                out << "    ret\n";
                break;
            case Terminator::Kind::Br:
                out << "    br " << block.terminator.target;
                if (!block.terminator.args.empty()) {
                    out << '(';
                    for (std::size_t i = 0; i < block.terminator.args.size(); ++i) {
                        if (i)
                            out << ", ";
                        out << function.values[block.terminator.args[i]].name;
                    }
                    out << ')';
                }
                out << '\n';
                break;
            case Terminator::Kind::CBr:
                out << "    cbr " << function.values[block.terminator.value].name << ", "
                    << block.terminator.target;
                if (!block.terminator.args.empty()) {
                    out << '(';
                    for (std::size_t i = 0; i < block.terminator.args.size(); ++i) {
                        if (i)
                            out << ", ";
                        out << function.values[block.terminator.args[i]].name;
                    }
                    out << ')';
                }
                out << ", " << block.terminator.false_target;
                if (!block.terminator.false_args.empty()) {
                    out << '(';
                    for (std::size_t i = 0; i < block.terminator.false_args.size(); ++i) {
                        if (i)
                            out << ", ";
                        out << function.values[block.terminator.false_args[i]].name;
                    }
                    out << ')';
                }
                out << '\n';
                break;
            case Terminator::Kind::Trap:
                out << "    trap\n";
                break;
            case Terminator::Kind::Invalid:
                out << "    trap\n";
                break;
            }
        }
        out << "}\n";
    }
    return out.str();
}

// Normalization ---------------------------------------------------------

std::uint64_t mask_for(const Type &type)
{
    const unsigned bits = type.storage_bits();
    if (bits == 0)
        return 0;
    if (bits >= 64)
        return ~0ull;
    return (1ull << bits) - 1ull;
}

std::uint64_t normalize_constant(const Type &type, std::uint64_t raw)
{
    return raw & mask_for(type);
}

bool constant_is_negative(const Type &type, std::uint64_t bits)
{
    if (!type.is_signed || type.storage_bits() == 0 || type.storage_bits() >= 64)
        return type.is_signed && (bits >> 63) != 0;
    return ((bits >> (type.storage_bits() - 1)) & 1) != 0;
}

std::int64_t constant_as_signed(const Type &type, std::uint64_t bits)
{
    const unsigned width = type.storage_bits() == 0 ? 64 : type.storage_bits();
    const std::uint64_t value = normalize_constant(type, bits);
    if (width >= 64)
        return static_cast<std::int64_t>(value);
    const std::uint64_t sign = 1ull << (width - 1);
    if ((value & sign) == 0)
        return static_cast<std::int64_t>(value);
    return static_cast<std::int64_t>(value | ~mask_for(type));
}

std::string format_constant(const Type &type, std::uint64_t bits)
{
    if (type.is_signed) {
        const std::int64_t value = constant_as_signed(type, bits);
        return std::to_string(value);
    }
    return std::to_string(normalize_constant(type, bits));
}

bool is_power_of_two(std::uint64_t value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

std::uint64_t hash_bytes(std::string_view text)
{
    std::uint64_t hash = fnv_offset;
    for (const unsigned char c : text) {
        hash ^= c;
        hash *= fnv_prime;
    }
    return hash;
}

std::uint64_t hash_function(const Function &function)
{
    std::string text = print_module(Module{{}, {function}});
    return hash_bytes(text);
}

} // namespace cephyr::hir
