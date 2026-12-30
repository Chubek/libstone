#ifndef LAZULI_AST_HPP
#define LAZULI_AST_HPP
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <utility>
namespace lazuli {
struct Span {
    std::size_t begin{}, end{};
    bool valid(std::size_t size) const noexcept {return begin<=end&&end<=size;}
};
enum class Kind {
    Program, Block, Nil, Bool, Integer, Float, String, Symbol, Regex, Interpolated,
    Array, Hash, Pair, Range, Var, Constant, Ivar, Cvar, Gvar, Self, Implicit,
    Assign, Binary, Unary, Call, Index, If, While, Until, Return, Break, Next,
    Def, Class, Module, Lambda, BlockLiteral, Begin, Rescue, Ensure, Yield, Super,
    Case, When, Logical, Splat, SafeCall
};
inline const char* kind_name(Kind kind) noexcept {
    switch(kind) {
#define LAZ_KIND(x) case Kind::x:return #x
        LAZ_KIND(Program);LAZ_KIND(Block);LAZ_KIND(Nil);LAZ_KIND(Bool);LAZ_KIND(Integer);LAZ_KIND(Float);
        LAZ_KIND(String);LAZ_KIND(Symbol);LAZ_KIND(Regex);LAZ_KIND(Interpolated);LAZ_KIND(Array);LAZ_KIND(Hash);
        LAZ_KIND(Pair);LAZ_KIND(Range);LAZ_KIND(Var);LAZ_KIND(Constant);LAZ_KIND(Ivar);LAZ_KIND(Cvar);
        LAZ_KIND(Gvar);LAZ_KIND(Self);LAZ_KIND(Implicit);LAZ_KIND(Assign);LAZ_KIND(Binary);LAZ_KIND(Unary);
        LAZ_KIND(Call);LAZ_KIND(Index);LAZ_KIND(If);LAZ_KIND(While);LAZ_KIND(Until);LAZ_KIND(Return);
        LAZ_KIND(Break);LAZ_KIND(Next);LAZ_KIND(Def);LAZ_KIND(Class);LAZ_KIND(Module);LAZ_KIND(Lambda);
        LAZ_KIND(BlockLiteral);LAZ_KIND(Begin);LAZ_KIND(Rescue);LAZ_KIND(Ensure);LAZ_KIND(Yield);
        LAZ_KIND(Super);LAZ_KIND(Case);LAZ_KIND(When);LAZ_KIND(Logical);LAZ_KIND(Splat);LAZ_KIND(SafeCall);
#undef LAZ_KIND
    }
    return "Unknown";
}
struct Node {
    Kind kind{Kind::Nil};
    Span span{};
    std::string text;
    std::vector<Node> children;
    std::vector<std::string> names;
};
class ParseError : public std::runtime_error {
public:
    Span span;
    bool incomplete;
    ParseError(Span s,std::string what,bool more=false):std::runtime_error(std::move(what)),span(s),incomplete(more){}
    ParseError(std::string what,Span s={},bool more=false):ParseError(s,std::move(what),more){}
};
}
#endif
