#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace libstone::firestone::libbranch {
using BlockID = std::uint32_t;
using Word = std::uint64_t;
struct EdgeID {
    BlockID source{};
    unsigned slot{}; // jump: 0; conditional: true=0, false=1
    bool operator<(const EdgeID& b) const { return std::pair{source,slot}<std::pair{b.source,b.slot}; }
    bool operator==(const EdgeID& b) const { return source==b.source && slot==b.slot; }
};
struct Operand {
    std::string name;
    Word value{};
    static Operand constant(Word w) { return {"",w}; }
    static Operand variable(std::string n) {
        if(n.empty()) throw std::invalid_argument("empty variable");
        return {std::move(n),0};
    }
    bool is_constant() const { return name.empty(); }
};
enum class Op { Copy, Add, Sub, Mul, And, Or, Xor, Equal, LessUnsigned, Select, Counter };
struct Instruction {
    Op op{Op::Copy};
    std::string dest;
    std::array<Operand,3> args{};
    std::size_t counter{};
    static Instruction copy(std::string d, Operand a) { return {Op::Copy,std::move(d),{std::move(a),{},{}},0}; }
    static Instruction binary(Op op, std::string d, Operand a, Operand b) { return {op,std::move(d),{std::move(a),std::move(b),{}},0}; }
    static Instruction select(std::string d, Operand c, Operand a, Operand b) { return {Op::Select,std::move(d),{std::move(c),std::move(a),std::move(b)},0}; }
    static Instruction count(std::size_t index) { return {Op::Counter,"",{},index}; }
    unsigned arity() const {
        switch(op) {
        case Op::Counter: return 0;
        case Op::Copy: return 1;
        case Op::Select: return 3;
        case Op::Add: case Op::Sub: case Op::Mul: case Op::And: case Op::Or:
        case Op::Xor: case Op::Equal: case Op::LessUnsigned: return 2;
        }
        throw std::invalid_argument("unknown opcode");
    }
};
enum class TermKind { Return, Jump, Branch };
enum class Hint { None, LikelyTrue, LikelyFalse };
struct Terminator {
    TermKind kind{TermKind::Return};
    Operand value{}; // return value or branch condition (nonzero=true)
    std::array<BlockID,2> targets{};
    Hint hint{Hint::None};
    static Terminator ret(Operand v=Operand::constant(0)) { return {TermKind::Return,std::move(v),{},Hint::None}; }
    static Terminator jump(BlockID b) { return {TermKind::Jump,{}, {b,0},Hint::None}; }
    static Terminator branch(Operand c, BlockID t, BlockID f, Hint h=Hint::None) {
        return {TermKind::Branch,std::move(c),{t,f},h};
    }
    unsigned degree() const {
        switch(kind) { case TermKind::Return:return 0; case TermKind::Jump:return 1; case TermKind::Branch:return 2; }
        throw std::invalid_argument("unknown terminator");
    }
};
struct Block {
    std::vector<Instruction> instructions;
    Terminator term;
    bool cold_hint{false};
};
struct CFG {
    BlockID entry{};
    std::map<BlockID,Block> blocks;
    std::vector<BlockID> layout; // optional complete permutation
    std::set<std::string> parameters;
    const Block& at(BlockID b) const { return blocks.at(b); }
    Block& at(BlockID b) { return blocks.at(b); }
    BlockID target(EdgeID e) const {
        const auto& t=at(e.source).term;
        if(e.slot>=t.degree()) throw std::out_of_range("edge slot");
        return t.targets[e.slot];
    }
    std::vector<EdgeID> edges() const {
        std::vector<EdgeID> r;
        for(const auto& [id,b]:blocks) for(unsigned i=0;i<b.term.degree();++i) r.push_back({id,i});
        return r;
    }
    std::map<BlockID,std::vector<EdgeID>> predecessors() const {
        std::map<BlockID,std::vector<EdgeID>> p;
        for(const auto& [id,b]:blocks) p[id];
        for(auto e:edges()) p.at(target(e)).push_back(e);
        return p;
    }
    std::set<BlockID> reachable() const {
        std::set<BlockID> seen{entry};
        std::vector<BlockID> pending{entry};
        while(!pending.empty()) {
            auto id=pending.back(); pending.pop_back();
            const auto& t=at(id).term;
            for(unsigned s=0;s<t.degree();++s) if(seen.insert(t.targets[s]).second) pending.push_back(t.targets[s]);
        }
        return seen;
    }
    void validate() const {
        if(!blocks.count(entry)) throw std::invalid_argument("missing entry");
        if(parameters.count("")) throw std::invalid_argument("empty parameter");
        for(const auto& [id,b]:blocks) {
            for(unsigned s=0;s<b.term.degree();++s)
                if(!blocks.count(b.term.targets[s])) throw std::invalid_argument("missing edge target");
            for(const auto& i:b.instructions) {
                (void)i.arity();
                if((i.op==Op::Counter)!=i.dest.empty()) throw std::invalid_argument("invalid instruction destination");
            }
        }
        if(!layout.empty()) {
            std::set<BlockID> ids(layout.begin(),layout.end());
            if(ids.size()!=blocks.size() || layout.size()!=blocks.size() || layout.front()!=entry)
                throw std::invalid_argument("invalid layout");
            for(auto id:ids) if(!blocks.count(id)) throw std::invalid_argument("unknown layout block");
        }
    }
    BlockID fresh_block() const {
        if(blocks.empty()) return 0;
        if(blocks.rbegin()->first!=std::numeric_limits<BlockID>::max()) return blocks.rbegin()->first+1;
        BlockID n=0;
        for(const auto& [id,b]:blocks) { if(id!=n) return n; if(n==std::numeric_limits<BlockID>::max()) break; ++n; }
        throw std::overflow_error("block ID space exhausted");
    }
    void erase_unreachable() {
        auto r=reachable();
        for(auto it=blocks.begin();it!=blocks.end();) {
            if(!r.count(it->first)) it=blocks.erase(it); else ++it;
        }
        layout.erase(std::remove_if(layout.begin(),layout.end(),[&](BlockID id){return !r.count(id);}),layout.end());
    }
    // Deterministic FNV-1a structural fingerprint; layout is intentionally ignored.
    // Not cryptographic and not a substitute for application-level build identity.
    Word fingerprint() const {
        Word h=14695981039346656037ull;
        auto number=[&](Word n){for(unsigned k=0;k<8;++k){h^=(n>>(8*k))&255;h*=1099511628211ull;}};
        auto string=[&](const std::string& s){number(s.size());for(unsigned char c:s){h^=c;h*=1099511628211ull;}};
        auto operand=[&](const Operand& o){string(o.name);number(o.is_constant()?o.value:0);};
        number(entry);number(parameters.size()); for(const auto& p:parameters) string(p);
        number(blocks.size());
        for(const auto& [id,b]:blocks) {
            number(id);number(b.cold_hint);number(b.instructions.size());
            for(const auto& i:b.instructions) {
                number(static_cast<Word>(i.op));string(i.dest);
                for(unsigned j=0;j<i.arity();++j) operand(i.args[j]);
                if(i.op==Op::Counter) number(i.counter);
            }
            number(static_cast<Word>(b.term.kind)); number(static_cast<Word>(b.term.hint));
            if(b.term.kind!=TermKind::Jump) operand(b.term.value);
            for(unsigned j=0;j<b.term.degree();++j) number(b.term.targets[j]);
        }
        return h;
    }
};
inline Word checked_add(Word a,Word b) {
    if(b>std::numeric_limits<Word>::max()-a) throw std::overflow_error("profile counter overflow");
    return a+b;
}
struct Profile {
    Word fingerprint{};
    std::map<EdgeID,Word> counts;
    void validate(const CFG& cfg) const {
        cfg.validate();
        if(fingerprint!=cfg.fingerprint()) throw std::invalid_argument("profile CFG fingerprint mismatch");
        auto edges=cfg.edges();
        if(counts.size()!=edges.size()) throw std::invalid_argument("incomplete edge profile");
        for(auto e:edges) if(!counts.count(e)) throw std::invalid_argument("unknown or missing profile edge");
    }
};
} // namespace libstone::firestone::libbranch
