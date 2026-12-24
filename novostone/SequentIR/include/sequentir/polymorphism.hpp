#pragma once

#include "sequentir/calculus.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace sequentir::polymorphism {

// Logical System F types. Scalar leaves must be unrestricted SequentIR scalars.
class Type {
public:
    enum class Kind { scalar, unit, variable, arrow, product, sum, forall, exists };

    Type(); // u32
    explicit Type(sequentir::Type);
    static Type unit();
    static Type variable(std::string name);
    static Type arrow(Type domain, Type codomain);
    static Type product(Type left, Type right);
    static Type sum(Type left, Type right);
    static Type forall(std::string variable, Type body);
    static Type exists(std::string variable, Type body);

    Kind kind() const;
    const sequentir::Type& scalar() const;
    const std::string& name() const; // variable or quantified binder
    const Type& first() const;      // left component or quantified body
    const Type& second() const;     // right component of a binary type
    std::string str() const;
    bool operator==(const Type&) const; // alpha equivalence
    bool operator!=(const Type& other) const { return !(*this == other); }

private:
    struct Node;
    std::shared_ptr<const Node> node_;
    explicit Type(Node);
    const Node& node() const;
};

std::set<std::string> free_type_variables(const Type&);
Type substitute(const Type& type, const std::string& variable, const Type& replacement);
// Opens one forall or exists binder, avoiding capture even for open arguments.
// The term checker additionally verifies the lexical scope of a type argument.
Type instantiate(const Type& quantified, const Type& argument);

struct TermNode;
using Term = std::shared_ptr<const TermNode>;

Term variable(std::string name);
Term u32(std::uint32_t);
Term boolean(bool);
Term unit();
Term lambda(std::string parameter, Type, Term body);
Term apply(Term function, Term argument);
Term let(std::string name, Term value, Term body);
Term pair(Term left, Term right);
Term split(Term pair, std::string left, std::string right, Term body);
Term inject_left(Term payload, Type right);
Term inject_right(Type left, Term payload);
Term cases(Term sum, std::string left, Term on_left, std::string right, Term on_right);
Term branch(Term condition, Term on_true, Term on_false);
Term primitive(std::string operation, std::vector<Term> operands, sequentir::Type result);

Term type_lambda(std::string type_parameter, Term body);
Term type_apply(Term quantified, Type argument);
Term pack(Type existential, Type witness, Term payload);
Term unpack(Term package, std::string hidden_type, std::string payload, Term body);

// Checks a closed term uniformly, before any specialization, and returns its
// inferred type. Bound type names in the result may differ from the input.
Type check(const Term&);

// A closed observation must have a first-order result (scalar, unit, products
// or sums thereof). The checked observation elaborates to structured CBV.
calculus::Program elaborate(const Term&);
calculus::Result evaluate(const Term&, std::size_t fuel = 1000000,
                          TypeOracle* scalar_oracle = nullptr);

} // namespace sequentir::polymorphism
