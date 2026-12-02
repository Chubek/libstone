#pragma once
#include "bytecode.hpp"
#include <bitset>

namespace ccamr::lua_dump_detail {

/// Serialize a verified function and its lexical descendants in the native
/// PUC Lua 5.4 chunk format (32-bit instructions, int64 and double).
class Writer {
    const Program& program;
    bool strip;
    std::string bytes;
    std::vector<std::vector<unsigned>> children;
    std::vector<unsigned> child_index;

    [[noreturn]] static void reject(const char* detail) {
        throw Error({}, std::string("unable to dump given function: ") + detail);
    }
    void byte(unsigned v) {
        if (v > 255)
            reject("byte operand out of range");
        bytes.push_back(static_cast<char>(v));
    }
    template <class T> void scalar(T v) { bytes.append(reinterpret_cast<const char*>(&v), sizeof(v)); }
    void count(std::size_t n) {
        if (n > 0x7fffffffu)
            reject("chunk size out of range");
        char buf[5];
        unsigned i = sizeof(buf);
        buf[--i] = static_cast<char>(128 | (n & 127));
        while ((n >>= 7) != 0)
            buf[--i] = static_cast<char>(n & 127);
        bytes.append(buf + i, sizeof(buf) - i);
    }
    void text(const std::string& s) {
        count(s.size() + 1);
        bytes += s;
    }
    void constant(const Value& v) {
        if (v.is_nil())
            byte(0);
        else if (auto b = v.as_boolean())
            byte(*b ? 17 : 1);
        else if (auto i = v.as_integer()) {
            byte(3);
            scalar(*i);
        } else if (auto f = v.as_float()) {
            byte(19);
            scalar(*f);
        } else if (auto s = v.as_string()) {
            byte(s->size() <= 40 ? 4 : 20);
            text(*s);
        } else
            reject("non-literal constant");
    }
    using Registers = std::bitset<256>;
    struct Flow {
        bool reached = false;
        Registers private_tables; // definitely fresh, with no escaping references
        Registers numeric;        // bases of prepared, intact numeric-for triples
        Registers open_captures;
        Registers closing; // possibly pending to-be-closed slots
    };
    std::vector<Flow> analyze(const Prototype& p) {
        std::vector<Flow> entry(p.code.size());
        std::vector<bool> branch_target(p.code.size());
        auto target = [&](unsigned dest) {
            if (dest < p.code.size())
                branch_target[dest] = true;
        };
        for (const auto& op : p.code) {
            if (op.op == CCAMR_OP_JMP)
                target(op.a);
            if (op.op == CCAMR_OP_BRANCH) {
                target(op.b);
                target(op.c);
            }
        }
        entry[0].reached = true;
        std::vector<std::size_t> work{0};
        std::vector<unsigned> reads, writes;
        while (!work.empty()) {
            auto pc = work.back();
            work.pop_back();
            Flow state = entry[pc];
            const auto& in = p.code[pc];
            reads.clear();
            writes.clear();
            bytecode_detail::collect_slot_access(in, reads, writes, p.num_slots);
            for (auto r : reads)
                state.private_tables.reset(r);
            if (is_open_count(in.aux) &&
                (in.op == CCAMR_OP_CALL || in.op == CCAMR_OP_METHOD || in.op == CCAMR_OP_SETLIST))
                state.private_tables &= ~(Registers().set() << in.b);
            for (auto r : writes) {
                state.private_tables.reset(r);
                for (unsigned d = 0; d < 3 && d <= r; ++d)
                    state.numeric.reset(r - d);
            }
            switch (in.op) {
            case CCAMR_OP_CLOSURE:
                for (const auto& up : program.functions.at(in.b).upvalues)
                    if (up.source == UpvalueSource::parent_slot) {
                        state.private_tables.reset(up.index);
                        state.open_captures.set(up.index);
                        for (unsigned d = 0; d < 3 && d <= up.index; ++d)
                            state.numeric.reset(up.index - d);
                    }
                break;
            case CCAMR_OP_FORLOOP:
                state.numeric.set(in.b, entry[pc].numeric[in.b]);
                break;
            case CCAMR_OP_NEWTABLE:
                state.private_tables.set(in.a, !state.open_captures[in.a]);
                break;
            case CCAMR_OP_SETFIELDRAW:
            case CCAMR_OP_SETINDEXRAW:
            case CCAMR_OP_SETTABLERAW:
                // The receiver itself does not escape through this store.
                state.private_tables.set(in.a, entry[pc].private_tables[in.a] && in.a != in.c &&
                                                   (in.op != CCAMR_OP_SETTABLERAW || in.a != in.b));
                break;
            case CCAMR_OP_TBC:
                if ((state.closing >> in.a).any())
                    reject("unordered to-be-closed registers");
                state.closing.set(in.a);
                break;
            case CCAMR_OP_CLOSE:
                state.closing &= ~(Registers().set() << in.a);
                state.open_captures &= ~(Registers().set() << in.a);
                break;
            case CCAMR_OP_TAILCALL:
                if (state.closing.any())
                    reject("tail call with pending close");
                break;
            default:
                break;
            }
            auto merge = [&](std::size_t next) {
                auto& dest = entry.at(next);
                auto tables =
                    dest.reached ? dest.private_tables & state.private_tables : state.private_tables;
                auto closing = dest.closing | state.closing;
                auto captures = dest.open_captures | state.open_captures;
                auto numeric = dest.reached ? dest.numeric & state.numeric : state.numeric;
                if (!dest.reached || tables != dest.private_tables || closing != dest.closing ||
                    captures != dest.open_captures || numeric != dest.numeric) {
                    dest = {true, tables, numeric, captures, closing};
                    work.push_back(next);
                }
            };
            if (in.op == CCAMR_OP_JMP)
                merge(in.a);
            else if (in.op == CCAMR_OP_BRANCH) {
                merge(in.c);
                if (pc && !branch_target[pc]) {
                    const auto& prep = p.code[pc - 1];
                    if (prep.op == CCAMR_OP_FORPREP && prep.a == in.a &&
                        (prep.a < prep.b || prep.a >= prep.b + 3))
                        state.numeric.set(prep.b);
                }
                merge(in.b);
            } else if (!bytecode_detail::opcode_is_terminator(in.op))
                merge(pc + 1);
        }
        return entry;
    }
    void function(unsigned id, unsigned depth) {
        if (depth > 200)
            reject("prototype nesting limit");
        const auto& p = program.functions.at(id);
        unsigned stack = std::max(2u, p.num_slots);
        if (stack > 255)
            reject("function needs too many registers");
        const auto flow = analyze(p);
        std::vector<unsigned> call_base(p.code.size(), kOpen);
        std::vector<std::uint32_t> words;
        std::vector<std::size_t> lines, positions;
        std::vector<std::pair<std::size_t, unsigned>> jumps;
        std::size_t line = p.spans.front().begin.line;
        auto word = [&](std::uint32_t w) {
            words.push_back(w);
            if (!strip)
                lines.push_back(line);
        };
        auto abc = [&](unsigned op, unsigned a, unsigned b = 0, unsigned c = 0, unsigned k = 0) {
            if ((a | b | c) > 255)
                reject("operand exceeds Lua register format");
            word(op | a << 7 | k << 15 | b << 16 | c << 24);
        };
        auto abx = [&](unsigned op, unsigned a, unsigned bx) {
            if (a > 255 || bx > 131071)
                reject("operand exceeds Lua ABx format");
            word(op | a << 7 | bx << 15);
        };
        auto scratch = [&](unsigned size) {
            if (size > 255 || p.num_slots > 255 - size)
                reject("function needs too many registers");
            stack = std::max(stack, p.num_slots + size);
            return p.num_slots;
        };
        auto method_lookup = [&](unsigned dest, unsigned object, unsigned key) {
            if (key < 256) abc(20, dest, object, key, 1);  // SELF, constant key
            else {
                abx(3, dest, key);
                abc(20, dest, object, dest);
            }
        };
        auto jump = [&](unsigned target) {
            jumps.emplace_back(words.size(), target);
            word(56);
        };
        if (p.vararg)
            abc(81, p.num_params);
        for (std::size_t pc = 0; pc < p.code.size(); ++pc) {
            positions.push_back(words.size());
            if (!flow[pc].reached)
                continue;
            line = p.spans[pc].begin.line;
            const auto& in = p.code[pc];
            const unsigned a = in.a, b = in.b, c = in.c;
            auto open_output = [](const Instruction& op) {
                return (op.op == CCAMR_OP_CALL && is_open_count(op.c)) ||
                       (op.op == CCAMR_OP_VARARG && is_open_count(op.b));
            };
            // Lua uses the stack top to transport an open list. Place each
            // consumer's fixed prefix before its producer runs; there must be
            // no MOVE between an open producer and the consuming instruction.
            if (open_output(in) && call_base[pc] == kOpen) {
                std::vector<std::size_t> chain{pc};
                auto next = pc;
                do {
                    do {
                        ++next;
                    } while (next < p.code.size() && p.code[next].op == CCAMR_OP_SAFEPOINT);
                    if (next >= p.code.size())
                        reject("unterminated open list");
                    chain.push_back(next);
                } while (open_output(p.code[next]));
                unsigned base = p.num_slots;
                for (std::size_t j = chain.size() - 1; j > 0; --j) {
                    const auto& consumer = p.code[chain[j]];
                    call_base[chain[j]] = base;
                    unsigned first = consumer.b;
                    if (consumer.op == CCAMR_OP_RETURN)
                        first = consumer.a;
                    else if (consumer.op == CCAMR_OP_SETLIST) {
                        if (flow[pc].open_captures[consumer.a])
                            reject("captured constructor register");
                        abc(0, base++, consumer.a);
                    } else if (consumer.op != CCAMR_OP_CALL && consumer.op != CCAMR_OP_TAILCALL)
                        reject("unsupported open list consumer");
                    auto end = p.code[chain[j - 1]].a;
                    if (end < first)
                        reject("incompatible open list prefix");
                    for (auto r = first; r < end; ++r) {
                        if (flow[pc].open_captures[r])
                            reject("captured open list prefix");
                        abc(0, base++, r);
                    }
                }
                scratch(base - p.num_slots + 1);
                call_base[pc] = base;
            }
            unsigned planned = call_base[pc];
            switch (in.op) {
            case CCAMR_OP_SAFEPOINT:
            case CCAMR_OP_NOP:
                break;
            case CCAMR_OP_LOADK:
                abx(3, a, b);
                break;
            case CCAMR_OP_LOADNIL:
                abc(8, a);
                break;
            case CCAMR_OP_LOADBOOL:
                abc(b ? 7 : 5, a);
                break;
            case CCAMR_OP_MOVE:
                abc(0, a, b);
                break;
            case CCAMR_OP_GETUPVAL:
                abc(9, a, b);
                break;
            case CCAMR_OP_SETUPVAL:
                abc(10, b, a);
                break;
            case CCAMR_OP_VARARG:
                abc(80, is_open_count(b) ? planned : a, 0, b + 1);
                break;
            case CCAMR_OP_RETURN:
                abc(70, is_open_count(b) ? planned : (b ? a : 0), b + 1, p.vararg ? p.num_params + 1 : 0, 1);
                break;
            case CCAMR_OP_TAILCALL:
                abc(69, is_open_count(in.aux) ? planned : b, in.aux + 1, p.vararg ? p.num_params + 1 : 0, 1);
                abc(70, is_open_count(in.aux) ? planned : b, 0, p.vararg ? p.num_params + 1 : 0, 1);
                break;
            case CCAMR_OP_CALL: {
                // Lua callees may overwrite all registers above their base.
                unsigned base = planned == kOpen ? p.num_slots : planned;
                unsigned results = is_open_count(c) ? 1 : c;
                unsigned inputs = is_open_count(in.aux) ? 1 : in.aux + 1;
                scratch(base - p.num_slots + std::max(inputs, results));
                if (!is_open_count(in.aux))
                    for (unsigned i = 0; i < inputs; ++i)
                        abc(0, base + i, b + i);
                abc(68, base, in.aux + 1, c + 1);
                for (unsigned i = 0; !is_open_count(c) && i < c; ++i)
                    abc(0, a + i, base + i);
                break;
            }
            case CCAMR_OP_METHOD: {
                if (is_open_count(c) || is_open_count(in.aux))
                    reject("open method call");
                unsigned base = scratch(std::max(c, in.aux + 2));
                method_lookup(base, b, in.d);
                for (unsigned i = 0; i < in.aux; ++i)
                    abc(0, base + 2 + i, b + 1 + i);
                abc(68, base, in.aux + 2, c + 1);
                for (unsigned i = 0; i < c; ++i)
                    abc(0, a + i, base + i);
                break;
            }
            case CCAMR_OP_FORPREP:
            case CCAMR_OP_FORLOOP: {
                unsigned base = scratch(4);
                if ((a >= b && a < b + 3) || flow[pc].open_captures[b] || flow[pc].open_captures[b + 1] ||
                    flow[pc].open_captures[b + 2])
                    reject("aliased numeric-for control variables");
                for (unsigned i = 0; i < 3; ++i)
                    abc(0, base + i, b + i);
                abc(5, a); // false on exhaustion
                auto relative_jump = [&](unsigned n) { word(56 | (0xffffffu + n) << 7); };
                if (in.op == CCAMR_OP_FORPREP) {
                    abx(74, base, 0); // skip the next JMP on exhaustion
                    relative_jump(1);
                } else {
                    if (!flow[pc].numeric[b])
                        reject("unprepared numeric-for control registers");
                    relative_jump(1);
                    relative_jump(2);
                    abx(73, base, 2);
                }
                relative_jump(4);
                for (unsigned i = 0; i < 3; ++i)
                    abc(0, b + i, base + i);
                abc(7, a);
                break;
            }
            case CCAMR_OP_CLOSURE: {
                // Lua's allocation GC checks mark through the destination register.
                unsigned top = scratch(1);
                if (program.functions.at(b).parent != id)
                    reject("non-lexical closure");
                abx(79, top, child_index.at(b));
                abc(0, a, top);
                break;
            }
            case CCAMR_OP_TBC:
                abc(55, a);
                break;
            case CCAMR_OP_CLOSE:
                abc(54, a);
                break;
            case CCAMR_OP_ADD:
            case CCAMR_OP_SUB:
            case CCAMR_OP_MUL:
            case CCAMR_OP_DIV:
            case CCAMR_OP_IDIV:
            case CCAMR_OP_MOD:
            case CCAMR_OP_POW: {
                constexpr unsigned events[] = {6, 7, 8, 11, 12, 9, 10};
                unsigned event = events[in.op - CCAMR_OP_ADD];
                abc(28 + event, a, b, c);
                abc(46, b, c, event);
                break;
            }
            case CCAMR_OP_BAND:
            case CCAMR_OP_BOR:
            case CCAMR_OP_BXOR:
            case CCAMR_OP_SHL:
            case CCAMR_OP_SHR: {
                unsigned event = 13 + static_cast<unsigned>(in.op - CCAMR_OP_BAND);
                abc(28 + event, a, b, c);
                abc(46, b, c, event);
                break;
            }
            case CCAMR_OP_UNM:
                abc(49, a, b);
                break;
            case CCAMR_OP_BNOT:
                abc(50, a, b);
                break;
            case CCAMR_OP_NOT:
                abc(51, a, b);
                break;
            case CCAMR_OP_LEN:
                abc(52, a, b);
                break;
            case CCAMR_OP_CONCAT: {
                unsigned t = scratch(2);
                abc(0, t, b);
                abc(0, t + 1, c);
                abc(53, t, 2);
                abc(0, a, t);
                break;
            }
            case CCAMR_OP_NEWTABLE: {
                unsigned top = scratch(1);
                abc(19, top);
                word(82);
                abc(0, a, top);
                break;
            }
            case CCAMR_OP_GETTABLE:
                abc(12, a, b, c);
                break;
            case CCAMR_OP_SETTABLERAW:
                if (!flow[pc].private_tables[a])
                    reject("raw store outside constructor");
                [[fallthrough]];
            case CCAMR_OP_SETTABLE:
                abc(16, a, b, c);
                break;
            case CCAMR_OP_GETFIELD:
            case CCAMR_OP_GETINDEX: {
                if (in.op == CCAMR_OP_GETFIELD && b == a + 1 && p.constants[c].is_string()) {
                    const auto diag = std::lower_bound(p.operand_diagnostics.begin(), p.operand_diagnostics.end(), pc,
                        [](const OperandDiagnostic& d, std::size_t position) { return d.pc < position; });
                    if (diag != p.operand_diagnostics.end() && diag->pc == pc &&
                        diag->names.second.kind == diagnostic_detail::NameKind::method) {
                        method_lookup(a, b, c);
                        break;
                    }
                }
                unsigned t = scratch(1);
                abx(3, t, c);
                abc(12, a, b, t);
                break;
            }
            case CCAMR_OP_SETLIST: {
                if (!flow[pc].private_tables[a])
                    reject("list store outside constructor");
                auto base = planned;
                if (!is_open_count(in.aux)) {
                    if (!in.aux)
                        break;
                    base = scratch(in.aux + 1);
                    abc(0, base, a);
                    for (unsigned i = 0; i < in.aux; ++i)
                        abc(0, base + i + 1, b + i);
                }
                unsigned offset = c ? c - 1 : 0;
                abc(78, base, is_open_count(in.aux) ? 0 : in.aux, offset & 255, offset > 255);
                if (offset > 255)
                    word(82 | (offset >> 8) << 7);
                break;
            }
            case CCAMR_OP_SETFIELDRAW:
            case CCAMR_OP_SETINDEXRAW:
                if (!flow[pc].private_tables[a])
                    reject("raw store outside constructor");
                [[fallthrough]];
            case CCAMR_OP_SETFIELD:
            case CCAMR_OP_SETINDEX: {
                unsigned t = scratch(1);
                abx(3, t, b);
                abc(16, a, t, c);
                break;
            }
            case CCAMR_OP_BRANCH:
                abc(66, a, 0, 0, 1);
                jump(b);
                jump(c);
                break;
            case CCAMR_OP_JMP:
                jump(a);
                break;
            case CCAMR_OP_EQ:
            case CCAMR_OP_NE:
            case CCAMR_OP_LT:
            case CCAMR_OP_LE:
            case CCAMR_OP_GT:
            case CCAMR_OP_GE: {
                constexpr unsigned comparisons[] = {57, 57, 58, 59, 58, 59};
                bool swap = in.op == CCAMR_OP_GT || in.op == CCAMR_OP_GE;
                abc(comparisons[in.op - CCAMR_OP_EQ], swap ? c : b, swap ? b : c, 0, in.op != CCAMR_OP_NE);
                word(56u | (0xffffffu + 1u) << 7); // jump over LFALSESKIP to LOADTRUE
                abc(6, a);
                abc(7, a);
                break;
            }
            default:
                reject("unsupported CCAMR instruction");
            }
        }
        for (auto fixup : jumps) {
            auto delta = static_cast<std::int64_t>(positions.at(fixup.second)) -
                         static_cast<std::int64_t>(fixup.first + 1);
            if (delta < -0xffffff || delta > 0x1000000)
                reject("jump distance out of range");
            words[fixup.first] |= static_cast<std::uint32_t>(delta + 0xffffff) << 7;
        }
        if (strip || depth)
            count(0);
        else
            text(program.source_name);
        // Lua's header lines: the `function` keyword of a nested prototype, or 0
        // for the main chunk. Instruction spans cover only the body, so the
        // prototype's own definition span is the truthful source.
        count(id == program.main ? 0 : p.definition_span.begin.line);
        count(id == program.main ? 0 : p.definition_span.end.line);
        byte(p.num_params);
        byte(p.vararg);
        byte(stack);
        count(words.size());
        for (auto w : words)
            scalar(w);
        count(p.constants.size());
        for (const auto& v : p.constants)
            constant(v);
        if (p.upvalues.size() > 255)
            reject("too many upvalues");
        count(p.upvalues.size());
        for (const auto& u : p.upvalues) {
            byte(u.source == UpvalueSource::parent_slot);
            byte(u.index);
            byte(0);
        }
        count(children[id].size());
        for (auto child : children[id])
            function(child, depth + 1);
        // Absolute entries preserve source spans even across expanded instructions.
        count(lines.size());
        bytes.append(lines.size(), static_cast<char>(128));
        count(lines.size());
        for (std::size_t pc = 0; pc < lines.size(); ++pc) {
            count(pc);
            count(lines[pc]);
        }
        count(strip ? 0 : p.local_ranges.size());
        if (!strip && !p.local_ranges.empty()) {
            // VARARGPREP precedes the first translated instruction, but locals
            // (including parameters) live at entry must cover that word too.
            positions.front() = 0;
            positions.push_back(words.size());
            for (const auto& local : p.local_ranges) {
                text(local.name);
                count(positions.at(local.start));
                count(positions.at(local.end));
            }
        }
        count(strip ? 0 : p.upvalues.size());
        if (!strip)
            for (const auto& u : p.upvalues)
                text(u.name);
    }

  public:
    Writer(const Program& p, bool stripped)
        : program(p), strip(stripped), children(p.functions.size()), child_index(p.functions.size()) {
        for (unsigned i = 0; i < p.functions.size(); ++i)
            if (p.functions[i].parent != kNoParent) {
                auto& siblings = children.at(p.functions[i].parent);
                child_index[i] = static_cast<unsigned>(siblings.size());
                siblings.push_back(i);
            }
    }
    std::string dump(unsigned id) {
        bytes.append("\x1bLua\x54\x00\x19\x93\r\n\x1a\n\x04\x08\x08", 15);
        scalar(std::int64_t{0x5678});
        scalar(370.5);
        byte(static_cast<unsigned>(program.functions.at(id).upvalues.size()));
        function(id, 0);
        return std::move(bytes);
    }
};
} // namespace ccamr::lua_dump_detail
