#pragma once
#include "bytecode.hpp"
#include <functional>

namespace ccamr::lua_chunk_detail {

// A refill returns the entire accumulated prefix, which stays valid until the
// next refill. Binary load(reader) stops at the last required byte: unlike a
// text parser it must not request another piece to check for EOF.
using Refill = std::function<std::string_view(std::size_t)>;

// PUC Lua 5.4 native chunks: sizes are big-endian base-128, with the
// high bit marking the last byte. Instruction words and numbers are native.
class Reader {
    std::string_view input;
    std::size_t consumed = 0;
    Refill refill;
    Limits limits;
    Program program;
    std::size_t instructions_left, constants_left, slots_left;
    std::size_t diagnostic_bytes_left;

    [[noreturn]] static void bad(const char *why) {
        throw Error({}, std::string("bad binary format (") + why + ")", ErrorCategory::syntax);
    }
    std::string_view take(std::size_t n) {
        if (n > limits.source_bytes - consumed)
            bad("source byte limit");
        if (n > input.size() - consumed) {
            if (!refill)
                bad("truncated chunk");
            input = refill(consumed + n);
            if (input.size() < consumed + n)
                bad("truncated chunk");
        }
        auto bytes = input.substr(consumed, n);
        consumed += n;
        return bytes;
    }
    template <class T> T scalar() {
        T value;
        auto bytes = take(sizeof(T));
        std::memcpy(&value, bytes.data(), sizeof(T));
        return value;
    }
    unsigned byte() { return scalar<unsigned char>(); }
    unsigned count() {
        unsigned n = 0;
        for (;;) {
            unsigned b = byte();
            if (n > 0x7fffffffu >> 7)
                bad("size overflow");
            n = (n << 7) | (b & 127);
            if (b & 128)
                return n;
        }
    }
    std::string_view string(bool nullable = true) {
        unsigned n = count();
        if (!n && !nullable)
            bad("missing string");
        if (n && n - 1 > limits.string_bytes)
            bad("string limit");
        return take(n ? n - 1 : 0);
    }
    unsigned constant(Prototype &p, Value v) {
        if (!constants_left)
            bad("constant limit");
        --constants_left;
        p.constants.push_back(std::move(v));
        return static_cast<unsigned>(p.constants.size() - 1);
    }
    // Opcode order is part of the PUC 5.4 binary ABI.
    enum Opcode : unsigned {
        MOVE,
        LOADI,
        LOADF,
        LOADK,
        LOADKX,
        LOADFALSE,
        LFALSESKIP,
        LOADTRUE,
        LOADNIL,
        GETUPVAL,
        SETUPVAL,
        GETTABUP,
        GETTABLE,
        GETI,
        GETFIELD,
        SETTABUP,
        SETTABLE,
        SETI,
        SETFIELD,
        NEWTABLE,
        SELF,
        ADDI,
        ADDK,
        SUBK,
        MULK,
        MODK,
        POWK,
        DIVK,
        IDIVK,
        BANDK,
        BORK,
        BXORK,
        SHRI,
        SHLI,
        ADD,
        SUB,
        MUL,
        MOD,
        POW,
        DIV,
        IDIV,
        BAND,
        BOR,
        BXOR,
        SHL,
        SHR,
        MMBIN,
        MMBINI,
        MMBINK,
        UNM,
        BNOT,
        NOT,
        LEN,
        CONCAT,
        CLOSE,
        TBC,
        JMP,
        EQ,
        LT,
        LE,
        EQK,
        EQI,
        LTI,
        LEI,
        GTI,
        GEI,
        TEST,
        TESTSET,
        CALL,
        TAILCALL,
        RETURN,
        RETURN0,
        RETURN1,
        FORLOOP,
        FORPREP,
        TFORPREP,
        TFORCALL,
        TFORLOOP,
        SETLIST,
        CLOSURE,
        VARARG,
        VARARGPREP,
        EXTRAARG
    };
    void translate(Prototype &p, const std::vector<std::uint32_t> &words,
                   const std::vector<unsigned> &children, const std::vector<unsigned> &lines,
                   std::vector<LocalDebugRange> &locals) {
        const unsigned scratch = p.num_slots;
        auto temp = [&](unsigned offset = 0) {
            if (scratch + offset >= limits.locals || scratch + offset >= limits.stack)
                bad("slot limit");
            p.num_slots = p.max_stack = std::max(p.num_slots, scratch + offset + 1);
            return scratch + offset;
        };
        unsigned current_line = 0;
        auto emit = [&](ccamr_opcode op, unsigned a = 0, unsigned b = 0, unsigned c = 0, unsigned aux = 0) {
            if (!instructions_left)
                bad("instruction limit");
            --instructions_left;
            p.code.push_back({op, a, b, c, 0, aux});
            Span span;
            span.begin.line = span.end.line = current_line;
            p.spans.push_back(span);
        };
        auto safepoint = [&](unsigned live) {
            auto index = static_cast<unsigned>(p.safepoints.size());
            p.safepoints.push_back({static_cast<unsigned>(p.code.size()), 0, live});
            emit(CCAMR_OP_SAFEPOINT, index, 0, 0, 1);
        };
        auto reg = [&](unsigned r) {
            if (r >= scratch)
                bad("register range");
            return r;
        };
        const unsigned pool = static_cast<unsigned>(p.constants.size());
        auto key = [&](unsigned i) {
            if (i >= pool)
                bad("constant range");
            return i;
        };
        auto field_key = [&](unsigned i) {
            key(i);
            if (!p.constants[i].is_string())
                bad("field key is not a string");
            return i;
        };
        auto up = [&](unsigned i) {
            if (i >= p.upvalues.size())
                bad("upvalue range");
            return i;
        };
        auto range = [&](unsigned start, unsigned n) {
            if (start > scratch || n > scratch - start)
                bad("register range");
        };
        static constexpr ccamr_opcode arithmetic[] = {
            CCAMR_OP_ADD,  CCAMR_OP_SUB,  CCAMR_OP_MUL, CCAMR_OP_MOD,  CCAMR_OP_POW, CCAMR_OP_DIV,
            CCAMR_OP_IDIV, CCAMR_OP_BAND, CCAMR_OP_BOR, CCAMR_OP_BXOR, CCAMR_OP_SHL, CCAMR_OP_SHR};
        // Branch operands initially refer to Lua PCs. Arithmetic companions and
        // EXTRAARG words have no entry in this map and cannot be jumped into.
        std::vector<unsigned> entries(words.size(), kOpen);
        auto target = [&](std::int64_t pc) {
            if (pc < 0 || static_cast<std::uint64_t>(pc) >= words.size())
                bad("branch target");
            return static_cast<unsigned>(pc);
        };
        using Kind = diagnostic_detail::NameKind;
        struct Origin {
            Kind kind = Kind::none;
            std::string_view text{};
        };
        // PUC register numbers are the ordinal positions of live locals.
        std::vector<const LocalDebugRange *> active;
        std::size_t next_local = 0;
        std::vector<Origin> origins(scratch);
        auto operand = [&](unsigned slot) -> Origin {
            if (slot < active.size()) return {Kind::local, active[slot]->name};
            return slot < scratch ? origins[slot] : Origin{};
        };
        auto annotate = [&](Origin first, Origin second = {}) {
            if (first.kind == Kind::none && second.kind == Kind::none) return;
            if (first.text.size() + second.text.size() > diagnostic_bytes_left)
                bad("operand diagnostic name limit");
            diagnostic_bytes_left -= first.text.size() + second.text.size();
            p.operand_diagnostics.push_back({static_cast<unsigned>(p.code.size() - 1),
                {{first.kind, std::string(first.text)}, {second.kind, std::string(second.text)}}});
        };
        // Translation appends constants, so views into p.constants would dangle.
        std::vector<std::string> keys(pool);
        for (unsigned i = 0; i < pool; ++i)
            if (auto str = p.constants[i].as_string()) keys[i] = *str;
        // A temporary defined on one incoming path may be undefined on another.
        std::vector<bool> join(words.size());
        for (unsigned pc = 0; pc < words.size(); ++pc) {
            unsigned w = words[pc], op = w & 127, bx = w >> 15;
            std::int64_t dest = -1;
            if (op == JMP) dest = std::int64_t(pc) + 1 + int(w >> 7) - 16777215;
            if (op == FORPREP || op == TFORPREP) dest = pc + bx + (op == FORPREP ? 2 : 1);
            if (op == FORLOOP || op == TFORLOOP) dest = std::int64_t(pc) + 1 - bx;
            if (op == LFALSESKIP || (op >= EQ && op <= TESTSET)) dest = pc + 2;
            if (dest >= 0 && static_cast<std::size_t>(dest) < join.size()) join[dest] = true;
        }
        for (unsigned pc = 0; pc < words.size(); ++pc) {
            if (join[pc]) std::fill(origins.begin(), origins.end(), Origin{});
            while (!active.empty() && active.back()->end <= pc) active.pop_back();
            while (next_local < locals.size() && locals[next_local].start <= pc) {
                auto &local = locals[next_local++];
                if (local.end <= pc) continue;
                if (active.size() >= scratch || (!active.empty() && local.end > active.back()->end))
                    bad("invalid active local ranges");
                active.push_back(&local);
            }
            current_line = lines.empty() ? 0 : lines[pc];
            entries[pc] = static_cast<unsigned>(p.code.size());
            unsigned w = words[pc];
            auto op = static_cast<Opcode>(w & 127);
            unsigned a = (w >> 7) & 255, b = (w >> 16) & 255, c = w >> 24, bx = w >> 15;
            const bool k = (w & 0x8000) != 0;
            auto extra = [&] {
                if (++pc == words.size() || (words[pc] & 127) != EXTRAARG)
                    bad("missing EXTRAARG");
                return words[pc] >> 7;
            };
            auto rk = [&](unsigned value) {
                if (!k)
                    return reg(value);
                emit(CCAMR_OP_LOADK, temp(), key(value));
                return scratch;
            };
            if (op >= ADDI && op <= SHR) {
                bool immediate = op == ADDI || op == SHRI || op == SHLI;
                unsigned index = op == ADDI ? 0 : op < ADD ? op - ADDK : op - ADD;
                if (++pc == words.size())
                    bad("missing arithmetic companion");
                unsigned mm = words[pc], event = mm >> 24, rhs = (mm >> 16) & 255;
                bool flip = (mm & 0x8000) != 0;
                if ((mm & 127) != (immediate ? MMBINI : op < ADD ? MMBINK : MMBIN) || ((mm >> 7) & 255) != b)
                    bad("arithmetic companion mismatch");
                unsigned left = reg(b), right;
                if (immediate) {
                    int imm = static_cast<int>(rhs) - 127;
                    if (op == SHRI || op == SHLI) {
                        index = event == 16 ? 10 : 11;
                        bool negated = op == SHRI && index == 10;
                        if (flip != (op == SHLI) || (op == SHLI && index != 10) ||
                            imm != (negated ? -1 : 1) * (int(c) - 127))
                            bad("invalid immediate shift");
                    } else if (event == 7 && !flip && imm == -(static_cast<int>(c) - 127))
                        index = 1;
                    else if (rhs != c)
                        bad("immediate mismatch");
                    emit(CCAMR_OP_LOADK, temp(), constant(p, Value(imm)));
                    right = scratch;
                } else {
                    if (rhs != c)
                        bad("arithmetic operand mismatch");
                    if (op < ADD) {
                        if (!p.constants[key(c)].is_number())
                            bad("arithmetic constant is not a number");
                        emit(CCAMR_OP_LOADK, temp(), key(c));
                        right = scratch;
                    } else {
                        if (flip)
                            bad("invalid operand order");
                        right = reg(c);
                    }
                }
                if (event != 6 + index)
                    bad("arithmetic event mismatch");
                emit(arithmetic[index], reg(a), flip ? right : left, flip ? left : right);
                annotate(operand(flip ? right : left), operand(flip ? left : right));
                origins[a] = {};
                continue;
            }
            switch (op) {
            case MOVE:
                emit(CCAMR_OP_MOVE, reg(a), reg(b));
                break;
            case LOADI:
            case LOADF: {
                int value = static_cast<int>(bx) - 65535;
                emit(CCAMR_OP_LOADK, reg(a), constant(p, op == LOADI ? Value(value) : Value(double(value))));
                break;
            }
            case LOADK:
            case LOADKX: {
                unsigned index = key(op == LOADK ? bx : extra());
                emit(CCAMR_OP_LOADK, reg(a), index);
                origins[a] = p.constants[index].is_string() ? Origin{Kind::constant, keys[index]} : Origin{};
                continue;
            }
            case LFALSESKIP:
                emit(CCAMR_OP_LOADBOOL, reg(a), 0);
                emit(CCAMR_OP_JMP, target(pc + 2));
                break;
            case LOADFALSE:
            case LOADTRUE:
                emit(CCAMR_OP_LOADBOOL, reg(a), op == LOADTRUE);
                break;
            case LOADNIL:
                range(a, b + 1);
                for (unsigned i = 0; i <= b; ++i)
                    emit(CCAMR_OP_LOADNIL, a + i);
                break;
            case GETUPVAL:
                emit(CCAMR_OP_GETUPVAL, reg(a), up(b));
                break;
            case SETUPVAL:
                emit(CCAMR_OP_SETUPVAL, up(b), reg(a));
                break;
            case GETTABUP:
                emit(CCAMR_OP_GETUPVAL, temp(), up(b));
                emit(CCAMR_OP_GETFIELD, reg(a), scratch, field_key(c));
                break;
            case GETTABLE:
                emit(CCAMR_OP_GETTABLE, reg(a), reg(b), reg(c));
                break;
            case GETI:
                emit(CCAMR_OP_GETINDEX, reg(a), reg(b), constant(p, Value(int(c))));
                break;
            case GETFIELD:
                emit(CCAMR_OP_GETFIELD, reg(a), reg(b), field_key(c));
                break;
            case SETTABUP: {
                unsigned value = rk(c);
                emit(CCAMR_OP_GETUPVAL, temp(1), up(a));
                emit(CCAMR_OP_SETFIELD, scratch + 1, field_key(b), value);
                break;
            }
            case SETTABLE:
                emit(CCAMR_OP_SETTABLE, reg(a), reg(b), rk(c));
                break;
            case SETI:
                emit(CCAMR_OP_SETINDEX, reg(a), constant(p, Value(int(b))), rk(c));
                break;
            case SETFIELD:
                emit(CCAMR_OP_SETFIELD, reg(a), field_key(b), rk(c));
                break;
            case NEWTABLE:
                if (extra() && !k)
                    bad("unexpected table size extension");
                emit(CCAMR_OP_NEWTABLE, reg(a));
                safepoint(scratch);
                break;
            case SELF: {
                unsigned field = rk(c);
                emit(CCAMR_OP_MOVE, temp(1), reg(b));
                emit(CCAMR_OP_GETTABLE, reg(a), scratch + 1, field);
                emit(CCAMR_OP_MOVE, reg(a + 1), scratch + 1);
                break;
            }
            case UNM:
            case BNOT:
            case NOT:
            case LEN: {
                constexpr ccamr_opcode unary[] = {CCAMR_OP_UNM, CCAMR_OP_BNOT, CCAMR_OP_NOT, CCAMR_OP_LEN};
                emit(unary[op - UNM], reg(a), reg(b));
                break;
            }
            case CONCAT:
                if (b < 2)
                    bad("invalid CONCAT length");
                range(a, b);
                emit(CCAMR_OP_MOVE, temp(), a + b - 1);
                for (unsigned i = b - 1; i > 0; --i)
                    emit(CCAMR_OP_CONCAT, i == 1 ? a : scratch, a + i - 1, scratch);
                safepoint(scratch);
                break;
            case CLOSE:
            case TBC:
                emit(op == CLOSE ? CCAMR_OP_CLOSE : CCAMR_OP_TBC, reg(a));
                break;
            case JMP:
                emit(CCAMR_OP_JMP, target(std::int64_t(pc) + 1 + int(w >> 7) - 16777215));
                break;
            case EQ:
            case LT:
            case LE:
            case EQK:
            case EQI:
            case LTI:
            case LEI:
            case GTI:
            case GEI:
            case TEST: {
                if (pc + 1 >= words.size() || (words[pc + 1] & 127) != JMP)
                    bad("test without JMP");
                unsigned condition = reg(a);
                if (op != TEST) {
                    constexpr ccamr_opcode cmp[] = {CCAMR_OP_EQ, CCAMR_OP_LT, CCAMR_OP_LE,
                                                    CCAMR_OP_EQ, CCAMR_OP_EQ, CCAMR_OP_LT,
                                                    CCAMR_OP_LE, CCAMR_OP_GT, CCAMR_OP_GE};
                    unsigned rhs = b;
                    if (op >= EQK) {
                        int imm = int(b) - 127;
                        emit(CCAMR_OP_LOADK, temp(),
                             op == EQK ? key(b) : constant(p, c ? Value(double(imm)) : Value(imm)));
                        rhs = scratch;
                    } else
                        reg(b);
                    emit(cmp[op - EQ], temp(), condition, rhs);
                    condition = scratch;
                }
                emit(CCAMR_OP_BRANCH, condition, target(pc + (k ? 1 : 2)), target(pc + (k ? 2 : 1)));
                break;
            }
            case TESTSET: {
                // The selected path assigns A before executing the following JMP.
                if (pc + 1 >= words.size() || (words[pc + 1] & 127) != JMP)
                    bad("TESTSET without JMP");
                // Internal labels (high bit) already address translated instructions.
                unsigned assign = kOpen ^ (static_cast<unsigned>(p.code.size()) + 1);
                emit(CCAMR_OP_BRANCH, reg(b), k ? assign : target(pc + 2), k ? target(pc + 2) : assign);
                emit(CCAMR_OP_MOVE, reg(a), b);
                break;
            }
            case CALL:
            case TAILCALL:
                if (b)
                    range(a, b);
                if (op == CALL && c)
                    range(a, c - 1);
                emit(op == CALL ? CCAMR_OP_CALL : CCAMR_OP_TAILCALL, reg(a), a, c - 1, b - 1);
                annotate(operand(a));
                if (op == CALL)
                    safepoint(c ? a + c - 1 : a);
                break;
            case RETURN:
                if (b)
                    range(a, b - 1);
                emit(CCAMR_OP_RETURN, b == 1 ? 0 : reg(a), b - 1);
                break;
            case RETURN0:
                emit(CCAMR_OP_RETURN);
                break;
            case RETURN1:
                emit(CCAMR_OP_RETURN, reg(a), 1);
                break;
            case FORLOOP:
            case FORPREP: {
                range(a, 4);
                emit(op == FORLOOP ? CCAMR_OP_FORLOOP : CCAMR_OP_FORPREP, temp(), a);
                unsigned next = target(pc + 1);
                unsigned jump = target(std::int64_t(pc) + (op == FORLOOP ? 1 - int(bx) : 2 + int(bx)));
                unsigned move = kOpen ^ (static_cast<unsigned>(p.code.size()) + 1);
                emit(CCAMR_OP_BRANCH, scratch, move, op == FORLOOP ? next : jump);
                emit(CCAMR_OP_MOVE, a + 3, a);
                emit(CCAMR_OP_JMP, op == FORLOOP ? jump : next);
                break;
            }
            case TFORPREP:
                emit(CCAMR_OP_TBC, reg(a + 3));
                emit(CCAMR_OP_JMP, target(pc + 1 + bx));
                break;
            case TFORCALL:
                range(a, 4);
                range(a + 4, c);
                emit(CCAMR_OP_CALL, reg(a + 4), a, c, 2);
                break;
            case TFORLOOP: {
                emit(CCAMR_OP_LOADNIL, temp());
                emit(CCAMR_OP_EQ, scratch, reg(a + 4), scratch);
                unsigned move = kOpen ^ (static_cast<unsigned>(p.code.size()) + 1);
                emit(CCAMR_OP_BRANCH, scratch, target(pc + 1), move);
                emit(CCAMR_OP_MOVE, a + 2, a + 4);
                emit(CCAMR_OP_JMP, target(std::int64_t(pc) + 1 - int(bx)));
                break;
            }
            case SETLIST:
                if (k) {
                    unsigned high = extra();
                    if (high > 0x7fffff)
                        bad("SETLIST extension range");
                    c += high * 256;
                }
                if (b)
                    range(a + 1, b);
                emit(CCAMR_OP_SETLIST, reg(a), reg(a + 1), c + 1, b ? b : kOpen);
                break;
            case CLOSURE:
                if (bx >= children.size())
                    bad("child index");
                emit(CCAMR_OP_CLOSURE, reg(a), children[bx]);
                safepoint(scratch);
                break;
            case VARARG:
                if (!p.vararg)
                    bad("unexpected vararg");
                if (c)
                    range(a, c - 1);
                emit(CCAMR_OP_VARARG, reg(a), c - 1);
                break;
            case VARARGPREP:
                if (pc || !p.vararg || a != p.num_params)
                    bad("invalid vararg setup");
                emit(CCAMR_OP_NOP);
                break;
            default:
                bad("unsupported Lua 5.4 opcode");
            }
            if (op == GETTABLE || op == GETFIELD || op == GETI || op == UNM || op == BNOT || op == LEN)
                annotate(operand(b));
            if (op == SETTABLE || op == SETI || op == SETFIELD) annotate(operand(a));
            if (op == MOVE) origins[a] = operand(b);
            else if (op == GETTABLE && operand(c).kind == Kind::constant)
                origins[a] = {operand(b).text == "_ENV" ? Kind::global : Kind::field, operand(c).text};
            else if (op == GETFIELD || op == GETTABUP)
                origins[a] = {op == GETTABUP && p.upvalues[b].name == "_ENV" ? Kind::global : Kind::field, keys[c]};
            else if (op == GETUPVAL && !p.upvalues[b].name.empty()) origins[a] = {Kind::upvalue, p.upvalues[b].name};
            else if (op == SELF) {
                const auto method = k ? Origin{Kind::method, keys[c]}
                    : operand(c).kind == Kind::constant ? Origin{Kind::method, operand(c).text} : Origin{};
                origins[a + 1] = operand(b);
                origins[a] = method;
            } else if (op == LOADNIL) std::fill_n(origins.begin() + a, b + 1, Origin{});
            else if ((op >= LOADI && op <= GETFIELD && op != SETUPVAL) || op == NEWTABLE ||
                     (op >= UNM && op <= CONCAT) || op == CLOSURE) origins[a] = {};
            else if (op == CALL || op == VARARG) std::fill(origins.begin() + a, origins.end(), Origin{});
            else if (op >= JMP && op <= TFORLOOP) std::fill(origins.begin(), origins.end(), Origin{});

        }
        auto resolve = [&](unsigned &destination) {
            if (destination & 0x80000000u) {
                destination ^= kOpen;
                return;
            }
            destination = entries[destination];
            if (destination == kOpen)
                bad("branch into instruction companion");
        };
        for (auto &i : p.code) {
            if (i.op == CCAMR_OP_JMP)
                resolve(i.a);
            else if (i.op == CCAMR_OP_BRANCH) {
                resolve(i.b);
                resolve(i.c);
            }
        }
        // A companion word has no separate CCAMR instruction. Map a scope
        // boundary there to the end of its owning instruction's expansion.
        entries.push_back(static_cast<unsigned>(p.code.size()));
        for (auto pc = words.size(); pc > 0; --pc)
            if (entries[pc - 1] == kOpen) entries[pc - 1] = entries[pc];
        for (auto &local : locals) {
            local.start = entries[local.start];
            local.end = entries[local.end];
        }
        p.local_ranges = std::move(locals);
        if (p.num_slots > slots_left)
            bad("aggregate slot limit");
        slots_left -= p.num_slots;
        p.slots.resize(p.num_slots);
        for (unsigned i = 0; i < p.num_params; ++i)
            p.slots[i].parameter = true;
    }
    unsigned function(unsigned parent, unsigned depth) {
        if (depth > limits.nesting || depth > 256 || program.functions.size() >= limits.tokens)
            bad("prototype limit");
        unsigned id = static_cast<unsigned>(program.functions.size());
        program.functions.emplace_back();
        Prototype p;
        p.parent = parent;
        auto name = string();
        if (id == 0)
            program.source_name = name.empty() ? "=?" : std::string(name);
        unsigned first_line = count();
        p.definition_line = first_line;
        const unsigned last_definition_line = count();
        p.definition_span =
            Span{Position{0, first_line, 1}, Position{0, last_definition_line, 1}};
        p.num_params = byte();
        unsigned vararg = byte();
        p.vararg = vararg != 0;
        p.max_stack = p.num_slots = byte();
        if (vararg > 1 || !p.num_slots || p.num_params > p.num_slots || p.num_slots > limits.locals ||
            p.num_slots > limits.stack)
            bad("invalid function header");
        unsigned n = count();
        if (!n || n > instructions_left || n > limits.source_bytes / 4)
            bad("invalid code size");
        auto code = take(std::size_t(n) * 4);
        std::vector<std::uint32_t> words(n);
        std::memcpy(words.data(), code.data(), code.size());
        for (unsigned i = count(); i; --i) {
            switch (byte()) {
            case 0:
                constant(p, Value());
                break;
            case 1:
                constant(p, Value(false));
                break;
            case 17:
                constant(p, Value(true));
                break;
            case 3:
                constant(p, Value(scalar<std::int64_t>()));
                break;
            case 19:
                constant(p, Value(scalar<double>()));
                break;
            case 4:
            case 20:
                constant(p, Value(std::string(string(false))));
                break;
            default:
                bad("invalid constant tag");
            }
        }
        unsigned ups = count();
        if (ups > 255)
            bad("upvalue limit");
        for (unsigned i = 0; i < ups; ++i) {
            unsigned stack = byte(), index = byte(), kind = byte();
            if (stack > 1 || kind > 3)
                bad("invalid capture descriptor");
            p.upvalues.push_back(
                {{}, stack ? UpvalueSource::parent_slot : UpvalueSource::parent_upvalue, index});
        }
        std::vector<unsigned> children;
        for (unsigned i = count(); i; --i)
            children.push_back(function(id, depth + 1));
        unsigned lines = count();
        if (lines && lines != n)
            bad("line table length");
        std::string deltas(take(lines));
        std::vector<unsigned> line_numbers(lines);
        unsigned absolute = count();
        std::int64_t line = first_line;
        for (unsigned pc = 0; pc < lines; ++pc) {
            int delta = static_cast<unsigned char>(deltas[pc]);
            if (delta == 128) {
                if (!absolute || count() != pc)
                    bad("absolute line table mismatch");
                --absolute;
                line = count();
            } else
                line += delta < 128 ? delta : delta - 256;
            if (line < 0 || line > 0x7fffffff)
                bad("line number range");
            line_numbers[pc] = static_cast<unsigned>(line);
        }
        if (absolute)
            bad("unused absolute line entries");
        std::vector<LocalDebugRange> locals;
        for (unsigned i = count(); i; --i) {
            std::string local(string());
            unsigned start = count(), end = count();
            if (start > end || end > n || (!locals.empty() && start < locals.back().start))
                bad("local pc range");
            locals.push_back({std::move(local), start, end});
        }
        unsigned names = count();
        if (names && names != ups)
            bad("upvalue name count");
        for (unsigned i = 0; i < names; ++i)
            p.upvalues[i].name = string();
        // The parent capture coordinates in a dumped closure no longer have
        // a parent. load supplies the first cell and initializes the rest to nil.
        if (!id)
            for (auto &capture : p.upvalues) {
                capture.source = UpvalueSource::parent_slot;
                capture.index = 0;
            }
        for (auto child : children)
            for (const auto &up : program.functions[child].upvalues)
                if (up.index >= (up.source == UpvalueSource::parent_slot ? p.num_slots : ups))
                    bad("invalid child capture");
        translate(p, words, children, line_numbers, locals);
        program.functions[id] = std::move(p);
        return id;
    }

  public:
    Reader(std::string_view bytes, Limits lim, Refill more)
        : input(bytes), refill(std::move(more)), limits(lim), instructions_left(lim.instructions),
          constants_left(lim.tokens), slots_left(std::max(lim.tokens, lim.stack)),
          diagnostic_bytes_left(diagnostic_detail::operand_name_budget(lim)) {}
    Program read() {
        if (input.size() > limits.source_bytes)
            bad("source byte limit");
        if (take(4) != "\x1bLua")
            bad("not a binary chunk");
        if (byte() != 0x54)
            bad("version mismatch");
        if (byte() != 0)
            bad("format mismatch");
        if (take(6) != "\x19\x93\r\n\x1a\n")
            bad("corrupted chunk");
        if (byte() != 4)
            bad("Instruction size mismatch");
        if (byte() != 8)
            bad("lua_Integer size mismatch");
        if (byte() != 8)
            bad("lua_Number size mismatch");
        if (scalar<std::int64_t>() != 0x5678)
            bad("integer format mismatch");
        if (scalar<double>() != 370.5)
            bad("float format mismatch");
        unsigned ups = byte();
        function(kNoParent, 0);
        if (ups != program.functions.front().upvalues.size())
            bad("main upvalue count");
        verify(program, limits);
        return std::move(program);
    }
};
} // namespace ccamr::lua_chunk_detail

namespace ccamr {
inline Program read_binary_chunk(std::string_view bytes, std::string name, Limits limits,
                                 lua_chunk_detail::Refill refill) {
    try {
        return lua_chunk_detail::Reader(bytes, limits, std::move(refill)).read();
    } catch (const Error &error) {
        if (!name.empty()) {
            if (name.front() == '@' || name.front() == '=')
                name.erase(0, 1);
            else if (name.front() == '\x1b')
                name = "binary string";
        }
        throw Error(error.where(), name + ": " + error.what(), ErrorCategory::syntax);
    }
}
inline Program read_binary_chunk(std::string_view bytes, std::string name, Limits limits) {
    return read_binary_chunk(bytes, std::move(name), limits, {});
}
} // namespace ccamr
