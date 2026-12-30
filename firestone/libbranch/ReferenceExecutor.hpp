#pragma once
#include "ProfileInstrumentation.hpp"
namespace libstone::firestone::libbranch {
// Tiny executable semantics for the portable CFG and for testing instrumented
// or transformed IR. Not a native backend. All arithmetic is unsigned modulo 2^64.
class ReferenceExecutor {
public:
    static Word run(const CFG& cfg,const std::map<std::string,Word>& inputs,
                    std::vector<Word>* counters=nullptr,std::size_t step_limit=1000000) {
        cfg.validate();
        std::map<std::string,Word> env;
        for(const auto& name:cfg.parameters) env.emplace(name,inputs.at(name));
        auto get=[&](const Operand& o){return o.is_constant()?o.value:env.at(o.name);};
        auto id=cfg.entry;
        for(std::size_t step=0;step<step_limit;++step) {
            const auto& b=cfg.at(id);
            for(const auto& i:b.instructions) {
                if(i.op==Op::Counter) {
                    if(!counters) throw std::invalid_argument("counter instruction requires counter storage");
                    ProfileInstrumentation::hit(*counters,i.counter);continue;
                }
                auto a=get(i.args[0]);
                auto z=i.arity()>1?get(i.args[1]):0;
                Word v{};
                switch(i.op) {
                case Op::Copy:v=a;break;
                case Op::Add:v=a+z;break;
                case Op::Sub:v=a-z;break;
                case Op::Mul:v=a*z;break;
                case Op::And:v=a&z;break;
                case Op::Or:v=a|z;break;
                case Op::Xor:v=a^z;break;
                case Op::Equal:v=a==z;break;
                case Op::LessUnsigned:v=a<z;break;
                case Op::Select:{auto other=get(i.args[2]);v=a?z:other;break;}
                case Op::Counter:break;
                }
                env[i.dest]=v;
            }
            if(b.term.kind==TermKind::Return) return get(b.term.value);
            id=b.term.targets[b.term.kind==TermKind::Branch&&!get(b.term.value)?1:0];
        }
        throw std::runtime_error("reference execution step limit exceeded");
    }
};
} // namespace
