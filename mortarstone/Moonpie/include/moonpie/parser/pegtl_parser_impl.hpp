#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <tao/pegtl.hpp>

#include "pegtl_parser.hpp"

namespace moonpie::parser {

namespace detail {

inline SourceSpan make_span(const tao::pegtl::position& begin, const tao::pegtl::position& end) {
    return SourceSpan{
        SourcePosition{begin.byte - 1, begin.line, begin.column},
        SourcePosition{end.byte - 1, end.line, end.column}
    };
}

inline tao::pegtl::position advance_position(tao::pegtl::position position, std::string_view text) {
    for (const char ch : text) {
        ++position.byte;
        if (ch == '\n') {
            ++position.line;
            position.column = 1;
        } else {
            ++position.column;
        }
    }
    return position;
}

inline SourceSpan merge_span(const ASTNode& first, const ASTNode& second) {
    return SourceSpan{first.span.begin, second.span.end};
}

inline bool is_lua_space(const unsigned char ch) {
    return std::isspace(ch) != 0;
}

template <typename Input, tao::pegtl::rewind_mode RewindMode>
bool match_long_bracket(Input& input, const std::size_t prefix_length = 0) {
    auto rewind = input.template auto_rewind<RewindMode>();
    if (input.size() < prefix_length + 2) {
        return rewind(false);
    }

    for (std::size_t index = 0; index < prefix_length; ++index) {
        if (input.peek_char(index) != '-') {
            return rewind(false);
        }
    }
    input.bump_in_this_line(prefix_length);

    if (input.peek_char() != '[') {
        return rewind(false);
    }
    input.bump_in_this_line();

    std::size_t level = 0;
    while (!input.empty() && input.peek_char() == '=') {
        ++level;
        input.bump_in_this_line();
    }

    if (input.empty() || input.peek_char() != '[') {
        return rewind(false);
    }
    input.bump_in_this_line();

    while (!input.empty()) {
        const char ch = input.peek_char();
        if (ch == ']') {
            std::size_t offset = 1;
            while ((offset <= level) && (offset < input.size()) && input.peek_char(offset) == '=') {
                ++offset;
            }
            if ((offset == level + 1) && (offset < input.size()) && input.peek_char(offset) == ']') {
                input.bump_in_this_line(offset + 1);
                return rewind(true);
            }
            input.bump_in_this_line();
            continue;
        }

        if (ch == '\r') {
            if ((input.size() > 1) && (input.peek_char(1) == '\n')) {
                input.bump_to_next_line(2);
            } else {
                input.bump_to_next_line();
            }
            continue;
        }

        if (ch == '\n') {
            if ((input.size() > 1) && (input.peek_char(1) == '\r')) {
                input.bump_to_next_line(2);
            } else {
                input.bump_to_next_line();
            }
            continue;
        }

        input.bump_in_this_line();
    }

    return rewind(false);
}

template <char Delimiter, typename Input, tao::pegtl::rewind_mode RewindMode>
bool match_short_string(Input& input) {
    auto rewind = input.template auto_rewind<RewindMode>();
    if (input.empty() || input.peek_char() != Delimiter) {
        return rewind(false);
    }
    input.bump_in_this_line();

    while (!input.empty()) {
        const char ch = input.peek_char();
        if (ch == Delimiter) {
            input.bump_in_this_line();
            return rewind(true);
        }

        if (ch == '\\') {
            input.bump_in_this_line();
            if (input.empty()) {
                return rewind(false);
            }

            const char escaped = input.peek_char();
            if (escaped == '\r') {
                if ((input.size() > 1) && input.peek_char(1) == '\n') {
                    input.bump_to_next_line(2);
                } else {
                    input.bump_to_next_line();
                }
                continue;
            }
            if (escaped == '\n') {
                if ((input.size() > 1) && input.peek_char(1) == '\r') {
                    input.bump_to_next_line(2);
                } else {
                    input.bump_to_next_line();
                }
                continue;
            }
            input.bump_in_this_line();
            if (escaped == 'z') {
                while (!input.empty()) {
                    const char ws = input.peek_char();
                    if (!is_lua_space(static_cast<unsigned char>(ws))) {
                        break;
                    }
                    if (ws == '\r') {
                        if ((input.size() > 1) && input.peek_char(1) == '\n') {
                            input.bump_to_next_line(2);
                        } else {
                            input.bump_to_next_line();
                        }
                    } else if (ws == '\n') {
                        if ((input.size() > 1) && input.peek_char(1) == '\r') {
                            input.bump_to_next_line(2);
                        } else {
                            input.bump_to_next_line();
                        }
                    } else {
                        input.bump_in_this_line();
                    }
                }
            }
            continue;
        }

        if (ch == '\r' || ch == '\n') {
            return rewind(false);
        }

        input.bump_in_this_line();
    }

    return rewind(false);
}

inline std::string normalize_long_bracket_literal(std::string_view token) {
    std::size_t opening_end = 1;
    while ((opening_end < token.size()) && token[opening_end] == '=') {
        ++opening_end;
    }
    ++opening_end;  // trailing '['

    std::size_t closing_begin = token.size() - 1;
    while ((closing_begin > 0) && token[closing_begin - 1] == '=') {
        --closing_begin;
    }
    --closing_begin;  // leading ']'

    std::string value;
    bool skipped_initial_newline = false;
    for (std::size_t index = opening_end; index < closing_begin; ++index) {
        const char ch = token[index];
        if (!skipped_initial_newline) {
            skipped_initial_newline = true;
            if (ch == '\r') {
                if ((index + 1 < closing_begin) && token[index + 1] == '\n') {
                    ++index;
                }
                continue;
            }
            if (ch == '\n') {
                if ((index + 1 < closing_begin) && token[index + 1] == '\r') {
                    ++index;
                }
                continue;
            }
        }
        skipped_initial_newline = true;

        if (ch == '\r') {
            if ((index + 1 < closing_begin) && token[index + 1] == '\n') {
                ++index;
            }
            value.push_back('\n');
        } else if (ch == '\n') {
            if ((index + 1 < closing_begin) && token[index + 1] == '\r') {
                ++index;
            }
            value.push_back('\n');
        } else {
            value.push_back(ch);
        }
    }
    return value;
}

inline int hex_digit_value(const char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return 10 + (ch - 'a');
    }
    if (ch >= 'A' && ch <= 'F') {
        return 10 + (ch - 'A');
    }
    return -1;
}

inline void append_utf8_codepoint(std::string& value, std::uint32_t codepoint) {
    if (codepoint <= 0x7FU) {
        value.push_back(static_cast<char>(codepoint));
        return;
    }
    if (codepoint <= 0x7FFU) {
        value.push_back(static_cast<char>(0xC0U | (codepoint >> 6U)));
        value.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
        return;
    }
    if (codepoint <= 0xFFFFU) {
        value.push_back(static_cast<char>(0xE0U | (codepoint >> 12U)));
        value.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
        value.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
        return;
    }
    if (codepoint <= 0x1FFFFFU) {
        value.push_back(static_cast<char>(0xF0U | (codepoint >> 18U)));
        value.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3FU)));
        value.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
        value.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
        return;
    }
    if (codepoint <= 0x3FFFFFFU) {
        value.push_back(static_cast<char>(0xF8U | (codepoint >> 24U)));
        value.push_back(static_cast<char>(0x80U | ((codepoint >> 18U) & 0x3FU)));
        value.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3FU)));
        value.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
        value.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
        return;
    }
    value.push_back(static_cast<char>(0xFCU | (codepoint >> 30U)));
    value.push_back(static_cast<char>(0x80U | ((codepoint >> 24U) & 0x3FU)));
    value.push_back(static_cast<char>(0x80U | ((codepoint >> 18U) & 0x3FU)));
    value.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3FU)));
    value.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
    value.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
}

inline std::string decode_short_string_literal(std::string_view token) {
    if (token.size() < 2) {
        throw ParseError("invalid string literal");
    }

    std::string value;
    value.reserve(token.size() - 2);

    for (std::size_t index = 1; index + 1 < token.size(); ++index) {
        const char ch = token[index];
        if (ch != '\\') {
            value.push_back(ch);
            continue;
        }

        ++index;
        if (index + 1 > token.size()) {
            throw ParseError("unterminated escape sequence");
        }

        const char escape = token[index];
        switch (escape) {
            case 'a': value.push_back('\a'); break;
            case 'b': value.push_back('\b'); break;
            case 'f': value.push_back('\f'); break;
            case 'n': value.push_back('\n'); break;
            case 'r': value.push_back('\r'); break;
            case 't': value.push_back('\t'); break;
            case 'v': value.push_back('\v'); break;
            case '\\': value.push_back('\\'); break;
            case '"': value.push_back('"'); break;
            case '\'': value.push_back('\''); break;
            case '\n':
                value.push_back('\n');
                break;
            case '\r':
                value.push_back('\n');
                if ((index + 1 < token.size() - 1) && token[index + 1] == '\n') {
                    ++index;
                }
                break;
            case 'z':
                while ((index + 1 < token.size() - 1) &&
                       is_lua_space(static_cast<unsigned char>(token[index + 1]))) {
                    ++index;
                }
                break;
            case 'x': {
                if (index + 2 >= token.size() - 1) {
                    throw ParseError("invalid hexadecimal escape sequence");
                }
                const int high = hex_digit_value(token[index + 1]);
                const int low = hex_digit_value(token[index + 2]);
                if (high < 0 || low < 0) {
                    throw ParseError("invalid hexadecimal escape sequence");
                }
                value.push_back(static_cast<char>((high << 4) | low));
                index += 2;
                break;
            }
            case 'u': {
                if ((index + 1 >= token.size() - 1) || token[index + 1] != '{') {
                    throw ParseError("invalid unicode escape sequence");
                }
                index += 2;
                if ((index >= token.size() - 1) || token[index] == '}') {
                    throw ParseError("invalid unicode escape sequence");
                }
                std::uint32_t codepoint = 0;
                while ((index < token.size() - 1) && token[index] != '}') {
                    const int digit = hex_digit_value(token[index]);
                    if (digit < 0) {
                        throw ParseError("invalid unicode escape sequence");
                    }
                    codepoint = (codepoint << 4U) | static_cast<std::uint32_t>(digit);
                    if (codepoint >= 0x80000000U) {
                        throw ParseError("unicode escape code point out of range");
                    }
                    ++index;
                }
                if ((index >= token.size() - 1) || token[index] != '}') {
                    throw ParseError("invalid unicode escape sequence");
                }
                append_utf8_codepoint(value, codepoint);
                break;
            }
            default:
                if (escape >= '0' && escape <= '9') {
                    int byte = escape - '0';
                    std::size_t digits = 1;
                    while ((digits < 3) &&
                           (index + 1 < token.size() - 1) &&
                           token[index + 1] >= '0' &&
                           token[index + 1] <= '9') {
                        ++index;
                        ++digits;
                        byte = (byte * 10) + (token[index] - '0');
                    }
                    if (byte > 255) {
                        throw ParseError("decimal escape sequence out of range");
                    }
                    value.push_back(static_cast<char>(byte));
                    break;
                }
                throw ParseError("invalid escape sequence");
        }
    }

    return value;
}

template <typename ParentT>
ASTNode* adopt_child(ParentT& parent, std::unique_ptr<ASTNode> child) {
    child->parent = &parent;
    auto* raw = child.get();
    parent.children.push_back(std::move(child));
    return raw;
}

inline void append_argument(CallExpressionNode& call, std::unique_ptr<ASTNode> argument) {
    auto* raw = adopt_child(call, std::move(argument));
    call.arguments.push_back(raw);
}

inline std::unique_ptr<BlockNode> into_block(std::unique_ptr<ASTNode> node) {
    if (auto* block = dynamic_cast<BlockNode*>(node.get()); block != nullptr) {
        node.release();
        return std::unique_ptr<BlockNode>(block);
    }

    auto wrapper = std::make_unique<BlockNode>(node->span);
    adopt_child(*wrapper, std::move(node));
    return wrapper;
}

namespace pegtl_grammar {

namespace pegtl = tao::pegtl;
namespace ascii = tao::pegtl::ascii;

template <char... Cs>
using one = pegtl::one<Cs...>;

struct long_comment {
    template <pegtl::apply_mode A, pegtl::rewind_mode M, template <class...> class Action, template <class...> class Control, class Input, class... States>
    static bool match(Input& input, States&&...) {
        return detail::match_long_bracket<Input, M>(input, 2);
    }
};
struct line_comment : pegtl::if_must<TAO_PEGTL_STRING("--"), pegtl::until<pegtl::eolf>> {};
struct ws_unit : pegtl::sor<long_comment, line_comment, ascii::space> {};
struct spacing : pegtl::star<ws_unit> {};
struct req_spacing : pegtl::plus<ws_unit> {};
template <typename Rule>
using pad = pegtl::pad<Rule, ws_unit>;

struct keyword_end : pegtl::not_at<pegtl::sor<ascii::alnum, one<'_'>>> {};
template <typename Keyword>
using keyword = pegtl::seq<Keyword, keyword_end>;

struct kw_and_text : TAO_PEGTL_STRING("and") {};
struct kw_break_text : TAO_PEGTL_STRING("break") {};
struct kw_do_text : TAO_PEGTL_STRING("do") {};
struct kw_else_text : TAO_PEGTL_STRING("else") {};
struct kw_elseif_text : TAO_PEGTL_STRING("elseif") {};
struct kw_end_text : TAO_PEGTL_STRING("end") {};
struct kw_false_text : TAO_PEGTL_STRING("false") {};
struct kw_for_text : TAO_PEGTL_STRING("for") {};
struct kw_function_text : TAO_PEGTL_STRING("function") {};
struct kw_goto_text : TAO_PEGTL_STRING("goto") {};
struct kw_if_text : TAO_PEGTL_STRING("if") {};
struct kw_in_text : TAO_PEGTL_STRING("in") {};
struct kw_local_text : TAO_PEGTL_STRING("local") {};
struct kw_nil_text : TAO_PEGTL_STRING("nil") {};
struct kw_not_text : TAO_PEGTL_STRING("not") {};
struct kw_or_text : TAO_PEGTL_STRING("or") {};
struct kw_repeat_text : TAO_PEGTL_STRING("repeat") {};
struct kw_return_text : TAO_PEGTL_STRING("return") {};
struct kw_then_text : TAO_PEGTL_STRING("then") {};
struct kw_true_text : TAO_PEGTL_STRING("true") {};
struct kw_until_text : TAO_PEGTL_STRING("until") {};
struct kw_while_text : TAO_PEGTL_STRING("while") {};

struct kw_and : keyword<kw_and_text> {};
struct kw_break : keyword<kw_break_text> {};
struct kw_do : keyword<kw_do_text> {};
struct kw_else : keyword<kw_else_text> {};
struct kw_elseif : keyword<kw_elseif_text> {};
struct kw_end : keyword<kw_end_text> {};
struct kw_false : keyword<kw_false_text> {};
struct kw_for : keyword<kw_for_text> {};
struct kw_function : keyword<kw_function_text> {};
struct kw_goto : keyword<kw_goto_text> {};
struct kw_if : keyword<kw_if_text> {};
struct kw_in : keyword<kw_in_text> {};
struct kw_local : keyword<kw_local_text> {};
struct kw_nil : keyword<kw_nil_text> {};
struct kw_not : keyword<kw_not_text> {};
struct kw_or : keyword<kw_or_text> {};
struct kw_repeat : keyword<kw_repeat_text> {};
struct kw_return : keyword<kw_return_text> {};
struct kw_then : keyword<kw_then_text> {};
struct kw_true : keyword<kw_true_text> {};
struct kw_until : keyword<kw_until_text> {};
struct kw_while : keyword<kw_while_text> {};

struct identifier_start : pegtl::sor<ascii::alpha, one<'_'>> {};
struct identifier_continue : pegtl::sor<ascii::alnum, one<'_'>> {};
struct identifier_text : pegtl::seq<identifier_start, pegtl::star<identifier_continue>> {};
struct reserved_word : pegtl::sor<
    kw_and, kw_break, kw_do, kw_else, kw_elseif, kw_end, kw_false, kw_for,
    kw_function, kw_goto, kw_if, kw_in, kw_local, kw_nil, kw_not, kw_or,
    kw_repeat, kw_return, kw_then, kw_true, kw_until, kw_while> {};
struct identifier : pegtl::seq<pegtl::not_at<reserved_word>, identifier_text> {};

struct decimal_digit : ascii::digit {};
struct hex_digit : pegtl::xdigit {};
struct hex_prefix : pegtl::sor<TAO_PEGTL_STRING("0x"), TAO_PEGTL_STRING("0X")> {};
struct sign : one<'+', '-'> {};
struct decimal_exponent : pegtl::seq<one<'e', 'E'>, pegtl::opt<sign>, pegtl::plus<decimal_digit>> {};
struct hex_exponent : pegtl::seq<one<'p', 'P'>, pegtl::opt<sign>, pegtl::plus<decimal_digit>> {};
struct decimal_fraction_a : pegtl::seq<pegtl::plus<decimal_digit>, one<'.'>, pegtl::star<decimal_digit>> {};
struct decimal_fraction_b : pegtl::seq<pegtl::star<decimal_digit>, one<'.'>, pegtl::plus<decimal_digit>> {};
struct decimal_int : pegtl::plus<decimal_digit> {};
struct decimal_body : pegtl::seq<pegtl::sor<decimal_fraction_a, decimal_fraction_b, decimal_int>, pegtl::opt<decimal_exponent>> {};
struct hex_fraction : pegtl::opt<pegtl::seq<one<'.'>, pegtl::star<hex_digit>>> {};
struct hex_body : pegtl::seq<hex_prefix, pegtl::plus<hex_digit>, hex_fraction, pegtl::opt<hex_exponent>> {};
struct numeral : pegtl::seq<pegtl::sor<hex_body, decimal_body>, pegtl::not_at<identifier_continue>> {};

struct short_string_single {
    template <pegtl::apply_mode A, pegtl::rewind_mode M, template <class...> class Action, template <class...> class Control, class Input, class... States>
    static bool match(Input& input, States&&...) {
        return detail::match_short_string<'\'', Input, M>(input);
    }
};
struct short_string_double {
    template <pegtl::apply_mode A, pegtl::rewind_mode M, template <class...> class Action, template <class...> class Control, class Input, class... States>
    static bool match(Input& input, States&&...) {
        return detail::match_short_string<'"', Input, M>(input);
    }
};
struct long_literal_string {
    template <pegtl::apply_mode A, pegtl::rewind_mode M, template <class...> class Action, template <class...> class Control, class Input, class... States>
    static bool match(Input& input, States&&...) {
        return detail::match_long_bracket<Input, M>(input);
    }
};
struct literal_string : pegtl::sor<long_literal_string, short_string_single, short_string_double> {};

struct expr;
struct block;
struct prefixexp;
struct functioncall;
struct var;
struct tableconstructor;
struct functiondef;
struct args;
struct stat;
struct retstat;
struct local_function_name;

struct explist_tail : pegtl::seq<pad<one<','>>, expr> {};
struct explist : pegtl::seq<expr, pegtl::star<explist_tail>> {};

struct name_list_tail : pegtl::seq<pad<one<','>>, identifier> {};
struct namelist : pegtl::seq<identifier, pegtl::star<name_list_tail>> {};

struct attrib : pegtl::opt<pegtl::seq<pad<one<'<'>>, identifier, pad<one<'>'>>>> {};
struct attname : pegtl::seq<identifier, attrib> {};
struct attnamelist_tail : pegtl::seq<pad<one<','>>, attname> {};
struct attnamelist : pegtl::seq<attname, pegtl::star<attnamelist_tail>> {};

struct parlist_tail : pegtl::seq<pad<one<','>>, identifier> {};
struct parnamelist : pegtl::seq<identifier, pegtl::star<parlist_tail>> {};
struct vararg_token : TAO_PEGTL_STRING("...") {};
struct parlist : pegtl::sor<
    pegtl::seq<parnamelist, pegtl::opt<pegtl::seq<pad<one<','>>, vararg_token>>>,
    vararg_token> {};
struct funcbody : pegtl::seq<pad<one<'('>>, pegtl::opt<parlist>, pad<one<')'>>, block, pad<kw_end>> {};
struct functiondef : pegtl::seq<kw_function, spacing, funcbody> {};

struct fieldsep : pad<one<',', ';'>> {};
struct field;
struct fieldlist_tail : pegtl::seq<fieldsep, field> {};
struct field_name_assign : pegtl::seq<identifier, pad<one<'='>>, expr> {};
struct field_index_assign : pegtl::seq<pad<one<'['>>, expr, pad<one<']'>>, pad<one<'='>>, expr> {};
struct field : pegtl::sor<field_index_assign, field_name_assign, expr> {};
struct fieldlist : pegtl::seq<field, pegtl::star<fieldlist_tail>, pegtl::opt<fieldsep>> {};
struct tableconstructor : pegtl::seq<pad<one<'{'>>, pegtl::opt<fieldlist>, pad<one<'}'>>> {};

struct nil_expr : kw_nil {};
struct false_expr : kw_false {};
struct true_expr : kw_true {};
struct vararg_expr : vararg_token {};
struct group_expr : pegtl::seq<pad<one<'('>>, expr, pad<one<')'>>> {};
struct atom_expr : pegtl::sor<
    group_expr,
    functiondef,
    tableconstructor,
    numeral,
    literal_string,
    nil_expr,
    true_expr,
    false_expr,
    vararg_expr,
    identifier> {};

struct call_open : pad<one<'('>> {};
struct call_close : pad<one<')'>> {};
struct args_list : pegtl::seq<call_open, pegtl::opt<explist>, call_close> {};
struct method_args_list : pegtl::seq<call_open, pegtl::opt<explist>, call_close> {};
struct args : pegtl::sor<args_list, tableconstructor, literal_string> {};
struct index_suffix : pegtl::seq<pad<one<'['>>, expr, pad<one<']'>>> {};
struct member_suffix : pegtl::seq<pad<one<'.'>>, identifier> {};
struct call_suffix : args {};
struct method_args : pegtl::sor<method_args_list, tableconstructor, literal_string> {};
struct method_call_suffix : pegtl::seq<pad<one<':'>>, identifier, method_args> {};
struct suffix : pegtl::sor<method_call_suffix, call_suffix, index_suffix, member_suffix> {};
struct prefixexp : pegtl::seq<atom_expr, pegtl::star<suffix>> {};
struct functioncall : pegtl::seq<atom_expr, pegtl::plus<pegtl::sor<method_call_suffix, call_suffix>>> {};
struct var : pegtl::seq<atom_expr, pegtl::star<pegtl::sor<index_suffix, member_suffix>>> {};

struct unary_atom;
struct unary_neg : pegtl::seq<one<'-'>, spacing, unary_atom> {};
struct unary_not : pegtl::seq<kw_not, req_spacing, unary_atom> {};
struct unary_len : pegtl::seq<one<'#'>, spacing, unary_atom> {};
struct unary_bitnot : pegtl::seq<one<'~'>, spacing, unary_atom> {};
struct unary_atom : pegtl::sor<unary_not, unary_neg, unary_len, unary_bitnot, prefixexp> {};

struct op_pow : one<'^'> {};
struct pow_expr;
struct pow_tail : pegtl::seq<spacing, op_pow, spacing, pow_expr> {};
struct pow_expr : pegtl::seq<unary_atom, pegtl::opt<pow_tail>> {};

struct op_mul : pegtl::sor<TAO_PEGTL_STRING("//"), one<'*', '/', '%'> > {};
struct mul_rhs : pegtl::seq<spacing, op_mul, spacing, pow_expr> {};
struct mul_expr : pegtl::seq<pow_expr, pegtl::star<mul_rhs>> {};

struct op_addsub : one<'+', '-'> {};
struct add_rhs : pegtl::seq<spacing, op_addsub, spacing, mul_expr> {};
struct add_expr : pegtl::seq<mul_expr, pegtl::star<add_rhs>> {};

struct op_concat : TAO_PEGTL_STRING("..") {};
struct concat_expr;
struct concat_tail : pegtl::seq<spacing, op_concat, spacing, concat_expr> {};
struct concat_expr : pegtl::seq<add_expr, pegtl::opt<concat_tail>> {};

struct op_shift : pegtl::sor<TAO_PEGTL_STRING("<<"), TAO_PEGTL_STRING(">>")> {};
struct shift_rhs : pegtl::seq<spacing, op_shift, spacing, concat_expr> {};
struct shift_expr : pegtl::seq<concat_expr, pegtl::star<shift_rhs>> {};

struct op_bitand : one<'&'> {};
struct bitand_rhs : pegtl::seq<spacing, op_bitand, spacing, shift_expr> {};
struct bitand_expr : pegtl::seq<shift_expr, pegtl::star<bitand_rhs>> {};

struct op_bitxor : one<'~'> {};
struct bitxor_rhs : pegtl::seq<spacing, op_bitxor, spacing, bitand_expr> {};
struct bitxor_expr : pegtl::seq<bitand_expr, pegtl::star<bitxor_rhs>> {};

struct op_bitor : one<'|'> {};
struct bitor_rhs : pegtl::seq<spacing, op_bitor, spacing, bitxor_expr> {};
struct bitor_expr : pegtl::seq<bitxor_expr, pegtl::star<bitor_rhs>> {};

struct op_cmp : pegtl::sor<TAO_PEGTL_STRING("=="), TAO_PEGTL_STRING("~="), TAO_PEGTL_STRING("<="), TAO_PEGTL_STRING(">="), one<'<'>, one<'>'>> {};
struct cmp_rhs : pegtl::seq<spacing, op_cmp, spacing, bitor_expr> {};
struct cmp_expr : pegtl::seq<bitor_expr, pegtl::star<cmp_rhs>> {};

struct and_rhs : pegtl::seq<spacing, kw_and, spacing, cmp_expr> {};
struct and_expr : pegtl::seq<cmp_expr, pegtl::star<and_rhs>> {};

struct or_rhs : pegtl::seq<spacing, kw_or, spacing, and_expr> {};
struct expr : pegtl::seq<and_expr, pegtl::star<or_rhs>> {};

struct label : pegtl::seq<TAO_PEGTL_STRING("::"), pad<identifier>, TAO_PEGTL_STRING("::")> {};
struct goto_stat : pegtl::seq<kw_goto, req_spacing, identifier> {};
struct do_stat : pegtl::seq<kw_do, spacing, block, pad<kw_end>> {};
struct while_stat : pegtl::seq<kw_while, req_spacing, expr, req_spacing, kw_do, spacing, block, pad<kw_end>> {};
struct repeat_stat : pegtl::seq<kw_repeat, spacing, block, pad<kw_until>, expr> {};
struct if_then_clause : pegtl::seq<kw_if, req_spacing, expr, req_spacing, kw_then, spacing, block> {};
struct elseif_clause : pegtl::seq<pad<kw_elseif>, expr, pad<kw_then>, block> {};
struct else_clause : pegtl::seq<pad<kw_else>, block> {};
struct if_stat : pegtl::seq<if_then_clause, pegtl::star<elseif_clause>, pegtl::opt<else_clause>, pad<kw_end>> {};
struct for_num_stat : pegtl::seq<kw_for, req_spacing, identifier, pad<one<'='>>, expr, pad<one<','>>, expr, pegtl::opt<pegtl::seq<pad<one<','>>, expr>>, req_spacing, kw_do, spacing, block, pad<kw_end>> {};
struct for_in_stat : pegtl::seq<kw_for, req_spacing, namelist, req_spacing, kw_in, req_spacing, explist, req_spacing, kw_do, spacing, block, pad<kw_end>> {};
struct funcname_tail : pegtl::star<pegtl::seq<pad<one<'.'>>, identifier>> {};
struct funcname_method : pegtl::opt<pegtl::seq<pad<one<':'>>, identifier>> {};
struct funcname : pegtl::seq<identifier, funcname_tail, funcname_method> {};
struct function_stat : pegtl::seq<kw_function, req_spacing, funcname, spacing, funcbody> {};
struct local_function_name : identifier {};
struct local_function_stat : pegtl::seq<kw_local, req_spacing, kw_function, req_spacing, local_function_name, spacing, funcbody> {};
struct varlist_tail : pegtl::seq<pad<one<','>>, var> {};
struct varlist : pegtl::seq<var, pegtl::star<varlist_tail>> {};
struct assign_stat : pegtl::seq<varlist, pad<one<'='>>, explist> {};
struct local_decl : pegtl::seq<kw_local, req_spacing, attnamelist, pegtl::opt<pegtl::seq<pad<one<'='>>, explist>>> {};
struct expr_stmt : functioncall {};
struct break_stat : kw_break {};
struct empty_stat : one<';'> {};

struct stat : pegtl::sor<
    empty_stat, local_decl, expr_stmt, assign_stat, label, break_stat, goto_stat,
    do_stat, while_stat, repeat_stat, if_stat, for_num_stat, for_in_stat,
    function_stat, local_function_stat> {};

struct retstat : pegtl::seq<kw_return, pegtl::opt<req_spacing, explist>, pegtl::opt<pad<one<';'>>>> {};
struct block : pegtl::seq<spacing, pegtl::star<stat, spacing>, pegtl::opt<retstat, spacing>> {};
struct shebang : pegtl::seq<one<'#'>, pegtl::until<pegtl::eolf>> {};
struct chunk : pegtl::seq<pegtl::opt<shebang>, spacing, block, pegtl::eof> {};

} // namespace pegtl_grammar

struct ParseState {
    using NodePtr = std::unique_ptr<ASTNode>;
    struct FrameBase {
        std::size_t expression_base {0};
        std::size_t statement_base {0};
    };

    struct IfClauseMarker {
        std::size_t expression_base {0};
        std::size_t statement_base {0};
        bool has_condition {false};
    };

    struct IfFrame {
        FrameBase frame;
        std::size_t clause_base {0};
        std::size_t else_base {0};
    };

    std::unique_ptr<ProgramNode> program {std::make_unique<ProgramNode>()};
    std::vector<NodePtr> expression_nodes;
    std::vector<NodePtr> statement_nodes;
    std::vector<BinaryOperator> binary_operators;
    std::vector<std::size_t> argument_bases;
    std::vector<std::size_t> block_bases;
    std::vector<tao::pegtl::position> block_positions;
    std::vector<FrameBase> while_frames;
    std::vector<FrameBase> repeat_frames;
    std::vector<FrameBase> for_num_frames;
    std::vector<FrameBase> do_frames;
    std::vector<FrameBase> function_stat_frames;
    std::vector<FrameBase> local_function_frames;
    std::vector<FrameBase> function_expr_frames;
    std::vector<FrameBase> assign_frames;
    std::vector<FrameBase> local_decl_frames;
    std::vector<IfFrame> if_frames;
    std::vector<FrameBase> for_in_frames;
    std::vector<FrameBase> return_frames;
    std::vector<FrameBase> funcbody_frames;
    std::vector<std::size_t> funcname_bases;
    std::vector<std::unique_ptr<IdentifierNode>> function_name_nodes;
    std::vector<std::unique_ptr<IdentifierNode>> local_function_name_nodes;
    struct BuiltIfClause {
        std::unique_ptr<ASTNode> condition;
        std::unique_ptr<BlockNode> body;
    };

    std::vector<IfClauseMarker> if_clause_markers;
    std::vector<BuiltIfClause> built_if_clauses;
    std::vector<std::unique_ptr<BlockNode>> built_else_clauses;

    [[nodiscard]] std::size_t expression_count() const { return expression_nodes.size(); }
    [[nodiscard]] std::size_t statement_count() const { return statement_nodes.size(); }

    NodePtr pop_expression() {
        if (expression_nodes.empty()) {
            throw ParseError("missing expression");
        }
        auto node = std::move(expression_nodes.back());
        expression_nodes.pop_back();
        return node;
    }

    void push_expression(NodePtr node) { expression_nodes.push_back(std::move(node)); }
    void push_binary(BinaryOperator op) { binary_operators.push_back(op); }

    NodePtr pop_statement() {
        if (statement_nodes.empty()) {
            throw ParseError("missing statement");
        }
        auto node = std::move(statement_nodes.back());
        statement_nodes.pop_back();
        return node;
    }

    BinaryOperator pop_binary() {
        if (binary_operators.empty()) {
            throw ParseError("missing binary operator");
        }
        const auto op = binary_operators.back();
        binary_operators.pop_back();
        return op;
    }

    void begin_argument_list() { argument_bases.push_back(expression_nodes.size()); }

    [[nodiscard]] std::size_t finish_argument_list() {
        if (argument_bases.empty()) {
            throw ParseError("missing argument list state");
        }
        const auto base = argument_bases.back();
        argument_bases.pop_back();
        return base;
    }

    void attach_statement(std::unique_ptr<ASTNode> statement) {
        statement_nodes.push_back(std::move(statement));
    }

    std::unique_ptr<BlockNode> extract_block(std::size_t statement_base, SourceSpan fallback_span = {}) {
        if (statement_nodes.size() == statement_base) {
            return std::make_unique<BlockNode>(fallback_span);
        }

        if (statement_nodes.size() == statement_base + 1 &&
            statement_nodes.back() != nullptr &&
            statement_nodes.back()->type == NodeType::Block) {
            auto block_node = pop_statement();
            return std::unique_ptr<BlockNode>(static_cast<BlockNode*>(block_node.release()));
        }

        SourceSpan block_span = fallback_span;
        if (statement_nodes.size() > statement_base) {
            block_span = SourceSpan{
                statement_nodes[statement_base]->span.begin,
                statement_nodes.back()->span.end
            };
        }

        auto block = std::make_unique<BlockNode>(block_span);
        while (statement_nodes.size() > statement_base) {
            auto statement = std::move(statement_nodes[statement_base]);
            statement_nodes.erase(statement_nodes.begin() + static_cast<std::ptrdiff_t>(statement_base));
            adopt_child(*block, std::move(statement));
        }
        return block;
    }

    void begin_block(const tao::pegtl::position& position) {
        block_bases.push_back(statement_nodes.size());
        block_positions.push_back(position);
    }

    void finish_block(const tao::pegtl::position& end_position) {
        if (block_bases.empty()) {
            throw ParseError("missing block state");
        }
        const auto base = block_bases.back();
        block_bases.pop_back();
        if (block_positions.empty()) {
            throw ParseError("missing block position state");
        }
        const auto begin = block_positions.back();
        block_positions.pop_back();

        auto block = std::make_unique<BlockNode>(make_span(begin, end_position));
        while (statement_nodes.size() > base) {
            auto statement = std::move(statement_nodes[base]);
            statement_nodes.erase(statement_nodes.begin() + static_cast<std::ptrdiff_t>(base));
            adopt_child(*block, std::move(statement));
        }
        statement_nodes.push_back(std::move(block));

        if (!if_clause_markers.empty() && if_clause_markers.back().statement_base == base) {
            finish_if_clause();
        }
    }

    FrameBase make_frame() const {
        return FrameBase{expression_nodes.size(), statement_nodes.size()};
    }

    void discard_to(const FrameBase& frame) {
        expression_nodes.resize(frame.expression_base);
        statement_nodes.resize(frame.statement_base);
    }

    void begin_funcname() { funcname_bases.push_back(expression_nodes.size()); }

    void finish_funcname() {
        if (funcname_bases.empty()) {
            throw ParseError("missing function name state");
        }

        const auto base = funcname_bases.back();
        funcname_bases.pop_back();
        std::unique_ptr<IdentifierNode> last_identifier;
        while (expression_nodes.size() > base) {
            auto node = pop_expression();
            if (last_identifier == nullptr) {
                if (auto* identifier = dynamic_cast<IdentifierNode*>(node.get()); identifier != nullptr) {
                    last_identifier = std::make_unique<IdentifierNode>(identifier->name, identifier->span);
                }
            }
        }

        if (last_identifier == nullptr) {
            throw ParseError("invalid function name");
        }

        function_name_nodes.push_back(std::move(last_identifier));
    }

    std::unique_ptr<IdentifierNode> pop_function_name() {
        if (function_name_nodes.empty()) {
            throw ParseError("missing function name");
        }

        auto node = std::move(function_name_nodes.back());
        function_name_nodes.pop_back();
        return node;
    }

    std::unique_ptr<IdentifierNode> pop_local_function_name() {
        if (local_function_name_nodes.empty()) {
            throw ParseError("missing local function name");
        }

        auto node = std::move(local_function_name_nodes.back());
        local_function_name_nodes.pop_back();
        return node;
    }

    void begin_if_clause(bool has_condition) {
        const auto expression_base = has_condition && !expression_nodes.empty()
            ? expression_nodes.size() - 1
            : expression_nodes.size();
        if_clause_markers.push_back(IfClauseMarker{expression_base, statement_nodes.size(), has_condition});
    }

    void finish_if_clause() {
        if (if_clause_markers.empty()) {
            throw ParseError("missing if clause state");
        }

        const auto marker = if_clause_markers.back();
        if_clause_markers.pop_back();

        std::unique_ptr<ASTNode> condition;
        if (marker.has_condition) {
            while (expression_nodes.size() > marker.expression_base + 1) {
                pop_expression();
            }
            if (expression_nodes.size() <= marker.expression_base) {
                throw ParseError("missing if clause condition");
            }
            condition = pop_expression();
        }

        auto block_ptr = extract_block(marker.statement_base);

        if (condition != nullptr) {
            built_if_clauses.push_back(BuiltIfClause{
                std::move(condition),
                std::move(block_ptr)
            });
        } else {
            built_else_clauses.push_back(std::move(block_ptr));
        }
    }

    FrameBase pop_frame(std::vector<FrameBase>& frames, const char* message) {
        if (frames.empty()) {
            throw ParseError(message);
        }
        const auto frame = frames.back();
        frames.pop_back();
        return frame;
    }
};

template <typename Rule>
struct action : tao::pegtl::nothing<Rule> {};

template <typename Rule>
struct control : tao::pegtl::normal<Rule> {};

template <>
struct control<pegtl_grammar::block> : tao::pegtl::normal<pegtl_grammar::block> {
    template <typename Input>
    static void start(const Input& input, ParseState& state) {
        state.begin_block(input.position());
    }

    template <typename Input>
    static void success(const Input& input, ParseState& state) {
        state.finish_block(input.position());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.block_bases.empty()) {
            state.block_bases.pop_back();
        }
        if (!state.block_positions.empty()) {
            state.block_positions.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::while_stat> : tao::pegtl::normal<pegtl_grammar::while_stat> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.while_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.while_frames.empty()) {
            state.while_frames.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::repeat_stat> : tao::pegtl::normal<pegtl_grammar::repeat_stat> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.repeat_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.repeat_frames.empty()) {
            state.repeat_frames.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::for_num_stat> : tao::pegtl::normal<pegtl_grammar::for_num_stat> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.for_num_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.for_num_frames.empty()) {
            state.for_num_frames.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::do_stat> : tao::pegtl::normal<pegtl_grammar::do_stat> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.do_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.do_frames.empty()) {
            state.do_frames.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::function_stat> : tao::pegtl::normal<pegtl_grammar::function_stat> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.function_stat_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.function_stat_frames.empty()) {
            state.function_stat_frames.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::funcname> : tao::pegtl::normal<pegtl_grammar::funcname> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.begin_funcname();
    }

    template <typename Input>
    static void success(const Input&, ParseState& state) {
        state.finish_funcname();
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.funcname_bases.empty()) {
            state.funcname_bases.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::local_function_stat> : tao::pegtl::normal<pegtl_grammar::local_function_stat> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.local_function_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.local_function_frames.empty()) {
            state.local_function_frames.pop_back();
        }
        if (!state.local_function_name_nodes.empty()) {
            state.local_function_name_nodes.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::functiondef> : tao::pegtl::normal<pegtl_grammar::functiondef> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.function_expr_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.function_expr_frames.empty()) {
            state.function_expr_frames.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::funcbody> : tao::pegtl::normal<pegtl_grammar::funcbody> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.funcbody_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.funcbody_frames.empty()) {
            state.funcbody_frames.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::assign_stat> : tao::pegtl::normal<pegtl_grammar::assign_stat> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.assign_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.assign_frames.empty()) {
            state.assign_frames.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::local_decl> : tao::pegtl::normal<pegtl_grammar::local_decl> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.local_decl_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.local_decl_frames.empty()) {
            state.local_decl_frames.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::if_stat> : tao::pegtl::normal<pegtl_grammar::if_stat> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.if_frames.push_back(ParseState::IfFrame{
            state.make_frame(),
            state.built_if_clauses.size(),
            state.built_else_clauses.size()});
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.if_frames.empty()) {
            const auto frame = state.if_frames.back();
            state.if_frames.pop_back();
            state.built_if_clauses.resize(frame.clause_base);
            state.built_else_clauses.resize(frame.else_base);
        }
    }
};

template <>
struct control<pegtl_grammar::if_then_clause> : tao::pegtl::normal<pegtl_grammar::if_then_clause> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.begin_if_clause(true);
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.if_clause_markers.empty()) {
            state.if_clause_markers.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::elseif_clause> : tao::pegtl::normal<pegtl_grammar::elseif_clause> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.begin_if_clause(true);
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.if_clause_markers.empty()) {
            state.if_clause_markers.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::else_clause> : tao::pegtl::normal<pegtl_grammar::else_clause> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.begin_if_clause(false);
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.if_clause_markers.empty()) {
            state.if_clause_markers.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::for_in_stat> : tao::pegtl::normal<pegtl_grammar::for_in_stat> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.for_in_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.for_in_frames.empty()) {
            state.for_in_frames.pop_back();
        }
    }
};

template <>
struct control<pegtl_grammar::retstat> : tao::pegtl::normal<pegtl_grammar::retstat> {
    template <typename Input>
    static void start(const Input&, ParseState& state) {
        state.return_frames.push_back(state.make_frame());
    }

    template <typename Input>
    static void failure(const Input&, ParseState& state) {
        if (!state.return_frames.empty()) {
            state.return_frames.pop_back();
        }
    }
};

template <>
struct action<pegtl_grammar::identifier> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        state.push_expression(std::make_unique<IdentifierNode>(
            input.string(),
            make_span(begin, advance_position(begin, input.string()))));
    }
};

template <>
struct action<pegtl_grammar::local_function_name> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        if (!state.expression_nodes.empty()) {
            const auto* identifier = dynamic_cast<IdentifierNode*>(state.expression_nodes.back().get());
            if (identifier != nullptr && identifier->name == input.string()) {
                state.expression_nodes.pop_back();
            }
        }
        state.local_function_name_nodes.push_back(
            std::make_unique<IdentifierNode>(
                input.string(),
                make_span(begin, advance_position(begin, input.string()))));
    }
};

template <>
struct action<pegtl_grammar::numeral> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        char* end = nullptr;
        const std::string digits = input.string();
        const double value = std::strtod(digits.c_str(), &end);
        const auto begin = input.position();
        state.push_expression(std::make_unique<NumberLiteralNode>(
            value,
            make_span(begin, advance_position(begin, digits))));
    }
};

template <>
struct action<pegtl_grammar::literal_string> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        const std::string token = input.string();
        if (!token.empty() && token.front() == '[') {
            state.push_expression(std::make_unique<StringLiteralNode>(
                normalize_long_bracket_literal(token),
                make_span(begin, advance_position(begin, token))));
            return;
        }
        state.push_expression(std::make_unique<StringLiteralNode>(
            decode_short_string_literal(token),
            make_span(begin, advance_position(begin, token))));
    }
};

template <>
struct action<pegtl_grammar::vararg_token> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        state.push_expression(std::make_unique<VarargExpressionNode>(
            make_span(begin, advance_position(begin, input.string()))));
    }
};

template <>
struct action<pegtl_grammar::nil_expr> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        state.push_expression(std::make_unique<NilLiteralNode>(
            make_span(begin, advance_position(begin, input.string()))));
    }
};

template <>
struct action<pegtl_grammar::true_expr> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        state.push_expression(std::make_unique<BooleanLiteralNode>(
            true,
            make_span(begin, advance_position(begin, input.string()))));
    }
};

template <>
struct action<pegtl_grammar::false_expr> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        state.push_expression(std::make_unique<BooleanLiteralNode>(
            false,
            make_span(begin, advance_position(begin, input.string()))));
    }
};

template <>
struct action<pegtl_grammar::op_addsub> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        state.push_binary(input.string() == "+" ? BinaryOperator::Add : BinaryOperator::Subtract);
    }
};

template <>
struct action<pegtl_grammar::op_mul> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto token = input.string();
        BinaryOperator op = BinaryOperator::Multiply;
        if (token == "/") {
            op = BinaryOperator::Divide;
        } else if (token == "//") {
            op = BinaryOperator::FloorDivide;
        } else if (token == "%") {
            op = BinaryOperator::Modulo;
        }
        state.push_binary(op);
    }
};

template <>
struct action<pegtl_grammar::op_pow> {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        state.push_binary(BinaryOperator::Power);
    }
};

template <>
struct action<pegtl_grammar::op_concat> {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        state.push_binary(BinaryOperator::Concatenate);
    }
};

template <>
struct action<pegtl_grammar::op_shift> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        state.push_binary(input.string() == "<<" ? BinaryOperator::ShiftLeft : BinaryOperator::ShiftRight);
    }
};

template <>
struct action<pegtl_grammar::op_bitand> {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        state.push_binary(BinaryOperator::BitwiseAnd);
    }
};

template <>
struct action<pegtl_grammar::op_bitxor> {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        state.push_binary(BinaryOperator::BitwiseXor);
    }
};

template <>
struct action<pegtl_grammar::op_bitor> {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        state.push_binary(BinaryOperator::BitwiseOr);
    }
};

template <>
struct action<pegtl_grammar::op_cmp> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto token = input.string();
        BinaryOperator op = BinaryOperator::Equal;
        if (token == "==") {
            op = BinaryOperator::Equal;
        } else if (token == "~=") {
            op = BinaryOperator::NotEqual;
        } else if (token == "<") {
            op = BinaryOperator::Less;
        } else if (token == "<=") {
            op = BinaryOperator::LessEqual;
        } else if (token == ">") {
            op = BinaryOperator::Greater;
        } else if (token == ">=") {
            op = BinaryOperator::GreaterEqual;
        }
        state.push_binary(op);
    }
};

template <BinaryOperator Op>
struct binary_apply {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        auto right = state.pop_expression();
        auto left = state.pop_expression();
        auto node = std::make_unique<BinaryExpressionNode>(Op, merge_span(*left, *right));
        node->left = adopt_child(*node, std::move(left));
        node->right = adopt_child(*node, std::move(right));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::mul_rhs> {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        auto right = state.pop_expression();
        auto left = state.pop_expression();
        auto node = std::make_unique<BinaryExpressionNode>(state.pop_binary(), merge_span(*left, *right));
        node->left = adopt_child(*node, std::move(left));
        node->right = adopt_child(*node, std::move(right));
        state.push_expression(std::move(node));
    }
};
template <>
struct action<pegtl_grammar::pow_tail> {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        auto right = state.pop_expression();
        auto left = state.pop_expression();
        auto node = std::make_unique<BinaryExpressionNode>(state.pop_binary(), merge_span(*left, *right));
        node->left = adopt_child(*node, std::move(left));
        node->right = adopt_child(*node, std::move(right));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::add_rhs> {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        auto right = state.pop_expression();
        auto left = state.pop_expression();
        auto node = std::make_unique<BinaryExpressionNode>(state.pop_binary(), merge_span(*left, *right));
        node->left = adopt_child(*node, std::move(left));
        node->right = adopt_child(*node, std::move(right));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::concat_tail> {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        auto right = state.pop_expression();
        auto left = state.pop_expression();
        auto node = std::make_unique<BinaryExpressionNode>(state.pop_binary(), merge_span(*left, *right));
        node->left = adopt_child(*node, std::move(left));
        node->right = adopt_child(*node, std::move(right));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::shift_rhs> : action<pegtl_grammar::concat_tail> {};

template <>
struct action<pegtl_grammar::bitand_rhs> : action<pegtl_grammar::concat_tail> {};

template <>
struct action<pegtl_grammar::bitxor_rhs> : action<pegtl_grammar::concat_tail> {};

template <>
struct action<pegtl_grammar::bitor_rhs> : action<pegtl_grammar::concat_tail> {};

template <>
struct action<pegtl_grammar::cmp_rhs> {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        auto right = state.pop_expression();
        auto left = state.pop_expression();
        auto node = std::make_unique<BinaryExpressionNode>(state.pop_binary(), merge_span(*left, *right));
        node->left = adopt_child(*node, std::move(left));
        node->right = adopt_child(*node, std::move(right));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::and_rhs> : binary_apply<BinaryOperator::LogicalAnd> {};

template <>
struct action<pegtl_grammar::or_rhs> : binary_apply<BinaryOperator::LogicalOr> {};

template <>
struct action<pegtl_grammar::unary_neg> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto operand = state.pop_expression();
        auto node = std::make_unique<UnaryExpressionNode>(
            UnaryOperator::Negate,
            make_span(begin, advance_position(begin, input.string())));
        node->operand = adopt_child(*node, std::move(operand));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::unary_not> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto operand = state.pop_expression();
        auto node = std::make_unique<UnaryExpressionNode>(
            UnaryOperator::LogicalNot,
            make_span(begin, advance_position(begin, input.string())));
        node->operand = adopt_child(*node, std::move(operand));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::unary_len> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto operand = state.pop_expression();
        auto node = std::make_unique<UnaryExpressionNode>(
            UnaryOperator::Length,
            make_span(begin, advance_position(begin, input.string())));
        node->operand = adopt_child(*node, std::move(operand));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::unary_bitnot> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto operand = state.pop_expression();
        auto node = std::make_unique<UnaryExpressionNode>(
            UnaryOperator::BitwiseNot,
            make_span(begin, advance_position(begin, input.string())));
        node->operand = adopt_child(*node, std::move(operand));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::group_expr> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto expression = state.pop_expression();
        auto node = std::make_unique<GroupExpressionNode>(
            make_span(begin, advance_position(begin, input.string())));
        node->expression = adopt_child(*node, std::move(expression));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::field_name_assign> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto value = state.pop_expression();
        auto name = state.pop_expression();
        auto* identifier = dynamic_cast<IdentifierNode*>(name.get());
        if (identifier == nullptr) {
            throw ParseError("expected identifier in named table field");
        }
        auto field = std::make_unique<TableFieldNode>(
            TableFieldNode::Kind::Named,
            make_span(begin, advance_position(begin, input.string())));
        field->name = static_cast<IdentifierNode*>(adopt_child(*field, std::move(name)));
        field->value = adopt_child(*field, std::move(value));
        state.push_expression(std::move(field));
    }
};

template <>
struct action<pegtl_grammar::field_index_assign> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto value = state.pop_expression();
        auto key = state.pop_expression();
        auto field = std::make_unique<TableFieldNode>(
            TableFieldNode::Kind::Indexed,
            make_span(begin, advance_position(begin, input.string())));
        field->key = adopt_child(*field, std::move(key));
        field->value = adopt_child(*field, std::move(value));
        state.push_expression(std::move(field));
    }
};

template <>
struct action<pegtl_grammar::field> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        if (state.expression_nodes.empty() || state.expression_nodes.back()->type == NodeType::TableField) {
            return;
        }
        const auto begin = input.position();
        auto value = state.pop_expression();
        auto field = std::make_unique<TableFieldNode>(
            TableFieldNode::Kind::Value,
            make_span(begin, advance_position(begin, input.string())));
        field->value = adopt_child(*field, std::move(value));
        state.push_expression(std::move(field));
    }
};

template <>
struct action<pegtl_grammar::tableconstructor> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        std::vector<std::unique_ptr<ASTNode>> fields;
        while (!state.expression_nodes.empty() && state.expression_nodes.back()->type == NodeType::TableField) {
            fields.push_back(state.pop_expression());
        }
        std::reverse(fields.begin(), fields.end());

        auto table = std::make_unique<TableConstructorNode>(
            make_span(begin, advance_position(begin, input.string())));
        for (auto& field : fields) {
            table->fields.push_back(static_cast<TableFieldNode*>(adopt_child(*table, std::move(field))));
        }
        state.push_expression(std::move(table));
    }
};

template <>
struct action<pegtl_grammar::index_suffix> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto index = state.pop_expression();
        auto table = state.pop_expression();
        auto node = std::make_unique<IndexExpressionNode>(
            make_span(begin, advance_position(begin, input.string())));
        node->table = adopt_child(*node, std::move(table));
        node->index = adopt_child(*node, std::move(index));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::member_suffix> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto member = state.pop_expression();
        auto table = state.pop_expression();
        auto* identifier = dynamic_cast<IdentifierNode*>(member.get());
        if (identifier == nullptr) {
            throw ParseError("expected member identifier");
        }
        auto node = std::make_unique<MemberExpressionNode>(
            make_span(begin, advance_position(begin, input.string())));
        node->table = adopt_child(*node, std::move(table));
        node->member = static_cast<IdentifierNode*>(adopt_child(*node, std::move(member)));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::call_open> {
    template <typename Input>
    static void apply(const Input&, ParseState& state) {
        state.begin_argument_list();
    }
};

template <>
struct action<pegtl_grammar::args_list> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        const auto argument_base = state.finish_argument_list();
        if (argument_base == 0 || state.expression_count() < argument_base) {
            throw ParseError("call expression is missing a callee");
        }

        std::vector<std::unique_ptr<ASTNode>> arguments;
        while (state.expression_count() > argument_base) {
            arguments.push_back(state.pop_expression());
        }
        std::reverse(arguments.begin(), arguments.end());

        auto callee = state.pop_expression();
        auto node = std::make_unique<CallExpressionNode>(
            make_span(begin, advance_position(begin, input.string())));
        node->callee = adopt_child(*node, std::move(callee));
        for (auto& argument : arguments) {
            append_argument(*node, std::move(argument));
        }
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::call_suffix> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        if (!input.string().empty() && input.string().front() == '(') {
            return;
        }
        if (state.expression_count() < 2) {
            throw ParseError("call expression is missing a callee");
        }

        const auto begin = input.position();
        auto argument = state.pop_expression();
        auto callee = state.pop_expression();
        auto node = std::make_unique<CallExpressionNode>(
            make_span(begin, advance_position(begin, input.string())));
        node->callee = adopt_child(*node, std::move(callee));
        append_argument(*node, std::move(argument));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::method_call_suffix> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        if (state.expression_count() < 2) {
            throw ParseError("method call expression is missing state");
        }

        const auto begin = input.position();
        std::vector<std::unique_ptr<ASTNode>> arguments;
        if (!state.argument_bases.empty()) {
            const auto argument_base = state.finish_argument_list();
            if (argument_base == 0 || state.expression_count() < argument_base) {
                throw ParseError("method call expression is missing a receiver");
            }
            while (state.expression_count() > argument_base) {
                arguments.push_back(state.pop_expression());
            }
            std::reverse(arguments.begin(), arguments.end());
        } else {
            arguments.push_back(state.pop_expression());
        }

        auto method_node = state.pop_expression();
        auto* identifier = dynamic_cast<IdentifierNode*>(method_node.get());
        if (identifier == nullptr) {
            throw ParseError("expected method name in method call");
        }
        auto method_name = std::unique_ptr<IdentifierNode>(static_cast<IdentifierNode*>(method_node.release()));
        auto callee = state.pop_expression();

        auto node = std::make_unique<CallExpressionNode>(
            make_span(begin, advance_position(begin, input.string())));
        node->callee = adopt_child(*node, std::move(callee));
        node->method_name = static_cast<IdentifierNode*>(adopt_child(*node, std::move(method_name)));
        node->uses_self_syntax = true;
        for (auto& argument : arguments) {
            append_argument(*node, std::move(argument));
        }
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::local_decl> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto frame = state.pop_frame(state.local_decl_frames, "missing local declaration frame");
        const auto begin = input.position();
        std::vector<std::unique_ptr<ASTNode>> nodes;
        while (state.expression_count() > frame.expression_base) {
            nodes.push_back(state.pop_expression());
        }
        std::reverse(nodes.begin(), nodes.end());

        std::size_t name_count = 0;
        while (name_count < nodes.size() && dynamic_cast<IdentifierNode*>(nodes[name_count].get()) != nullptr) {
            ++name_count;
        }
        if (name_count == 0) {
            throw ParseError("expected identifier in local declaration");
        }

        auto declaration = std::make_unique<LocalDeclarationNode>(
            make_span(begin, advance_position(begin, input.string())));
        for (std::size_t index = 0; index < name_count; ++index) {
            declaration->names.push_back(static_cast<IdentifierNode*>(
                adopt_child(*declaration, std::move(nodes[index]))));
        }
        for (std::size_t index = name_count; index < nodes.size(); ++index) {
            declaration->initializers.push_back(adopt_child(*declaration, std::move(nodes[index])));
        }
        declaration->name = declaration->names.empty() ? nullptr : declaration->names.front();
        declaration->initializer = declaration->initializers.empty() ? nullptr : declaration->initializers.front();
        state.attach_statement(std::move(declaration));
    }
};

template <>
struct action<pegtl_grammar::expr_stmt> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto expression = state.pop_expression();
        auto statement = std::make_unique<ExpressionStatementNode>(
            make_span(begin, advance_position(begin, input.string())));
        statement->expression = adopt_child(*statement, std::move(expression));
        state.attach_statement(std::move(statement));
    }
};

template <>
struct action<pegtl_grammar::label> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto name_node = state.pop_expression();
        auto* identifier = dynamic_cast<IdentifierNode*>(name_node.get());
        if (identifier == nullptr) {
            throw ParseError("expected identifier in label");
        }
        auto statement = std::make_unique<LabelStatementNode>(
            make_span(begin, advance_position(begin, input.string())));
        statement->name = static_cast<IdentifierNode*>(adopt_child(*statement, std::move(name_node)));
        state.attach_statement(std::move(statement));
    }
};

template <>
struct action<pegtl_grammar::goto_stat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        auto target_node = state.pop_expression();
        auto* identifier = dynamic_cast<IdentifierNode*>(target_node.get());
        if (identifier == nullptr) {
            throw ParseError("expected identifier in goto");
        }
        auto statement = std::make_unique<GotoStatementNode>(
            make_span(begin, advance_position(begin, input.string())));
        statement->target = static_cast<IdentifierNode*>(adopt_child(*statement, std::move(target_node)));
        state.attach_statement(std::move(statement));
    }
};

template <>
struct action<pegtl_grammar::break_stat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto begin = input.position();
        state.attach_statement(std::make_unique<BreakStatementNode>(
            make_span(begin, advance_position(begin, input.string()))));
    }
};

template <>
struct action<pegtl_grammar::while_stat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto frame = state.pop_frame(state.while_frames, "missing while frame");
        const auto begin = input.position();

        auto body_node = state.extract_block(frame.statement_base);
        auto condition = state.pop_expression();

        auto statement = std::make_unique<WhileStatementNode>(
            make_span(begin, advance_position(begin, input.string())));
        statement->condition = adopt_child(*statement, std::move(condition));
        statement->body = static_cast<BlockNode*>(adopt_child(*statement, std::move(body_node)));
        state.attach_statement(std::move(statement));
    }
};

template <>
struct action<pegtl_grammar::repeat_stat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto frame = state.pop_frame(state.repeat_frames, "missing repeat frame");
        const auto begin = input.position();

        auto condition = state.pop_expression();
        auto body_node = state.extract_block(frame.statement_base);

        auto statement = std::make_unique<RepeatStatementNode>(
            make_span(begin, advance_position(begin, input.string())));
        statement->body = static_cast<BlockNode*>(adopt_child(*statement, std::move(body_node)));
        statement->condition = adopt_child(*statement, std::move(condition));
        state.attach_statement(std::move(statement));
    }
};

template <>
struct action<pegtl_grammar::for_num_stat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto frame = state.pop_frame(state.for_num_frames, "missing numeric for frame");
        const auto begin = input.position();

        auto body_node = state.extract_block(frame.statement_base);
        if (state.expression_count() < 3) {
            return;
        }

        std::unique_ptr<ASTNode> step;
        if (state.expression_count() > 3) {
            step = state.pop_expression();
        }
        auto limit = state.pop_expression();
        auto initial = state.pop_expression();
        auto variable_node = state.pop_expression();
        auto* identifier = dynamic_cast<IdentifierNode*>(variable_node.get());
        if (identifier == nullptr) {
            return;
        }

        auto statement = std::make_unique<NumericForStatementNode>(
            make_span(begin, advance_position(begin, input.string())));
        statement->variable = static_cast<IdentifierNode*>(adopt_child(*statement, std::move(variable_node)));
        statement->initial = adopt_child(*statement, std::move(initial));
        statement->limit = adopt_child(*statement, std::move(limit));
        if (step != nullptr) {
            statement->step = adopt_child(*statement, std::move(step));
        }
        statement->body = static_cast<BlockNode*>(adopt_child(*statement, std::move(body_node)));
        state.attach_statement(std::move(statement));
    }
};

template <>
struct action<pegtl_grammar::do_stat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto frame = state.pop_frame(state.do_frames, "missing do frame");
        auto block = state.extract_block(frame.statement_base,
            make_span(input.position(), advance_position(input.position(), input.string())));
        state.attach_statement(std::move(block));
    }
};

template <>
struct action<pegtl_grammar::function_stat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto function_frame = state.pop_frame(state.function_stat_frames, "missing function statement frame");
        const auto body_frame = state.pop_frame(state.funcbody_frames, "missing function body frame");
        const auto begin = input.position();

        auto body_node = state.extract_block(function_frame.statement_base);
        while (state.expression_count() > body_frame.expression_base + 1) {
            state.pop_expression();
        }
        auto name_node = state.pop_function_name();
        auto* identifier = name_node.get();
        if (identifier == nullptr) {
            return;
        }

        auto statement = std::make_unique<FunctionDeclarationNode>(
            make_span(begin, advance_position(begin, input.string())));
        statement->name = static_cast<IdentifierNode*>(adopt_child(*statement, std::move(name_node)));
        while (state.expression_count() > body_frame.expression_base) {
            auto parameter_node = state.pop_expression();
            if (parameter_node->type == NodeType::VarargExpression) {
                statement->has_varargs = true;
                continue;
            }
            auto* parameter = dynamic_cast<IdentifierNode*>(parameter_node.get());
            if (parameter == nullptr) {
                continue;
            }
            auto identifier = std::unique_ptr<IdentifierNode>(static_cast<IdentifierNode*>(parameter_node.release()));
            statement->parameters.insert(
                statement->parameters.begin(),
                static_cast<IdentifierNode*>(adopt_child(*statement, std::move(identifier))));
        }
        statement->body = static_cast<BlockNode*>(adopt_child(*statement, std::move(body_node)));
        state.attach_statement(std::move(statement));
    }
};

template <>
struct action<pegtl_grammar::local_function_stat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto function_frame = state.pop_frame(state.local_function_frames, "missing local function frame");
        const auto body_frame = state.pop_frame(state.funcbody_frames, "missing function body frame");
        const auto begin = input.position();
        if (state.expression_count() == 0) {
            return;
        }

        auto body_node = state.extract_block(function_frame.statement_base);
        while (state.expression_count() > body_frame.expression_base + 1) {
            state.pop_expression();
        }
        std::unique_ptr<IdentifierNode> name_node;
        if (!state.local_function_name_nodes.empty()) {
            name_node = state.pop_local_function_name();
        } else {
            const std::string text = input.string();
            const std::string prefix = "local function";
            auto offset = text.find(prefix);
            offset = offset == std::string::npos ? 0 : offset + prefix.size();
            while (offset < text.size() && std::isspace(static_cast<unsigned char>(text[offset])) != 0) {
                ++offset;
            }
            std::size_t end = offset;
            while (end < text.size()) {
                const char ch = text[end];
                if (!(std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_')) {
                    break;
                }
                ++end;
            }
            if (end == offset) {
                throw ParseError("missing local function name");
            }
            const auto name_begin = advance_position(begin, std::string_view{text}.substr(0, offset));
            name_node = std::make_unique<IdentifierNode>(
                text.substr(offset, end - offset),
                make_span(name_begin, advance_position(name_begin, std::string_view{text}.substr(offset, end - offset))));
        }
        auto* identifier = name_node.get();
        if (identifier == nullptr) {
            return;
        }

        auto statement = std::make_unique<LocalFunctionDeclarationNode>(
            make_span(begin, advance_position(begin, input.string())));
        statement->name = static_cast<IdentifierNode*>(adopt_child(*statement, std::move(name_node)));
        while (state.expression_count() > body_frame.expression_base) {
            auto parameter_node = state.pop_expression();
            if (parameter_node->type == NodeType::VarargExpression) {
                statement->has_varargs = true;
                continue;
            }
            auto* parameter = dynamic_cast<IdentifierNode*>(parameter_node.get());
            if (parameter == nullptr) {
                continue;
            }
            auto identifier = std::unique_ptr<IdentifierNode>(static_cast<IdentifierNode*>(parameter_node.release()));
            statement->parameters.insert(
                statement->parameters.begin(),
                static_cast<IdentifierNode*>(adopt_child(*statement, std::move(identifier))));
        }
        statement->body = static_cast<BlockNode*>(adopt_child(*statement, std::move(body_node)));
        state.attach_statement(std::move(statement));
    }
};

template <>
struct action<pegtl_grammar::functiondef> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto function_frame = state.pop_frame(state.function_expr_frames, "missing function expression frame");
        const auto body_frame = state.pop_frame(state.funcbody_frames, "missing function body frame");
        const auto begin = input.position();

        auto body_node = state.extract_block(function_frame.statement_base);

        auto node = std::make_unique<FunctionExpressionNode>(
            make_span(begin, advance_position(begin, input.string())));
        while (state.expression_count() > body_frame.expression_base) {
            auto parameter_node = state.pop_expression();
            if (parameter_node->type == NodeType::VarargExpression) {
                node->has_varargs = true;
                continue;
            }
            auto* parameter = dynamic_cast<IdentifierNode*>(parameter_node.get());
            if (parameter == nullptr) {
                continue;
            }
            auto identifier = std::unique_ptr<IdentifierNode>(static_cast<IdentifierNode*>(parameter_node.release()));
            node->parameters.insert(
                node->parameters.begin(),
                static_cast<IdentifierNode*>(adopt_child(*node, std::move(identifier))));
        }
        node->body = static_cast<BlockNode*>(adopt_child(*node, std::move(body_node)));
        state.push_expression(std::move(node));
    }
};

template <>
struct action<pegtl_grammar::assign_stat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto frame = state.pop_frame(state.assign_frames, "missing assignment frame");
        const auto begin = input.position();
        std::vector<std::unique_ptr<ASTNode>> nodes;
        while (state.expression_count() > frame.expression_base) {
            nodes.push_back(state.pop_expression());
        }
        std::reverse(nodes.begin(), nodes.end());

        std::size_t variable_count = 0;
        while (variable_count < nodes.size()) {
            const auto type = nodes[variable_count]->type;
            if (type != NodeType::Identifier &&
                type != NodeType::IndexExpression &&
                type != NodeType::MemberExpression) {
                break;
            }
            ++variable_count;
        }

        if (variable_count == 0 || variable_count == nodes.size()) {
            state.discard_to(frame);
            return;
        }

        auto statement = std::make_unique<AssignmentStatementNode>(
            make_span(begin, advance_position(begin, input.string())));
        for (std::size_t index = 0; index < variable_count; ++index) {
            statement->variables.push_back(adopt_child(*statement, std::move(nodes[index])));
        }
        for (std::size_t index = variable_count; index < nodes.size(); ++index) {
            statement->values.push_back(adopt_child(*statement, std::move(nodes[index])));
        }
        state.attach_statement(std::move(statement));
    }
};

template <>
struct action<pegtl_grammar::if_stat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        if (state.if_frames.empty()) {
            throw ParseError("missing if frame");
        }
        const auto if_frame = state.if_frames.back();
        state.if_frames.pop_back();
        const auto begin = input.position();
        if (state.built_if_clauses.size() == if_frame.clause_base) {
            throw ParseError("missing if clause");
        }

        auto statement = std::make_unique<IfStatementNode>(
            make_span(begin, advance_position(begin, input.string())));

        for (std::size_t index = if_frame.clause_base; index < state.built_if_clauses.size(); ++index) {
            auto& clause = state.built_if_clauses[index];
            statement->clauses.push_back({
                adopt_child(*statement, std::move(clause.condition)),
                static_cast<BlockNode*>(adopt_child(*statement, std::move(clause.body)))
            });
        }
        state.built_if_clauses.resize(if_frame.clause_base);

        if (state.built_else_clauses.size() > if_frame.else_base) {
            statement->else_body = static_cast<BlockNode*>(
                adopt_child(*statement, std::move(state.built_else_clauses.back())));
            state.built_else_clauses.resize(if_frame.else_base);
        }

        state.attach_statement(std::move(statement));
    }
};

template <>
struct action<pegtl_grammar::retstat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto frame = state.pop_frame(state.return_frames, "missing return frame");
        const auto begin = input.position();

        std::vector<std::unique_ptr<ASTNode>> values;
        while (state.expression_count() > frame.expression_base) {
            values.push_back(state.pop_expression());
        }
        std::reverse(values.begin(), values.end());

        auto statement = std::make_unique<ReturnStatementNode>(
            make_span(begin, advance_position(begin, input.string())));
        for (auto& value : values) {
            statement->values.push_back(adopt_child(*statement, std::move(value)));
        }
        state.attach_statement(std::move(statement));
    }
};

template <>
struct action<pegtl_grammar::for_in_stat> {
    template <typename Input>
    static void apply(const Input& input, ParseState& state) {
        const auto frame = state.pop_frame(state.for_in_frames, "missing generic for frame");
        const auto begin = input.position();
        if (state.expression_count() == frame.expression_base) {
            state.discard_to(frame);
            return;
        }

        auto body_node = state.extract_block(frame.statement_base);

        std::vector<std::unique_ptr<ASTNode>> nodes;
        while (state.expression_count() > frame.expression_base) {
            nodes.push_back(state.pop_expression());
        }
        std::reverse(nodes.begin(), nodes.end());

        std::size_t variable_count = 0;
        while (variable_count < nodes.size() && dynamic_cast<IdentifierNode*>(nodes[variable_count].get()) != nullptr) {
            ++variable_count;
        }
        if (variable_count == 0 || variable_count == nodes.size()) {
            state.discard_to(frame);
            return;
        }

        auto statement = std::make_unique<GenericForStatementNode>(
            make_span(begin, advance_position(begin, input.string())));
        for (std::size_t index = 0; index < variable_count; ++index) {
            auto identifier = std::unique_ptr<IdentifierNode>(static_cast<IdentifierNode*>(nodes[index].release()));
            statement->variables.push_back(static_cast<IdentifierNode*>(adopt_child(*statement, std::move(identifier))));
        }
        for (std::size_t index = variable_count; index < nodes.size(); ++index) {
            statement->iterators.push_back(adopt_child(*statement, std::move(nodes[index])));
        }
        statement->body = static_cast<BlockNode*>(adopt_child(*statement, std::move(body_node)));
        state.attach_statement(std::move(statement));
    }
};

inline std::unique_ptr<ProgramNode> parse_with_pegtl(const std::string& source) {
    tao::pegtl::memory_input input(source, "moonpie_source");
    ParseState state;

    try {
        tao::pegtl::parse<tao::pegtl::must<pegtl_grammar::chunk>, action, control>(input, state);
    } catch (const tao::pegtl::parse_error& error) {
        const auto position = error.position_object();
        std::ostringstream stream;
        stream << "parse error at line " << position.line << ", column " << position.column;
        throw ParseError(stream.str());
    }

    if (!state.expression_nodes.empty() ||
        !state.binary_operators.empty() || !state.argument_bases.empty() ||
        !state.block_bases.empty()) {
        state.expression_nodes.clear();
        state.binary_operators.clear();
        state.argument_bases.clear();
        state.block_bases.clear();
        state.block_positions.clear();
    }

    if (!state.statement_nodes.empty()) {
        if (state.statement_nodes.size() == 1 && state.statement_nodes.front()->type == NodeType::Block) {
            auto top_level = std::move(state.statement_nodes.front());
            state.statement_nodes.clear();
            auto* block = static_cast<BlockNode*>(top_level.get());
            state.program->span = block->span;
            for (auto& child : block->children) {
                child->parent = state.program.get();
                state.program->children.push_back(std::move(child));
            }
        } else {
            for (auto& statement : state.statement_nodes) {
                statement->parent = state.program.get();
                state.program->children.push_back(std::move(statement));
            }
            state.statement_nodes.clear();
        }
    }

    if (!state.program->children.empty()) {
        state.program->span = SourceSpan{
            state.program->children.front()->span.begin,
            state.program->children.back()->span.end
        };
    } else {
        state.program->span = SourceSpan{};
    }

    return std::move(state.program);
}

} // namespace detail

inline std::unique_ptr<ProgramNode> parse(const std::string& source) {
    return detail::parse_with_pegtl(source);
}

} // namespace moonpie::parser
