#pragma once

#include "sequentir/ir.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace sequentir::calculus {

// These are logical types, not Firestone storage layouts.
class Type {
public:
    enum class Kind { scalar, unit, arrow, product, sum };

    Type() = default; // u32
    explicit Type(sequentir::Type scalar);
    static Type unit();
    static Type arrow(Type domain, Type codomain);
    static Type product(Type left, Type right);
    static Type sum(Type left, Type right);

    Kind kind() const { return kind_; }
    const sequentir::Type& scalar() const;
    const Type& first() const;
    const Type& second() const;
    Usage usage() const;
    std::string str() const;
    bool operator==(const Type&) const;
    bool operator!=(const Type& other) const { return !(*this == other); }

private:
    struct Parts;
    Kind kind_ = Kind::scalar;
    sequentir::Type scalar_;
    std::shared_ptr<const Parts> parts_;
    explicit Type(Kind kind);
    Type(Kind kind, Type first, Type second);
};

struct Binding {
    std::string name;
    Type type;
};

struct ProducerNode;
struct ConsumerNode;
struct CommandNode;
using Producer = std::shared_ptr<const ProducerNode>;
using Consumer = std::shared_ptr<const ConsumerNode>;
using Command = std::shared_ptr<const CommandNode>;

// Variables and covariables occupy separate lexical namespaces.
Producer variable(Binding);
Producer u32(std::uint32_t);
Producer boolean(bool);
Producer lambda(Binding parameter, Producer body);
Producer mu(Binding continuation, Command body);
Producer unit();
Producer pair(Producer left, Producer right);
Producer inject_left(Producer left, Type right);
Producer inject_right(Type left, Producer right);
Producer primitive(std::string operation, std::vector<Producer> operands, sequentir::Type result);

Consumer covariable(Binding);
Consumer halt(Type);
Consumer apply(Producer argument, Consumer result);
Consumer mu_tilde(Binding parameter, Command body);
Consumer split(Binding left, Binding right, Command body);
Consumer cases(Binding left, Command on_left, Binding right, Command on_right);
Consumer discard_unit(Command body);
Consumer branch(Command on_true, Command on_false);
Command cut(Producer, Consumer);

Type type_of(const Producer&);
Type type_of(const Consumer&);

enum class Discipline { classical, structured };
enum class Strategy { call_by_value, call_by_name, call_by_need };

struct Program {
    Type result;
    Command entry;
    Discipline discipline = Discipline::classical;
};

// An optional existing scalar oracle checks scalar cuts and primitives in
// addition to the native checker. Ill-typed or unbound ASTs throw Error.
void verify(const Program&, TypeOracle* scalar_oracle = nullptr);

enum class Side { left, right };
struct Result {
    Type type;
    std::optional<std::uint32_t> scalar; // bool is 0 or 1
    std::optional<Side> injection;
};
struct Statistics {
    std::size_t steps = 0;
    std::size_t thunk_evaluations = 0;
    std::size_t memo_hits = 0;
};

class Machine {
public:
    Machine(Program, Strategy, TypeOracle* scalar_oracle = nullptr);
    ~Machine();
    Machine(Machine&&) noexcept;
    Machine& operator=(Machine&&) noexcept;

    // Exactly one transition; false only when already halted.
    bool step();
    bool halted() const;
    const Result& result() const;
    const Statistics& statistics() const;
    std::optional<Type> current_cut_type() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

Result evaluate(const Program&, Strategy, std::size_t fuel = 1000000,
                TypeOracle* scalar_oracle = nullptr);

} // namespace sequentir::calculus
