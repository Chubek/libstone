#include "Jiterati-VM.hpp"

#include <sol/sol.hpp>

#include <array>
#include <limits>
#include <stdexcept>
#include <utility>

namespace jiterati::vm {
namespace {

static_assert(std::numeric_limits<lua_Integer>::digits == 63,
              "Jiterati VM synthesis requires 64-bit Lua integers");

enum class Operation {
    Push, Arg, Load, Store, Dup, Drop, Add, Sub, Mul, Div, Eq, Lt, Jump, Jnz, Ret
};

enum class Operand { None, Immediate, Argument, Local, Target };

struct Primitive {
    std::string_view name;
    Operation operation;
    Operand operand;
    unsigned pops;
    unsigned pushes;
};

constexpr Primitive primitives[] = {
    {"push",  Operation::Push,  Operand::Immediate, 0, 1},
    {"arg",   Operation::Arg,   Operand::Argument, 0, 1},
    {"load",  Operation::Load,  Operand::Local,    0, 1},
    {"store", Operation::Store, Operand::Local,    1, 0},
    {"dup",   Operation::Dup,   Operand::None,     1, 2},
    {"drop",  Operation::Drop,  Operand::None,     1, 0},
    {"add",   Operation::Add,   Operand::None,     2, 1},
    {"sub",   Operation::Sub,   Operand::None,     2, 1},
    {"mul",   Operation::Mul,   Operand::None,     2, 1},
    {"div",   Operation::Div,   Operand::None,     2, 1},
    {"eq",    Operation::Eq,    Operand::None,     2, 1},
    {"lt",    Operation::Lt,    Operand::None,     2, 1},
    {"jump",  Operation::Jump,  Operand::Target,   0, 0},
    {"jnz",   Operation::Jnz,   Operand::Target,   1, 0},
    {"ret",   Operation::Ret,   Operand::None,     1, 0},
};

struct Opcode {
    Operand operand = Operand::None;
    std::vector<const Primitive*> expansion;
};

using Opcodes = std::array<Opcode, 256>;

struct Instruction {
    const Primitive* primitive;
    Word operand;
    std::size_t source_index;
};

class StackGuard {
public:
    explicit StackGuard(lua_State* state) : state_(state), top_(lua_gettop(state)) {}
    ~StackGuard() { lua_settop(state_, top_); }

    StackGuard(const StackGuard&) = delete;
    StackGuard& operator=(const StackGuard&) = delete;

private:
    lua_State* state_;
    int top_;
};

[[noreturn]] void invalid(const std::string& path, const char* message) {
    throw std::invalid_argument("VM spec " + path + ": " + message);
}

std::string program_path(std::size_t index) {
    return "program[" + std::to_string(index) + "]";
}

[[noreturn]] void trap(const Instruction& instruction, const char* message) {
    throw std::runtime_error("VM " + program_path(instruction.source_index) + ": " + message);
}

std::string_view string_at(lua_State* state, int index, const std::string& path) {
    if (lua_type(state, index) != LUA_TSTRING) invalid(path, "expected a string");
    std::size_t length = 0;
    const char* value = lua_tolstring(state, index, &length);
    return {value, length};
}

Word integer_at(lua_State* state, int index, const std::string& path) {
    if (!lua_isinteger(state, index)) invalid(path, "expected an integer");
    return lua_tointeger(state, index);
}

void push_field(lua_State* state, int table, const char* field) {
    lua_pushstring(state, field);
    lua_rawget(state, table);
}

std::size_t count_field(lua_State* state, int table, const char* field) {
    push_field(state, table, field);
    Word count = lua_isnil(state, -1) ? 0 : integer_at(state, -1, field);
    lua_pop(state, 1);
    if (count < 0 || count > 65'535) invalid(field, "expected 0 to 65535");
    return static_cast<std::size_t>(count);
}

std::size_t sequence_size(lua_State* state, int table, const std::string& path) {
    if (!lua_istable(state, table)) invalid(path, "expected an array");
    table = lua_absindex(state, table);
    const std::size_t size = lua_rawlen(state, table);
    std::size_t count = 0;
    lua_pushnil(state);
    while (lua_next(state, table) != 0) {
        Word index = integer_at(state, -2, path);
        if (index < 1 || static_cast<std::uint64_t>(index) > size)
            invalid(path, "expected a dense array");
        ++count;
        lua_pop(state, 1);
    }
    if (count != size) invalid(path, "expected a dense array");
    return size;
}

Opcodes read_opcodes(lua_State* state, int table) {
    if (!lua_istable(state, table)) invalid("opcodes", "expected an opcode table");
    table = lua_absindex(state, table);
    Opcodes opcodes;
    lua_pushnil(state);
    while (lua_next(state, table) != 0) {
        Word id = integer_at(state, -2, "opcodes key");
        if (id < 0 || id >= static_cast<Word>(opcodes.size()))
            invalid("opcodes key", "expected 0 to 255");

        const auto path = "opcodes[" + std::to_string(id) + "]";
        const auto length = sequence_size(state, -1, path);
        if (length == 0 || length > 64) invalid(path, "expected 1 to 64 primitives");

        auto& opcode = opcodes[static_cast<std::size_t>(id)];
        for (std::size_t i = 1; i <= length; ++i) {
            lua_rawgeti(state, -1, static_cast<lua_Integer>(i));
            const auto operation_path = path + "[" + std::to_string(i) + "]";
            auto name = string_at(state, -1, operation_path);
            const Primitive* primitive = nullptr;
            for (const auto& candidate : primitives) {
                if (candidate.name == name) {
                    primitive = &candidate;
                    break;
                }
            }
            lua_pop(state, 1);
            if (!primitive) invalid(operation_path, "unknown primitive");
            if (i != length && (primitive->operand == Operand::Target ||
                                primitive->operation == Operation::Ret))
                invalid(operation_path, "control flow must end the opcode expansion");
            if (primitive->operand != Operand::None) {
                if (opcode.operand != Operand::None && opcode.operand != primitive->operand)
                    invalid(operation_path, "incompatible operand kinds in opcode expansion");
                opcode.operand = primitive->operand;
            }
            opcode.expansion.push_back(primitive);
        }
        lua_pop(state, 1);
    }
    return opcodes;
}

std::vector<Instruction> read_program(lua_State* state, int table, const Opcodes& opcodes,
                                      std::size_t arguments, std::size_t locals) {
    const auto length = sequence_size(state, table, "program");
    if (length == 0) invalid("program", "expected at least one instruction");
    table = lua_absindex(state, table);

    std::vector<Instruction> code;
    std::vector<std::size_t> offsets;
    offsets.reserve(length);
    for (std::size_t i = 1; i <= length; ++i) {
        const auto path = program_path(i);
        offsets.push_back(code.size());
        lua_rawgeti(state, table, static_cast<lua_Integer>(i));
        auto width = sequence_size(state, -1, path);
        if (width < 1 || width > 2) invalid(path, "expected {opcode} or {opcode, operand}");
        lua_rawgeti(state, -1, 1);
        Word id = integer_at(state, -1, path + " opcode");
        lua_pop(state, 1);
        if (id < 0 || id >= static_cast<Word>(opcodes.size()) ||
            opcodes[static_cast<std::size_t>(id)].expansion.empty())
            invalid(path, "undefined opcode");

        const auto& opcode = opcodes[static_cast<std::size_t>(id)];
        const std::size_t expected_width = opcode.operand == Operand::None ? 1 : 2;
        if (width != expected_width) invalid(path, "incorrect operand count");

        Word operand = 0;
        if (width == 2) {
            lua_rawgeti(state, -1, 2);
            operand = integer_at(state, -1, path + " operand");
            lua_pop(state, 1);
            switch (opcode.operand) {
            case Operand::Argument:
                if (operand < 1 || static_cast<std::uint64_t>(operand) > arguments)
                    invalid(path, "argument index out of range");
                break;
            case Operand::Local:
                if (operand < 1 || static_cast<std::uint64_t>(operand) > locals)
                    invalid(path, "local index out of range");
                break;
            case Operand::Target:
                if (operand < 1 || static_cast<std::uint64_t>(operand) > length)
                    invalid(path, "branch target out of range");
                break;
            case Operand::None:
            case Operand::Immediate:
                break;
            }
        }
        lua_pop(state, 1);
        for (const auto* primitive : opcode.expansion)
            code.push_back({primitive, operand, i});
    }
    for (auto& instruction : code) {
        if (instruction.primitive->operand == Operand::Target) {
            const auto target = static_cast<std::size_t>(instruction.operand - 1);
            instruction.operand = static_cast<Word>(offsets[target]);
        }
    }
    return code;
}

std::size_t verify_stack(const std::vector<Instruction>& code) {
    constexpr auto unknown = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> depths(code.size(), unknown);
    std::vector<std::size_t> pending = {0};
    depths[0] = 0;
    std::size_t peak = 0;
    bool has_return = false;
    while (!pending.empty()) {
        const auto pc = pending.back();
        pending.pop_back();
        const auto& instruction = code[pc];
        const auto& primitive = *instruction.primitive;
        const auto depth = depths[pc];
        if (depth < primitive.pops)
            invalid(program_path(instruction.source_index), "stack underflow");
        if (primitive.operation == Operation::Ret) {
            if (depth != 1)
                invalid(program_path(instruction.source_index), "return requires exactly one word");
            has_return = true;
            continue;
        }
        const auto next_depth = depth - primitive.pops + primitive.pushes;
        if (next_depth > peak) peak = next_depth;
        auto visit = [&](std::size_t target) {
            if (target == code.size())
                invalid(program_path(instruction.source_index), "execution can fall off the program");
            if (depths[target] == unknown) {
                depths[target] = next_depth;
                pending.push_back(target);
            } else if (depths[target] != next_depth) {
                invalid(program_path(code[target].source_index), "inconsistent stack depth at join");
            }
        };
        if (primitive.operand == Operand::Target)
            visit(static_cast<std::size_t>(instruction.operand));
        if (primitive.operation != Operation::Jump) visit(pc + 1);
    }
    if (!has_return) invalid("program", "no reachable return");
    return peak;
}

Word signed_word(std::uint64_t bits) {
    constexpr auto sign_bit = std::uint64_t{1} << 63;
    if (bits < sign_bit) return static_cast<Word>(bits);
    return std::numeric_limits<Word>::min() + static_cast<Word>(bits - sign_bit);
}

Word binary(const Instruction& instruction, Word lhs, Word rhs) {
    switch (instruction.primitive->operation) {
    case Operation::Add:
        return signed_word(static_cast<std::uint64_t>(lhs) + static_cast<std::uint64_t>(rhs));
    case Operation::Sub:
        return signed_word(static_cast<std::uint64_t>(lhs) - static_cast<std::uint64_t>(rhs));
    case Operation::Mul:
        return signed_word(static_cast<std::uint64_t>(lhs) * static_cast<std::uint64_t>(rhs));
    case Operation::Div:
        if (rhs == 0) trap(instruction, "division by zero");
        if (lhs == std::numeric_limits<Word>::min() && rhs == -1)
            trap(instruction, "division overflow");
        return lhs / rhs;
    case Operation::Eq: return lhs == rhs;
    case Operation::Lt: return lhs < rhs;
    default: throw std::logic_error("unexpected VM binary operation");
    }
}

template <typename Load>
Machine load_chunk(Load load) {
    const std::unique_ptr<lua_State, decltype(&lua_close)> lua(luaL_newstate(), lua_close);
    if (!lua) throw std::runtime_error("could not create Lua state for VM synthesis");
    auto* state = lua.get();
    if (load(state) != LUA_OK || lua_pcall(state, 0, 1, 0) != LUA_OK) {
        const char* error = lua_tostring(state, -1);
        throw std::runtime_error(std::string("VM Lua chunk: ") +
                                 (error ? error : "non-string Lua error"));
    }
    return synthesize(state, -1);
}

std::vector<Word> read_args(lua_State* state, int table) {
    const auto count = sequence_size(state, table, "arguments");
    std::vector<Word> args;
    args.reserve(count);
    for (std::size_t i = 1; i <= count; ++i) {
        lua_rawgeti(state, table, static_cast<lua_Integer>(i));
        args.push_back(integer_at(state, -1, "argument[" + std::to_string(i) + "]"));
        lua_pop(state, 1);
    }
    return args;
}

template <typename Call>
int lua_result(lua_State* state, Call call) {
    try {
        return call();
    } catch (const std::exception& error) {
        lua_pushstring(state, error.what());
    }
    return lua_error(state);
}

int lua_synthesize(lua_State* state) {
    return lua_result(state, [state] {
        return sol::stack::push(state, synthesize(state, 1));
    });
}

int lua_run(lua_State* state) {
    return lua_result(state, [state] {
        if (!sol::stack::check<Machine>(state, 1)) invalid("run", "expected a machine");
        const auto& machine = sol::stack::get<const Machine&>(state, 1);
        std::size_t steps = default_step_limit;
        if (!lua_isnoneornil(state, 3)) {
            auto value = integer_at(state, 3, "step limit");
            if (value < 0 ||
                static_cast<std::uint64_t>(value) > std::numeric_limits<std::size_t>::max())
                invalid("step limit", "out of range");
            steps = static_cast<std::size_t>(value);
        }
        lua_pushinteger(state, machine.run(read_args(state, 2), steps));
        return 1;
    });
}

} // namespace

struct Machine::Impl {
    std::string name;
    std::size_t arguments;
    std::size_t locals;
    std::size_t peak;
    std::vector<Instruction> code;
};

Machine::Machine(std::shared_ptr<const Impl> impl) : impl_(std::move(impl)) {}

const std::string& Machine::name() const noexcept { return impl_->name; }

std::size_t Machine::argument_count() const noexcept { return impl_->arguments; }

Word Machine::run(const std::vector<Word>& args, std::size_t step_limit) const {
    if (args.size() != impl_->arguments)
        throw std::invalid_argument("VM argument count mismatch: expected " +
                                    std::to_string(impl_->arguments));
    std::vector<Word> locals(impl_->locals);
    std::vector<Word> stack;
    stack.reserve(impl_->peak);
    const auto pop = [&]() {
        Word word = stack.back();
        stack.pop_back();
        return word;
    };

    std::size_t pc = 0;
    for (std::size_t step = 0; step < step_limit; ++step) {
        const auto& instruction = impl_->code[pc++];
        const Word operand = instruction.operand;
        switch (instruction.primitive->operation) {
        case Operation::Push: stack.push_back(operand); break;
        case Operation::Arg: stack.push_back(args[static_cast<std::size_t>(operand - 1)]); break;
        case Operation::Load: stack.push_back(locals[static_cast<std::size_t>(operand - 1)]); break;
        case Operation::Store: locals[static_cast<std::size_t>(operand - 1)] = pop(); break;
        case Operation::Dup: stack.push_back(stack.back()); break;
        case Operation::Drop: pop(); break;
        case Operation::Add:
        case Operation::Sub:
        case Operation::Mul:
        case Operation::Div:
        case Operation::Eq:
        case Operation::Lt: {
            const Word rhs = pop();
            stack.back() = binary(instruction, stack.back(), rhs);
            break;
        }
        case Operation::Jump: pc = static_cast<std::size_t>(operand); break;
        case Operation::Jnz:
            if (pop() != 0) pc = static_cast<std::size_t>(operand);
            break;
        case Operation::Ret: return stack.back();
        }
    }
    trap(impl_->code[pc], "step limit exceeded");
}

Machine synthesize(lua_State* state, int index) {
    if (!state || !lua_istable(state, index)) invalid("root", "expected a table");
    StackGuard guard(state);
    const int table = lua_absindex(state, index);
    if (!lua_checkstack(state, 16)) throw std::runtime_error("VM Lua stack exhausted");
    lua_pushnil(state);
    while (lua_next(state, table) != 0) {
        auto key = string_at(state, -2, "root key");
        if (key != "version" && key != "name" && key != "arguments" &&
            key != "locals" && key != "opcodes" && key != "program")
            invalid("root", "unknown field");
        lua_pop(state, 1);
    }

    push_field(state, table, "version");
    if (integer_at(state, -1, "version") != 1) invalid("version", "expected version 1");
    lua_pop(state, 1);
    push_field(state, table, "name");
    auto name = std::string(string_at(state, -1, "name"));
    if (name.empty()) invalid("name", "expected a nonempty name");
    lua_pop(state, 1);

    auto arguments = count_field(state, table, "arguments");
    auto locals = count_field(state, table, "locals");
    push_field(state, table, "opcodes");
    auto opcodes = read_opcodes(state, -1);
    lua_pop(state, 1);
    push_field(state, table, "program");
    auto code = read_program(state, -1, opcodes, arguments, locals);
    auto peak = verify_stack(code);
    return Machine(std::make_shared<Machine::Impl>(
        Machine::Impl{std::move(name), arguments, locals, peak, std::move(code)}));
}

Machine synthesize_lua(std::string_view source) {
    return load_chunk([source](lua_State* state) {
        return luaL_loadbufferx(state, source.empty() ? "" : source.data(), source.size(),
                               "=(VM spec)", "t");
    });
}

Machine synthesize_file(const std::string& path) {
    return load_chunk([&path](lua_State* state) {
        return luaL_loadfilex(state, path.c_str(), "t");
    });
}

void register_lua_api(lua_State* state) {
    if (!state) throw std::invalid_argument("VM registration requires a Lua state");
    sol::state_view lua(state);
    sol::table module = lua["ljiterati"].get_or_create<sol::table>();
    sol::table bindings = lua.create_table();
    bindings.new_usertype<Machine>("Machine", sol::no_constructor,
        "name", sol::property(&Machine::name),
        "argument_count", sol::property(&Machine::argument_count),
        "run", lua_run);
    bindings.set_function("synthesize", lua_synthesize);
    module["vm"] = bindings;
}

} // namespace jiterati::vm
