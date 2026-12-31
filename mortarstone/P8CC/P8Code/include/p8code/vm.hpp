#pragma once
#include "verify.hpp"
#include <utility>
#include <memory>
#include <deque>
#include <new>
namespace p8code {
struct Channel;
struct Value {
    Id type=none;
    Word bits=0;
    Id variant=none;
    Flavor flavor=Flavor::value;
    Id place=none;
    Word offset=0, length=0;
    Id token=none; Flavor previous=Flavor::value;
    unsigned depth=1;
    std::vector<Value> fields;
    std::shared_ptr<Channel> channel;
    bool sender=false;
    Word deadline=0;
    void release() noexcept;
    Value()=default;
    Value(Id t,Word b=0):type(t),bits(b){}
    Value(const Value&)=delete;
    Value& operator=(const Value&)=delete;
    Value(Value&&) noexcept=default;
    Value& operator=(Value&& other) noexcept {
        if(this!=&other) {this->~Value();new(this) Value(std::move(other));}return *this;
    }
    ~Value(){release();}
};
struct Channel {
    std::size_t capacity=0,senders=1;
    bool receiver=true;
    std::deque<Value> queue;
};
inline void Value::release() noexcept {
    if(channel) {
        if(sender)--channel->senders;
        else {channel->receiver=false;channel->queue.clear();}
        channel.reset();
    }
}
struct Limits {
    std::uint64_t fuel=100000;
    std::uint64_t constructed_fields=100000; // cumulative, including empty aggregate allocation
    unsigned call_depth=64;
    unsigned value_depth=128;
};
struct Execution { std::vector<Value> results; std::uint64_t steps=0, virtual_time=0; };
class Interpreter {
    const Module& m_;
    Limits limits_;
    std::uint64_t steps_=0, fields_=0, virtual_time_=0;
    struct Suspension {
        Id function=none, block=0;
        std::vector<std::optional<Value>> local;
        std::vector<Value> stack;
        std::optional<Value> pending;
        bool started=false, done=false;
    };
    std::vector<Value> execute(Id function,std::vector<Value> arguments,
                               std::vector<Value> captures,unsigned depth,std::vector<Value>* retained=nullptr,Suspension* suspended=nullptr) {
        require(depth<=limits_.call_depth,"call depth exhausted");
        using O=Opcode;
        for(;;) {
            const auto& f=m_.functions[function];const auto& sig=m_.signatures[f.signature];
            const auto fl=layout(m_,f);const auto& frame=fl.types;
            std::vector<std::optional<Value>> local(frame.size());
            std::size_t next=0;
            std::vector<Value> s;
            if(suspended&&suspended->started) {
                local=std::move(suspended->local);s=std::move(suspended->stack);
            } else {
                for(auto& x:arguments)local[next++].emplace(std::move(x));
                for(auto& x:captures)local[next++].emplace(std::move(x));
                if(suspended)suspended->started=true;
            }
            auto pop=[&](){auto x=std::move(s.back());s.pop_back();return x;};
            auto push=[&](Value x){s.push_back(std::move(x));};
            auto take=[&](Id l){auto x=std::move(*local[l]);local[l].reset();return x;};
            auto copy=[&](const Value& x){
                // Only scalars and explicit shared loan tokens are duplicated.
                require(x.fields.empty(),"internal non-Copy value");
                Value y(x.type,x.bits);y.flavor=x.flavor;y.place=x.place;y.variant=x.variant;y.offset=x.offset;y.length=x.length;y.token=x.token;y.previous=x.previous;return y;
            };
            auto pop_many=[&](std::size_t n) {
                std::vector<Value> v(n);for(std::size_t k=n;k>0;--k)v[k-1]=pop();return v;
            };
            auto extend=[&](std::vector<Value> v){for(auto& x:v)push(std::move(x));};
            auto pack=[&](Id t,std::vector<Value> v,Id tag=none){
                require(fields_<=limits_.constructed_fields &&
                        v.size()+1<=limits_.constructed_fields-fields_,"aggregate allocation budget exhausted");
                fields_+=v.size()+1;
                Value x(t);x.variant=tag;
                for(const auto& y:v)x.depth=std::max(x.depth,y.depth+1);
                require(x.depth<=limits_.value_depth,"value nesting budget exhausted");
                x.fields=std::move(v);return x;
            };
            Id block=suspended?suspended->block:0;std::size_t pc=0;bool tail=false;
            auto jump=[&](Id b){block=b;pc=0;};
            while(!tail) {
                require(steps_<limits_.fuel,"instruction fuel exhausted");++steps_;
                const auto& i=f.blocks[block].code[pc++];
                auto a=[&](){return arg(i,0);};auto b=[&](){return arg(i,1);};
                auto cap=[&](){return static_cast<Id>(sig.params.size()+a());};
                auto binary=[&](O op,Id selector=0) {
                    auto y=pop(),x=pop();push(Value(op==O::CMP?boolean:a(),evaluate(op,m_.types[a()],x.bits,y.bits,selector)));
                };
                auto unary=[&](O op,Id selector=0) {auto x=pop();
                    push(Value(a(),evaluate(op,m_.types[a()],x.bits,0,selector)));};
                switch(i.op) {
                case O::NOP:case O::SAFEPOINT:break;
                case O::TRAP:throw Error("explicit trap "+std::to_string(a()));
                case O::STP:case O::RET:case O::A_RET:
                    if(suspended)suspended->done=true;
                    if(retained)for(std::size_t k=0;k<f.captures.size();++k)retained->push_back(take(static_cast<Id>(sig.params.size()+k)));
                    return s;
                case O::LDC:push(Value(a(),m_.constants[b()].bits));break;
                case O::LDI:push(Value(a(),static_cast<Word>(i.args[1])&mask(m_.types[a()].arg)));break;
                case O::DUP:push(copy(s.back()));break;
                case O::SWAP:{auto y=pop(),x=pop();push(std::move(y));push(std::move(x));break;}
                case O::ROT:{auto z=pop(),y=pop(),x=pop();push(std::move(y));push(std::move(z));push(std::move(x));break;}
                case O::POP:case O::DROP:case O::BEND:(void)pop();break;
                case O::LOD:case O::UPLOD:case O::FRAME_LOD:push(copy(*local[i.op==O::LOD?b():i.op==O::FRAME_LOD?a():cap()]));break;
                case O::TAK:case O::UPTAK:case O::FRAME_TAK:push(take(i.op==O::TAK?b():i.op==O::FRAME_TAK?a():cap()));break;
                case O::STR:case O::UPSTR:case O::FRAME_STR:local[i.op==O::STR?b():i.op==O::FRAME_STR?a():cap()].emplace(pop());break;
                case O::REPL:case O::UPREPL:case O::FRAME_REPL:{auto p=i.op==O::REPL?b():i.op==O::FRAME_REPL?a():cap();auto y=pop();push(take(p));local[p].emplace(std::move(y));break;}
                case O::LDA:{Value x(frame[b()]);x.flavor=Flavor::place;x.place=b();push(std::move(x));break;}
                case O::P_LOD:{auto p=pop().place;push(copy(*local[p]));break;}
                case O::P_TAK:push(take(pop().place));break;
                case O::P_STR:case O::P_REPL:{auto y=pop();auto p=pop().place;
                    if(i.op==O::P_REPL)push(take(p));
                    local[p].emplace(std::move(y));break;}
                case O::BRS:case O::BRM:case O::BINIT:{auto x=pop();
                    x.flavor=i.op==O::BRS?Flavor::shared:i.op==O::BRM?Flavor::exclusive:Flavor::builder;push(std::move(x));break;}
                case O::BCLONE:push(copy(s.back()));break;
                case O::RLOD:{auto x=pop();auto y=copy(*local[x.place]);push(std::move(x));push(std::move(y));break;}
                case O::RREPL:{auto y=pop(),x=pop();auto old=take(x.place);local[x.place].emplace(std::move(y));push(std::move(x));push(std::move(old));break;}
                case O::RINIT:{auto y=pop(),x=pop();local[x.place].emplace(std::move(y));x.flavor=Flavor::exclusive;push(std::move(x));break;}
                case O::BREB:{auto parent=pop();auto child=copy(parent);child.flavor=a()?Flavor::ref_child_mut:Flavor::ref_child_shared;
                    parent.previous=parent.flavor;parent.flavor=Flavor::ref_parent;push(std::move(parent));push(std::move(child));break;}
                case O::BJOIN:{(void)pop();auto x=pop();x.flavor=x.previous;x.previous=Flavor::value;push(std::move(x));break;}
                case O::REG_ENTER:break;
                case O::REG_LEAVE:for(Id p=0;p<frame.size();++p)if(fl.region[p]==a())local[p].reset();break;
                case O::ALLOCA:{Value x(a());x.flavor=Flavor::place;x.place=fl.allocation[block][pc-1];push(std::move(x));break;}
                case O::BUF_NEW:{auto n=pop().bits;
                    require(fields_<limits_.constructed_fields&&n<limits_.constructed_fields-fields_&&n<=max_code,"buffer capacity quota");
                    fields_+=n+1;require(fields_<=limits_.constructed_fields,"buffer allocation quota");
                    Value x(find_type(m_,Kind::builder,a()),n);x.fields.reserve(static_cast<std::size_t>(n));push(std::move(x));break;}
                case O::BUF_PUT:{auto v=pop(),x=pop();require(x.fields.size()<x.bits,"buffer builder overflow");
                    x.depth=std::max(x.depth,v.depth+1);require(x.depth<=limits_.value_depth,"value nesting budget exhausted");
                    x.fields.push_back(std::move(v));push(std::move(x));break;}
                case O::BUF_SEAL:{auto x=pop();require(x.fields.size()==x.bits,"buffer not fully initialized");x.type=find_type(m_,Kind::buffer,a());push(std::move(x));break;}
                case O::BUF_BORROW:{auto x=pop();x.type=m_.types[x.type].arg;x.flavor=a()?Flavor::slice_mut:Flavor::slice_shared;
                    x.length=local[x.place]->fields.size();push(std::move(x));break;}
                case O::SLICE_SUB:{auto n=pop().bits,start=pop().bits;auto x=pop();
                    require(start<=x.length&&n<=x.length-start,"slice bounds");x.offset+=start;x.length=n;push(std::move(x));break;}
                case O::SLICE_LEN:{auto n=s.back().length;push(Value(u64,n));break;}
                case O::SLICE_GET:{auto index=pop().bits;auto x=pop();require(index<x.length,"slice index out of bounds");
                    auto y=copy(local[x.place]->fields[static_cast<std::size_t>(x.offset+index)]);push(std::move(x));push(std::move(y));break;}
                case O::SLICE_SPLITMUT:{auto mid=pop().bits;auto x=pop();require(mid<=x.length,"slice split bounds");
                    auto left=copy(x),right=copy(x);left.length=mid;right.offset+=mid;right.length-=mid;
                    x.flavor=Flavor::slice_parent;left.flavor=Flavor::slice_left;right.flavor=Flavor::slice_right;
                    push(std::move(x));push(std::move(left));push(std::move(right));break;}
                case O::SLICE_JOIN:{(void)pop();(void)pop();auto x=pop();x.flavor=Flavor::slice_mut;push(std::move(x));break;}
                case O::SLICE_END:(void)pop();break;
                case O::ADD:case O::SUB:case O::MUL:case O::DIV:case O::SHR:case O::CMP:binary(i.op,b());break;
                case O::REM:case O::BAND:case O::BOR:case O::BXOR:case O::SHL:binary(i.op);break;
                case O::NEG:unary(i.op,b());break;
                case O::BNOT:unary(i.op);break;
                case O::ABS:{auto x=pop();auto t=m_.types[a()];
                    if(t.kind==Kind::sint && (x.bits&(Word{1}<<(t.arg-1)))) x.bits=evaluate(O::NEG,t,x.bits,0,b());
                    push(std::move(x));break;}
                case O::INC:case O::DEC:{auto x=pop();
                    x.bits=evaluate(i.op==O::INC?O::ADD:O::SUB,m_.types[a()],x.bits,1,b());push(std::move(x));break;}
                case O::CONV:{auto x=pop();push(Value(b(),convert(m_.types[a()],m_.types[b()],x.bits,arg(i,2))));break;}
                case O::CHK:{auto x=pop();auto t=m_.types[a()];
                    require(evaluate(O::CMP,t,x.bits,m_.constants[b()].bits,static_cast<Id>(Predicate::ge))&&
                            evaluate(O::CMP,t,x.bits,m_.constants[arg(i,2)].bits,static_cast<Id>(Predicate::le)),"range check failed");
                    push(std::move(x));break;}
                case O::S_NEW:push(Value(a(),0));break;
                case O::S_ADD:case O::S_REMOVE:case O::S_MEM:{
                    auto ordinal=pop().bits;auto set=pop().bits;require(ordinal<64,"set ordinal out of range");Word bit=Word{1}<<ordinal;
                    if(i.op==O::S_MEM)push(Value(boolean,(set&bit)!=0));
                    else push(Value(a(),evaluate(i.op==O::S_ADD?O::BOR:O::BAND,m_.types[u64],set,i.op==O::S_ADD?bit:~bit)));
                    break;}
                case O::S_UNION:case O::S_INTERSECT:case O::S_DIFF:case O::S_SUBSET:{
                    auto y=pop().bits,x=pop().bits;
                    if(i.op==O::S_SUBSET)push(Value(boolean,(x&~y)==0));
                    else push(Value(a(),evaluate(i.op==O::S_UNION?O::BOR:O::BAND,m_.types[u64],x,i.op==O::S_DIFF?~y:y)));
                    break;}
                case O::S_RANGE:{auto end=pop().bits,start=pop().bits;require(start<64&&end<64,"set range out of bounds");
                    Word result=0;if(start<=end)for(auto k=start;k<=end;++k)result|=Word{1}<<k;
                    push(Value(a(),result));break;}
                case O::REC_NEW:push(pack(a(),pop_many(m_.types[a()].variants[0].size())));break;
                case O::ADT_NEW:push(pack(a(),pop_many(m_.types[a()].variants[b()].size()),b()));break;
                case O::REC_UNPACK:case O::ADT_UNPACK:{auto x=pop();extend(std::move(x.fields));}break;
                case O::ADT_TAG:push(Value(u32,s.back().variant));break;
                case O::ADT_SWITCH:jump(f.case_tables[b()][s.back().variant]);break;
                case O::UJP:jump(a());break;
                case O::FJP:jump(pop().bits?b():a());break;
                case O::XJP:{auto n=pop().bits;const auto& tab=f.case_tables[a()];
                    jump(n<tab.size()-1?tab[static_cast<std::size_t>(n)]:tab.back());break;}
                case O::TIMER_NEW:{auto time=pop().bits;Value timer(find_type(m_,Kind::future,unit_type(m_)),none);
                    timer.deadline=time;push(std::move(timer));break;}
                case O::CHAN_NEW:{auto cap=pop().bits;require(cap<=max_code&&fields_<limits_.constructed_fields&&
                    cap<limits_.constructed_fields-fields_,"channel capacity budget");fields_+=cap+1;
                    auto ch=std::make_shared<Channel>();ch->capacity=static_cast<std::size_t>(cap);
                    Value tx(find_type(m_,Kind::tx,a())),rx(find_type(m_,Kind::rx,a()));
                    tx.channel=ch;tx.sender=true;rx.channel=std::move(ch);push(std::move(tx));push(std::move(rx));break;}
                case O::CHAN_CLONE_TX:{auto& tx=s.back();require(tx.channel->senders<std::numeric_limits<std::size_t>::max(),"sender limit");
                    Value x(tx.type);x.channel=tx.channel;x.sender=true;++x.channel->senders;push(std::move(x));break;}
                case O::CHAN_TRY_SEND:{auto payload=pop(),tx=pop();auto& ch=*tx.channel;Id tag=0;std::vector<Value> ret;
                    auto type=send_status(m_,m_.types[tx.type].arg);
                    if(!ch.receiver)tag=2;else if(ch.queue.size()>=ch.capacity)tag=1;
                    if(tag)ret.push_back(std::move(payload));else ch.queue.push_back(std::move(payload));
                    push(std::move(tx));push(pack(type,std::move(ret),tag));break;}
                case O::CHAN_TRY_RECV:{auto rx=pop();auto& ch=*rx.channel;Id tag=0;std::vector<Value> ret;
                    auto type=recv_status(m_,m_.types[rx.type].arg);
                    if(!ch.queue.empty()){ret.push_back(std::move(ch.queue.front()));ch.queue.pop_front();}
                    else tag=ch.senders?1:2;
                    push(std::move(rx));push(pack(type,std::move(ret),tag));break;}
                case O::CHAN_CLOSE_TX:case O::CHAN_CLOSE_RX:(void)pop();break;
                case O::A_NEW:{const auto& callee=m_.functions[a()];const auto& cs=m_.signatures[callee.signature];
                    auto future=pack(find_type(m_,Kind::future,cs.results[0]),pop_many(cs.params.size()));future.bits=a();push(std::move(future));break;}
                case O::AWAIT:case O::TASK_YIELD:{
                    require(suspended,"suspension outside scheduler");
                    if(i.op==O::AWAIT){suspended->pending.emplace(pop());suspended->block=b();}
                    else suspended->block=f.resumes[a()].ready;
                    suspended->local=std::move(local);suspended->stack=std::move(s);return {};}
                case O::CAL:{const auto& callee=m_.functions[a()];
                    auto av=pop_many(m_.signatures[callee.signature].params.size());
                    extend(execute(a(),std::move(av),{},depth+1));break;}
                case O::TAL:{const auto& callee=m_.functions[a()];
                    arguments=pop_many(m_.signatures[callee.signature].params.size());
                    captures.clear();function=a();tail=true;break;}
                case O::BOX:{std::vector<Value> v;v.push_back(pop());push(pack(find_type(m_,Kind::own,a()),std::move(v)));break;}
                case O::UNBOX:{auto x=pop();push(std::move(x.fields[0]));break;}
                case O::CLNEW_HEAP:push(pack(find_type(m_,closure_mode(arg(i,2)),b()),pop_many(m_.functions[b()].captures.size())));break;
                case O::CALC_O:{auto av=pop_many(m_.signatures[a()].params.size());auto closure=pop();
                    extend(execute(m_.types[closure.type].arg,std::move(av),std::move(closure.fields),depth+1));break;}
                case O::CALC_S:case O::CALC_M:{
                    auto av=pop_many(m_.signatures[a()].params.size());auto loan=pop();auto& c=*local[loan.place];
                    auto captures_in=std::move(c.fields);c.fields.clear();
                    auto r=execute(m_.types[c.type].arg,std::move(av),std::move(captures_in),depth+1,&c.fields);
                    c.depth=1;for(const auto& v:c.fields)c.depth=std::max(c.depth,v.depth+1);
                    require(c.depth<=limits_.value_depth,"closure nesting budget exhausted");
                    push(std::move(loan));extend(std::move(r));break;}
                default:throw Error("unimplemented runtime operation");
                }
            }
        }
    }
public:
    explicit Interpreter(const Module& m,Limits l={}):m_(m),limits_(l) {
        require(l.call_depth>0&&l.call_depth<=128&&l.value_depth>0&&l.value_depth<=128,"invalid machine limits");
    }
    Execution run(const std::vector<Word>& args={}) {
        // Verify every invocation, not merely a producer's assertion of verification.
        verify(m_);steps_=fields_=virtual_time_=0;
        const auto& sig=m_.signatures[m_.functions[m_.entry].signature];
        require(args.size()==sig.params.size(),"entry argument count");
        std::vector<Value> v;
        for(std::size_t i=0;i<args.size();++i) {
            auto t=m_.types[sig.params[i]];
            require(scalar(t)&&!(args[i]&~mask(t.arg)),"entry ABI accepts only canonical scalar values");
            v.emplace_back(sig.params[i],args[i]);
        }
        if(!m_.functions[m_.entry].async) {
            auto r=execute(m_.entry,std::move(v),{},1);return {std::move(r),steps_,virtual_time_};
        }
        // Heap-resident explicit continuation chain. Each suspension returns to
        // this loop; no C++ stack frames survive an await or cooperative yield.
        struct Task {Suspension frame;std::vector<Value> arguments;};
        std::vector<Task> tasks;
        Task entry;entry.frame.function=m_.entry;entry.arguments=std::move(v);tasks.push_back(std::move(entry));
        for(;;) {
            auto& current=tasks.back();
            auto result=execute(current.frame.function,std::move(current.arguments),{},1,nullptr,&current.frame);
            if(current.frame.done) {
                tasks.pop_back();
                if(tasks.empty())return {std::move(result),steps_,virtual_time_};
                auto& parent=tasks.back().frame;
                parent.pending.reset();
                parent.stack=std::move(result);
            } else if(current.frame.pending) {
                auto& pending=*current.frame.pending;
                if(pending.bits==none) {
                    virtual_time_=std::max(virtual_time_,pending.deadline);
                    current.frame.stack.emplace_back(m_.types[pending.type].arg);
                    current.frame.pending.reset();continue;
                }
                require(tasks.size()<limits_.call_depth,"async continuation depth exhausted");
                Task child;child.frame.function=static_cast<Id>(pending.bits);child.arguments=std::move(pending.fields);
                tasks.push_back(std::move(child));
            } // otherwise cooperative yield, resume the same frame
        }
    }
};
} // namespace p8code
