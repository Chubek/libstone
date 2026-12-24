#pragma once

#include "sequentir/calculus.hpp"
#include <variant>

namespace sequentir::calculus {
namespace detail {

struct Variable { std::string name; };
struct Literal { std::uint32_t number; };
struct Lambda { Binding parameter; Producer body; };
struct Mu { Binding continuation; Command body; };
struct Unit {};
struct Pair { Producer left, right; };
struct Injection { Side side; Producer payload; };
struct Primitive { std::string operation; std::vector<Producer> operands; };
struct With { Producer left, right; };
struct Promote { Producer body; };
using ProducerForm = std::variant<Variable, Literal, Lambda, Mu, Unit, Pair, Injection, Primitive,
                                  With, Promote>;

struct Covariable { std::string name; };
struct Halt {};
struct Apply { Producer argument; Consumer result; };
struct MuTilde { Binding parameter; Command body; };
struct Split { Binding left, right; Command body; };
struct Cases { Binding left; Command on_left; Binding right; Command on_right; };
struct DiscardUnit { Command body; };
struct Branch { Command on_true, on_false; };
struct Project { Side side; Consumer result; };
struct Derelict { Consumer result; };
using ConsumerForm = std::variant<Covariable, Halt, Apply, MuTilde, Split, Cases, DiscardUnit, Branch,
                                  Project, Derelict>;

} // namespace detail

struct ProducerNode { Type type; detail::ProducerForm form; };
struct ConsumerNode { Type type; detail::ConsumerForm form; };
struct CommandNode { Producer producer; Consumer consumer; };

} // namespace sequentir::calculus
