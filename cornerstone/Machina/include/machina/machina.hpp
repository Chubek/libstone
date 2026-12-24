#pragma once
#include "runtime.hpp"
#include <filesystem>
#include <functional>
#include <memory>
#include <ostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace machina {
struct Diagnostic : std::runtime_error { using runtime_error::runtime_error; };
struct Token { std::string text; std::size_t offset{}; enum Kind { End, Word, Number, String, Symbol } kind; };
std::vector<Token> lex(const std::string&);
std::string read_file(const std::filesystem::path&);
Word number(const std::string&);
struct Node { std::string rule, text; std::vector<Node> children; std::size_t offset{}; };
struct Pattern {
    enum Kind { Literal, Reference, Sequence, Choice, ZeroMore, OneMore, Optional } kind;
    std::string text; std::vector<Pattern> parts;
};
class Grammar {
    std::unordered_map<std::string,Pattern> rules_;
    std::string start_;
public:
    static Grammar parse(const std::string&);
    Node parse_source(const std::string&, std::size_t work_limit=1000000) const;
    const auto& rules() const { return rules_; }
    const std::string& start() const { return start_; }
};
enum class OperandKind { Immediate, Target, Slot };
struct Operand { std::string name; OperandKind kind; };
struct Expr {
    enum Kind { Constant, Variable, Unary, Binary, Call } kind;
    Word value{}; std::string text; std::vector<Expr> args; std::size_t id{};
};
struct Statement {
    enum Kind { Let, Push, Store, Write, Require, If, Next, Jump, Halt, Trap } kind;
    std::string name; std::size_t id{}; std::vector<Expr> args;
    std::vector<Statement> yes, no;
};
struct Instruction {
    std::string name; std::vector<Operand> operands;
    std::size_t take{}, give{}, locals{}, peak{};
    std::vector<Statement> body;
    bool falls{}, halts{}, traps{};
    std::vector<std::size_t> targets;
};
struct Machine {
    std::string name;
    std::size_t stack_cap=1024, slots_cap=64, memory_cap=1024;
    Word fuel=100000;
    std::vector<Instruction> instructions;
    static Machine parse(const std::string&);
    std::size_t opcode(const std::string&) const;
    std::uint64_t fingerprint() const;
};
struct Op { std::uint32_t code{}; std::vector<Word> args; };
struct Program { std::vector<Op> code; std::vector<std::string> slots; };
struct LowerArg { enum Kind { Immediate, Value, Slot, Label } kind; Word n{}; std::string label; };
struct LowerStmt {
    enum Kind { Child, Rest, All, Emit, Mark, With } kind;
    Word n{}; std::string name; std::vector<LowerArg> args;
    std::vector<LowerStmt> body;
};
class Lowering {
    std::unordered_map<std::string,std::vector<LowerStmt>> rules_;
public:
    static Lowering parse(const std::string&);
    void validate(const Machine&,const Grammar&) const;
    Program compile(const Machine&, const Node&) const;
};
struct VerifyReport { std::size_t reachable{}, max_stack{}; std::vector<std::int64_t> heights; };
VerifyReport verify(const Machine&, const Program&);
std::string disassemble(const Machine&, const Program&);
Program assemble(const Machine&,const std::string&);
void save_bytecode(const Machine&,const Program&,const std::filesystem::path&);
Program load_bytecode(const Machine&,const std::filesystem::path&);
class Runtime {
    std::vector<Word> stack_,slots_,memory_;
    State state_;
    Word machine_id_{};
public:
    explicit Runtime(const Machine&);
    Runtime(const Runtime&)=delete;
    Runtime& operator=(const Runtime&)=delete;
    Word machine_id() const { return machine_id_; }
    State& state(){ return state_; } const State& state()const{return state_;}
    void resume(){if(state_.status==Status::Yielded)state_.status=Status::Running;}
    bool equivalent(const Runtime&) const;
    std::string describe() const;
};
using Observer = std::function<void(const State&,const Op&)>;
void interpret(const Machine&,const Program&,Runtime&,Word budget,Observer observer={});
enum class Tier { Reference, Baseline, Optimized, Adaptive };
struct JitOptions { bool optimize=true; std::string compiler="c++"; std::filesystem::path include_dir; };
class Jit {
    struct Impl; std::unique_ptr<Impl> p_;
public:
    Jit(const Machine&,const Program&,JitOptions={});
    ~Jit(); Jit(Jit&&) noexcept; Jit& operator=(Jit&&) noexcept;
    Jit(const Jit&)=delete; Jit& operator=(const Jit&)=delete;
    void run(Runtime&,Word budget) const;
    static std::string generate(const Machine&,const Program&);
};
struct Policy { Word baseline_after=100, optimize_after=1000, quantum=64; JitOptions native; };
struct ExecutionReport { Word interpreted_steps{}, baseline_steps{}, optimized_steps{}; };
ExecutionReport adaptive(const Machine&,const Program&,Runtime&,Word,Policy={});
struct Project {
    Machine machine; Grammar grammar; Lowering lowering; Policy policy;
    static Project load(const std::filesystem::path&);
    Program compile(const std::string&) const;
};
std::string status_name(Status); std::string error_name(Error);
void print_ast(const Node&,std::ostream&,unsigned indent=0);
}
