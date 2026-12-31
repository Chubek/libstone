#pragma once
#include "numeric.hpp"
#include <deque>
#include <optional>

namespace p8code {
enum class Flavor : std::uint8_t { value, place, shared, exclusive, builder, slice_shared, slice_mut, slice_parent, slice_left, slice_right, ref_parent, ref_child_shared, ref_child_mut };
struct Abstract {
    Id type, variant=none;
    Flavor flavor=Flavor::value;
    Id place=none; // frame-local storage identity, cannot cross a block
    Id token=none; Flavor previous=Flavor::value;
    bool operator==(const Abstract&) const = default;
};
struct State {
    std::vector<Abstract> stack;
    std::vector<bool> initialized, allocated;
    std::vector<Id> regions;
    bool operator==(const State&) const = default;
};
inline bool implemented(Opcode o) {
    using O=Opcode;
    switch(o) {
    case O::NOP:case O::LDC:case O::LDI:case O::DUP:case O::SWAP:case O::ROT:
    case O::POP:case O::DROP:case O::SAFEPOINT:case O::TRAP:case O::STP:
    case O::LOD:case O::STR:case O::TAK:case O::REPL:case O::LDA:
    case O::P_LOD:case O::P_TAK:case O::P_STR:case O::P_REPL:
    case O::BRS:case O::BRM:case O::BCLONE:case O::BEND:case O::RLOD:
    case O::RREPL:case O::BINIT:case O::RINIT:
    case O::ADD:case O::SUB:case O::MUL:case O::DIV:case O::REM:
    case O::NEG:case O::ABS:case O::BAND:case O::BOR:case O::BXOR:case O::BNOT:
    case O::SHL:case O::SHR:case O::CMP:case O::CONV:case O::CHK:case O::INC:case O::DEC:
    case O::S_NEW:case O::S_ADD:case O::S_REMOVE:case O::S_MEM:case O::S_UNION:case O::S_INTERSECT:case O::S_DIFF:case O::S_SUBSET:case O::S_RANGE:
    case O::REC_NEW:case O::REC_UNPACK:case O::ADT_NEW:case O::ADT_TAG:
    case O::ADT_SWITCH:case O::ADT_UNPACK:case O::UJP:case O::FJP:case O::XJP:
    case O::CAL:case O::TAL:case O::RET:case O::BOX:case O::UNBOX:
    case O::REG_ENTER:case O::REG_LEAVE:case O::ALLOCA:
    case O::BUF_NEW:case O::BUF_PUT:case O::BUF_SEAL:case O::BUF_BORROW:
    case O::SLICE_SUB:case O::SLICE_LEN:case O::SLICE_GET:case O::SLICE_END:case O::SLICE_SPLITMUT:case O::SLICE_JOIN:
    case O::BREB:case O::BJOIN:case O::A_NEW:case O::AWAIT:case O::A_RET:case O::TASK_YIELD:
    case O::FRAME_LOD:case O::FRAME_TAK:case O::FRAME_STR:case O::FRAME_REPL:
    case O::TIMER_NEW:case O::CHAN_NEW:case O::CHAN_CLONE_TX:case O::CHAN_TRY_SEND:case O::CHAN_TRY_RECV:case O::CHAN_CLOSE_TX:case O::CHAN_CLOSE_RX:
    case O::CLNEW_HEAP:case O::CALC_O:case O::CALC_S:case O::CALC_M:case O::UPLOD:case O::UPTAK:case O::UPSTR:case O::UPREPL:
        return true;
    default:return false;
    }
}
inline void verify(const Module& m) {
    validate_catalogue(m);
    // Only the concrete subprofiles below may be required by an executable module.
    require((m.required&~Word{31})==0,"required profile is not implemented by P8Code 0.1");
    using O=Opcode;
    for(Id fi=0;fi<m.functions.size();++fi) {
        const auto& f=m.functions[fi]; const auto& sig=at(m.signatures,f.signature);
        const auto fl=layout(m,f);const auto& slots=fl.types;
        const auto nc=sig.params.size()+f.captures.size();
        Kind callable=Kind::closure;
        for(const auto& t:m.types)if(closure_kind(t.kind)&&t.arg==fi)callable=t.kind;
        require(f.blocks.size()*(slots.size()+max_stack)<=4u*1024u*1024u,"verifier state budget");
        std::vector<std::optional<State>> states(f.blocks.size());
        std::deque<Id> work{0};
        State first; first.initialized.resize(slots.size());first.allocated.resize(slots.size());
        std::fill_n(first.allocated.begin(),fl.lexical_count,true);
        std::fill_n(first.initialized.begin(),nc,true);
        states[0]=first;
        while(!work.empty()) {
            const Id bi=work.front();work.pop_front();
            State state=*states[bi];auto& s=state.stack;auto& init=state.initialized;
            const auto& block=f.blocks[bi];
            auto push=[&](Abstract a){require(s.size()<max_stack,"operand stack limit");s.push_back(a);};
            auto val=[&](Id t,Id v=none){at(m.types,t);push({t,v});};
            auto pop=[&](){require(!s.empty(),"stack underflow");auto a=s.back();s.pop_back();return a;};
            auto expect=[&](Id t){auto a=pop();require(a.flavor==Flavor::value&&a.type==t,"operand type mismatch");return a;};
            auto plain=[&](){auto a=pop();require(a.flavor==Flavor::value,"expected ordinary value");return a;};
            auto copy=[&](Id t){require(copy_type(at(m.types,t)),"value is not Copy");};
            auto args=[&](const std::vector<Id>& v){for(auto i=v.rbegin();i!=v.rend();++i)expect(*i);};
            auto results=[&](const std::vector<Id>& v){for(auto t:v)val(t);};
            auto local=[&](const Instruction& i) {
                require(arg(i,0)==0,"only frame-local lexical depth 0 supported");
                auto l=arg(i,1);at(slots,l);
                require(l<fl.lexical_count&&(l<sig.params.size()||l>=nc),"invalid lexical slot or use UP instructions for captures");return l;
            };
            auto frame_slot=[&](const Instruction& i) {
                require(f.async,"frame operation outside async body");auto k=arg(i,0);
                require(k<fl.lexical_count,"invalid frame slot");return k;
            };
            auto capture=[&](const Instruction& i) {
                auto k=arg(i,0);at(f.captures,k);return static_cast<Id>(sig.params.size()+k);
            };
            auto conflict=[&](Id p,bool write) {
                for(auto a:s) if(a.place==p && a.flavor!=Flavor::place && a.flavor!=Flavor::value) {
                    const bool shared=a.flavor==Flavor::shared||a.flavor==Flavor::slice_shared||
                       a.flavor==Flavor::ref_child_shared||(a.flavor==Flavor::ref_parent&&a.previous==Flavor::shared);
                    if(write||!shared)return true;
                }
                return false;
            };
            auto live=[&](Id p,bool yes){require(state.allocated[p],"storage is not allocated");require(init[p]==yes,yes?"use of uninitialized or moved slot":"slot already initialized");};
            auto access=[&](Id p,bool write){require(!conflict(p,write),"conflicting loan");};
            auto place=[&](Id t){auto a=pop();require(a.flavor==Flavor::place&&a.type==t,"expected typed place");return a.place;};
            auto ref=[&](Id t,bool mut){auto a=pop();require(a.type==t&&
                 (a.flavor==Flavor::exclusive||a.flavor==Flavor::ref_child_mut||(!mut&&(a.flavor==Flavor::shared||a.flavor==Flavor::ref_child_shared))),"reference permission/type mismatch");return a;};
            auto cleanup=[&](){
                require(state.regions.empty(),"active region at return");
                for(Id p=0;p<slots.size();++p) {
                    if(p>=sig.params.size()&&p<nc&&callable!=Kind::closure)require(init[p],"borrowed closure lost capture");
                    else if(init[p])copy(slots[p]); // owners must explicitly move or drop
                }
            };
            auto exact=[&](const std::vector<Id>& v){
                require(s.size()==v.size(),"result stack not exact");
                for(std::size_t k=0;k<v.size();++k)require(s[k].flavor==Flavor::value&&s[k].type==v[k],"result signature mismatch");
            };
            auto edge=[&](Id target,State candidate) {
                const auto& b=at(f.blocks,target);
                require(candidate.stack.size()==b.input.size(),"block stack height mismatch");
                for(std::size_t k=0;k<b.input.size();++k) {
                    auto& a=candidate.stack[k];auto t=b.input[k];
                    require(a.flavor==Flavor::value && a.type==t.type &&
                            (t.variant==none||t.variant==a.variant),"block stack signature mismatch or escaping loan");
                    a.variant=t.variant; // forgetting a refinement is safe
                }
                if(states[target])require(*states[target]==candidate,"incompatible initialization/ownership state at join");
                else {states[target]=std::move(candidate);work.push_back(target);}
            };
            for(std::size_t pc=0;pc<block.code.size();++pc) {
                const auto& i=block.code[pc];
                try {
                    require(implemented(i.op),"opcode is declared but not executable in this profile");
                    auto a=[&](){return arg(i,0);};auto b=[&](){return arg(i,1);};
                    auto number=[&](){require(integer(at(m.types,a())),"expected integer type");};
                    auto mode=[&](){overflow(b());};
                    switch(i.op) {
                    case O::NOP:case O::SAFEPOINT:case O::TRAP:break;
                    case O::STP:require(!f.async&&fi==m.entry && sig.results.empty(),"STP requires unit entry");exact({});cleanup();break;
                    case O::LDC:require(at(m.constants,b()).type==a(),"constant type mismatch");val(a());break;
                    case O::LDI:require(fits(at(m.types,a()),i.args[1]),"integer immediate out of range");val(a());break;
                    case O::DUP:{auto x=plain();copy(x.type);push(x);push(x);break;}
                    case O::SWAP:{auto y=pop(),x=pop();push(y);push(x);break;}
                    case O::ROT:{auto z=pop(),y=pop(),x=pop();push(y);push(z);push(x);break;}
                    case O::POP:copy(plain().type);break;
                    case O::DROP:expect(a());break;
                    case O::LOD:case O::UPLOD:case O::FRAME_LOD:{auto p=i.op==O::LOD?local(i):i.op==O::FRAME_LOD?frame_slot(i):capture(i);live(p,true);access(p,false);copy(slots[p]);val(slots[p]);break;}
                    case O::TAK:case O::UPTAK:case O::FRAME_TAK:{require(i.op!=O::UPTAK||callable==Kind::closure,"only FnOnce can take capture");auto p=i.op==O::TAK?local(i):i.op==O::FRAME_TAK?frame_slot(i):capture(i);live(p,true);access(p,true);init[p]=false;val(slots[p]);break;}
                    case O::STR:case O::UPSTR:case O::REPL:case O::UPREPL:case O::FRAME_STR:case O::FRAME_REPL:{
                        bool replace=i.op==O::REPL||i.op==O::UPREPL||i.op==O::FRAME_REPL;
                        require((i.op!=O::UPSTR&&i.op!=O::UPREPL)||callable!=Kind::closure_shared,"Fn cannot mutate capture");
                        auto p=i.op==O::STR||i.op==O::REPL?local(i):i.op==O::FRAME_STR||i.op==O::FRAME_REPL?frame_slot(i):capture(i);
                        expect(slots[p]);live(p,replace);access(p,true);init[p]=true;if(replace)val(slots[p]);break;}
                    case O::LDA:{auto p=local(i);push({slots[p],none,Flavor::place,p});break;}
                    case O::P_LOD:case O::P_TAK:{auto p=place(a());live(p,true);access(p,i.op==O::P_TAK);
                        if(i.op==O::P_LOD)copy(a());else init[p]=false;val(a());break;}
                    case O::P_STR:case O::P_REPL:{expect(a());auto p=place(a());bool rep=i.op==O::P_REPL;
                        live(p,rep);access(p,true);init[p]=true;if(rep)val(a());break;}
                    case O::BRS:case O::BRM:case O::BINIT:{
                        auto x=pop();
                        require(x.flavor==Flavor::place,"borrow requires place");require(a()==fl.region[x.place],"borrow must use storage region");
                        const bool builder=i.op==O::BINIT, mut=i.op!=O::BRS;
                        live(x.place,!builder);access(x.place,mut);
                        x.flavor=builder?Flavor::builder:mut?Flavor::exclusive:Flavor::shared;push(x);break;}
                    case O::BCLONE:{auto x=pop();require(x.flavor==Flavor::shared,"clone requires shared loan");push(x);push(x);break;}
                    case O::BEND:{auto x=pop();require(x.flavor==Flavor::shared||x.flavor==Flavor::exclusive||x.flavor==Flavor::builder,"end requires loan");break;}
                    case O::RLOD:{auto x=ref(a(),false);live(x.place,true);copy(a());push(x);val(a());break;}
                    case O::RREPL:{expect(a());auto x=ref(a(),true);live(x.place,true);push(x);val(a());break;}
                    case O::RINIT:{expect(a());auto x=pop();require(x.flavor==Flavor::builder&&x.type==a(),"expected init loan");
                        live(x.place,false);init[x.place]=true;x.flavor=Flavor::exclusive;push(x);break;}
                    case O::BREB:{
                        auto x=pop();require(x.flavor==Flavor::shared||x.flavor==Flavor::exclusive,"reborrow requires unsuspended parent");
                        require(a()<=1&&(a()==0||x.flavor==Flavor::exclusive)&&b()==fl.region[x.place],"reborrow permission/region");
                        auto child=x;child.flavor=a()?Flavor::ref_child_mut:Flavor::ref_child_shared;child.token=static_cast<Id>(pc);
                        x.previous=x.flavor;x.flavor=Flavor::ref_parent;x.token=child.token;push(x);push(child);break;}
                    case O::BJOIN:{auto child=pop(),parent=pop();
                        require(parent.flavor==Flavor::ref_parent&&(child.flavor==Flavor::ref_child_mut||child.flavor==Flavor::ref_child_shared)&&
                            parent.place==child.place&&parent.token==child.token,"mismatched reborrow tokens");
                        parent.flavor=parent.previous;parent.previous=Flavor::value;parent.token=none;push(parent);break;}
                    case O::REG_ENTER:{
                        require(a()!=0&&std::find(state.regions.begin(),state.regions.end(),a())==state.regions.end(),"invalid/reentered region");
                        require(state.regions.size()<max_type_depth,"region depth limit");state.regions.push_back(a());break;}
                    case O::REG_LEAVE:{
                        require(!state.regions.empty()&&state.regions.back()==a(),"region nesting mismatch");
                        for(Id p=0;p<slots.size();++p)if(fl.region[p]==a()) {
                            for(auto x:s)require(x.place!=p,"escaping region place/loan");
                            // REG.LEAVE is the explicit scoped drop operation; its
                            // owned scratch storage is destroyed after loan checks.
                            init[p]=false;state.allocated[p]=false;
                        }
                        state.regions.pop_back();break;}
                    case O::ALLOCA:{auto p=fl.allocation[bi][pc];
                        require(!state.regions.empty()&&state.regions.back()==b()&&!state.allocated[p],"allocation site active or wrong region");
                        state.allocated[p]=true;push({a(),none,Flavor::place,p});break;}
                    case O::BUF_NEW:expect(u64);val(find_type(m,Kind::builder,a()));break;
                    case O::BUF_PUT:{expect(a());auto t=find_type(m,Kind::builder,a());expect(t);val(t);break;}
                    case O::BUF_SEAL:expect(find_type(m,Kind::builder,a()));val(find_type(m,Kind::buffer,a()));break;
                    case O::BUF_BORROW:{require(a()<=1,"bad slice permission");auto x=pop();
                        require(x.flavor==Flavor::place&&at(m.types,x.type).kind==Kind::buffer&&b()==fl.region[x.place],"expected region buffer place");
                        live(x.place,true);access(x.place,a()!=0);x.type=at(m.types,x.type).arg;
                        x.flavor=a()?Flavor::slice_mut:Flavor::slice_shared;push(x);break;}
                    case O::SLICE_SUB:case O::SLICE_GET:case O::SLICE_LEN:{
                        if(i.op!=O::SLICE_LEN)expect(u64);
                        if(i.op==O::SLICE_SUB)expect(u64);
                        auto x=pop();require(x.flavor==Flavor::slice_shared||x.flavor==Flavor::slice_mut||
                            (i.op!=O::SLICE_SUB&&(x.flavor==Flavor::slice_left||x.flavor==Flavor::slice_right)),"expected slice");
                        if(i.op!=O::SLICE_LEN)require(x.type==a(),"slice element mismatch");
                        push(x);if(i.op==O::SLICE_GET){copy(x.type);val(x.type);}
                        if(i.op==O::SLICE_LEN)val(u64);
                        break;}
                    case O::SLICE_SPLITMUT:{expect(u64);auto x=pop();require(x.flavor==Flavor::slice_mut&&x.type==a(),"expected unsplit mutable slice");
                        x.flavor=Flavor::slice_parent;x.token=static_cast<Id>(pc);auto left=x,right=x;
                        left.flavor=Flavor::slice_left;right.flavor=Flavor::slice_right;push(x);push(left);push(right);break;}
                    case O::SLICE_JOIN:{auto right=pop(),left=pop(),parent=pop();
                        require(parent.flavor==Flavor::slice_parent&&left.flavor==Flavor::slice_left&&right.flavor==Flavor::slice_right&&
                            parent.type==a()&&parent.type==left.type&&parent.type==right.type&&parent.place==left.place&&parent.place==right.place&&
                            parent.token==left.token&&parent.token==right.token,"mismatched split tokens");
                        parent.flavor=Flavor::slice_mut;parent.token=none;push(parent);break;}
                    case O::SLICE_END:{auto x=pop();require(x.flavor==Flavor::slice_mut||x.flavor==Flavor::slice_shared,"expected unsplit slice");break;}
                    case O::ADD:case O::SUB:case O::MUL:case O::DIV:mode();[[fallthrough]];
                    case O::REM:case O::BAND:case O::BOR:case O::BXOR:number();expect(a());expect(a());val(a());break;
                    case O::ABS:case O::NEG:case O::INC:case O::DEC:mode();[[fallthrough]];
                    case O::BNOT:number();expect(a());val(a());break;
                    case O::SHR:require(b()<=1,"bad shift kind");[[fallthrough]];
                    case O::SHL:number();expect(u32);expect(a());val(a());break;
                    case O::CMP:require(integer(at(m.types,a()))||(a()==boolean&&b()<2),"unsupported comparison type");
                        predicate(b(),false);expect(a());expect(a());val(boolean);break;
                    case O::CONV:number();require(integer(at(m.types,b())),"unsupported conversion");overflow(arg(i,2));expect(a());val(b());break;
                    case O::CHK:{number();auto hi=at(m.constants,arg(i,2)),lo=at(m.constants,b());
                        require(hi.type==a()&&lo.type==a(),"bound constant type mismatch");
                        require(evaluate(O::CMP,at(m.types,a()),lo.bits,hi.bits,static_cast<Id>(Predicate::le)),"inverted bounds");
                        expect(a());val(a());break;}
                    case O::S_NEW:case O::S_ADD:case O::S_REMOVE:case O::S_MEM:case O::S_UNION:case O::S_INTERSECT:case O::S_DIFF:case O::S_SUBSET:case O::S_RANGE:
                        require(at(m.types,a()).kind==Kind::set64,"expected declared ordinal set");
                        if(i.op==O::S_RANGE){expect(u8);expect(u8);}
                        else if(i.op==O::S_ADD||i.op==O::S_REMOVE||i.op==O::S_MEM){expect(u8);expect(a());}
                        else if(i.op!=O::S_NEW){expect(a());expect(a());}
                        val(i.op==O::S_MEM||i.op==O::S_SUBSET?boolean:a());break;
                    case O::REC_NEW:case O::REC_UNPACK:{const auto& t=at(m.types,a());require(t.kind==Kind::record,"expected record type");
                        if(i.op==O::REC_NEW){args(t.variants[0]);val(a());}
                        else{expect(a());results(t.variants[0]);}break;}
                    case O::ADT_NEW:case O::ADT_UNPACK:{const auto& t=at(m.types,a());require(t.kind==Kind::sum,"expected sum type");
                        const auto& fields=at(t.variants,b());
                        if(i.op==O::ADT_NEW){args(fields);val(a(),b());}
                        else{auto x=expect(a());require(x.variant==b(),"sum must be refined by construction or switch");results(fields);}break;}
                    case O::ADT_TAG:{require(at(m.types,a()).kind==Kind::sum,"expected sum");auto x=expect(a());push(x);val(u32);break;}
                    case O::ADT_SWITCH:{const auto& t=at(m.types,a());require(t.kind==Kind::sum,"expected sum");
                        auto x=expect(a());const auto& tab=at(f.case_tables,b());require(tab.size()==t.variants.size(),"non-exhaustive switch");
                        // Analyze every alternative, even statically impossible ones; no hidden unverified blocks.
                        for(Id k=0;k<tab.size();++k){auto n=state;x.variant=k;n.stack.push_back(x);edge(tab[k],std::move(n));}break;}
                    case O::UJP:edge(a(),state);break;
                    case O::FJP:expect(boolean);edge(a(),state);edge(b(),state);break;
                    case O::XJP:expect(i32);for(auto t:at(f.case_tables,a()))edge(t,state);break;
                    case O::CAL:case O::TAL:{const auto& target=at(m.functions,a());require(b()==0&&target.captures.empty()&&!target.async,"direct call requires synchronous body and no environment");
                        const auto& ts=at(m.signatures,target.signature);args(ts.params);
                        if(i.op==O::TAL){require(!f.async&&callable==Kind::closure&&s.empty()&&ts.results==sig.results,"tail-call signature or closure retention mismatch");cleanup();}
                        else results(ts.results);
                        break;}
                    case O::RET:case O::A_RET:require(f.async==(i.op==O::A_RET),"return kind mismatch");exact(sig.results);cleanup();break;
                    case O::TIMER_NEW:require(a()==0,"only virtual monotonic clock supported");expect(u64);val(find_type(m,Kind::future,unit_type(m)));break;
                    case O::CHAN_NEW:require(channel_payload(m,a()),"mobile endpoints and executable payloads require a later profile");
                        expect(u32);val(find_type(m,Kind::tx,a()));val(find_type(m,Kind::rx,a()));break;
                    case O::CHAN_CLONE_TX:{auto x=plain();require(at(m.types,x.type).kind==Kind::tx,"expected send endpoint");push(x);push(x);break;}
                    case O::CHAN_TRY_SEND:{auto payload=plain(),tx=plain();const auto& t=at(m.types,tx.type);
                        require(t.kind==Kind::tx&&t.arg==payload.type&&channel_payload(m,t.arg),"send payload mismatch");
                        push(tx);val(send_status(m,t.arg));break;}
                    case O::CHAN_TRY_RECV:{auto rx=plain();const auto& t=at(m.types,rx.type);
                        require(t.kind==Kind::rx&&channel_payload(m,t.arg),"receive endpoint mismatch");push(rx);val(recv_status(m,t.arg));break;}
                    case O::CHAN_CLOSE_TX:case O::CHAN_CLOSE_RX:{auto x=plain();require(at(m.types,x.type).kind==(i.op==O::CHAN_CLOSE_TX?Kind::tx:Kind::rx),"wrong endpoint direction");break;}
                    case O::A_NEW:{const auto& constructor=at(m.functions,a());require(constructor.async,"constructor is not async");
                        const auto& cs=at(m.signatures,constructor.signature);args(cs.params);val(find_type(m,Kind::future,cs.results[0]));break;}
                    case O::AWAIT:{require(f.async&&s.size()==1&&state.regions.empty(),"await requires async, exact stack and no live region");
                        auto future=plain();const auto& t=at(m.types,future.type);
                        require(t.kind==Kind::future&&a()<fl.lexical_count&&slots[a()]==future.type&&!init[a()],"pending slot type or initializedness mismatch");
                        const auto& resume=at(f.resumes,arg(i,2));require(resume.pending==a()&&resume.ready==b(),"resume state mismatch");
                        val(t.arg);edge(b(),state);break;}
                    case O::TASK_YIELD:{require(f.async&&s.empty()&&state.regions.empty(),"yield requires empty stack and no region");
                        const auto& resume=at(f.resumes,a());require(resume.pending==none,"yield state must have no pending slot");edge(resume.ready,state);break;}
                    case O::BOX:expect(a());val(find_type(m,Kind::own,a()));break;
                    case O::UNBOX:expect(find_type(m,Kind::own,a()));val(a());break;
                    case O::CLNEW_HEAP:{const auto& target=at(m.functions,b());
                        require(a()==b(),"environment ID must match function");
                        args(target.captures);val(find_type(m,closure_mode(arg(i,2)),b()));break;}
                    case O::CALC_O:{const auto& ts=at(m.signatures,a());args(ts.params);auto c=plain();
                        const auto& t=at(m.types,c.type);require(closure_kind(t.kind)&&at(m.functions,t.arg).signature==a(),"closure signature mismatch");results(ts.results);break;}
                    case O::CALC_S:case O::CALC_M:{const auto& ts=at(m.signatures,a());args(ts.params);
                        auto c=pop();const auto& t=at(m.types,c.type);
                        bool mut=i.op==O::CALC_M;
                        require((mut?(c.flavor==Flavor::exclusive||c.flavor==Flavor::ref_child_mut):
                           (c.flavor==Flavor::shared||c.flavor==Flavor::exclusive||c.flavor==Flavor::ref_child_shared||c.flavor==Flavor::ref_child_mut))&&
                           (t.kind==Kind::closure_shared||(mut&&t.kind==Kind::closure_mut))&&at(m.functions,t.arg).signature==a(),"borrowed closure signature/permission mismatch");
                        live(c.place,true);push(c);results(ts.results);break;}
                    default:throw Error("unimplemented verifier transfer");
                    }
                } catch(const Error& e) {
                    throw Error("function "+std::to_string(fi)+" block "+std::to_string(bi)+
                        " instruction "+std::to_string(pc)+" ("+std::string(lookup(i.op)->name)+"): "+e.what());
                }
            }
        }
        for(const auto& x:states)require(x.has_value(),"unreachable block; remove or connect with verified edge");
    }
}
} // namespace p8code
