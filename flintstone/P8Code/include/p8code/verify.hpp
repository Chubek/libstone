#pragma once
#include "host_intrinsics.hpp"
#include "numeric.hpp"
#include <deque>
#include <optional>
#include <set>

namespace p8code {
enum class Flavor : std::uint8_t { value, place, shared, exclusive, builder, slice_shared, slice_mut, slice_parent, slice_left, slice_right, ref_parent, ref_child_shared, ref_child_mut, region_closure, cell_result };
struct Abstract {
    Id type, variant=none;
    Flavor flavor=Flavor::value;
    Id place=none; // frame-local storage identity, cannot cross a block
    Id token=none; Flavor previous=Flavor::value;
    std::vector<Id> path{};
    bool operator==(const Abstract&) const = default;
};
struct State {
    std::vector<Abstract> stack;
    std::vector<bool> initialized, allocated;
    std::vector<Id> regions;
    std::set<std::pair<Id,std::vector<Id>>> moved{};
    std::vector<Id> variant{};
    std::vector<std::pair<Id,std::size_t>> handlers{};
    std::vector<Id> defers{};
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
    case O::NURS_ENTER:case O::NURS_EXIT:case O::TASK_SPAWN:case O::TASK_JOIN:case O::TASK_CANCEL:case O::TASK_ID:
    case O::CHAN_SEND:case O::CHAN_RECV:case O::OFFER_SEND:case O::OFFER_RECV:case O::OFFER_TIMER:case O::OFFER_CANCEL:case O::SELECT_NEW:case O::SELECT_AWAIT:
    case O::CLONE:case O::RC_NEW:case O::ARC_NEW:case O::GC_NEW:case O::CELL_NEW:case O::CELL_BORROW:case O::PIN_NEW:case O::PIN_INTO:case O::CLNEW_STACK:
    case O::AT_LOAD:case O::AT_STORE:case O::AT_CAS:case O::AT_RMW:case O::FENCE:case O::MUTEX_NEW:case O::LOCK:case O::UNLOCK:
    case O::A_POLL:case O::EVENT_WAIT:case O::PROC_SPAWN:case O::PROC_WAIT:case O::PROC_PIPE:case O::PROC_TERMINATE:
    case O::CAL_NATIVE:case O::CAL_HOST:case O::CALV:case O::TRY:case O::ENDTRY:case O::RAISE:case O::DEFER:
    case O::RX_COMPILE:case O::RX_ISMATCH:case O::RX_FIND:case O::CMD_BIND:
    case O::GEN_NEW:case O::GEN_NEXT:case O::GEN_YIELD:case O::GEN_RET:
    case O::ACTOR_SPAWN:case O::ACTOR_TRY_TELL:case O::ACTOR_TELL:case O::ACTOR_SELF:case O::ACTOR_RECV:case O::ACTOR_BECOME:
    case O::SESSION_NEW:case O::SESSION_ADVANCE:
    case O::GLOD:case O::GSTR:case O::GTAK:case O::GREPL:case O::GLDA:case O::TLS_LDA:case O::TASK_LDA:
    case O::ORD:case O::CHR:case O::UPLDA:case O::P_FIELD:case O::P_INDEX:case O::R_FIELD:case O::R_INDEX:case O::ADT_FIELD:case O::SLICE_MAKE:
        return true;
    default:return false;
    }
}
inline void verify(const Module& m) {
    validate_catalogue(m);
    // Only the concrete subprofiles below may be required by an executable module.
    require((m.required&~Word{32767})==0,"unsafe native profile is not accepted by P8Code");
    using O=Opcode;
    for(Id fi=0;fi<m.functions.size();++fi) {
        const auto& f=m.functions[fi]; const auto& sig=at(m.signatures,f.signature);
        const auto fl=layout(m,f);const auto& slots=fl.types;
        const auto nc=sig.params.size()+f.captures.size();const auto gen=generator_type(m,fi);
        Kind callable=Kind::closure;
        for(const auto& t:m.types)if(closure_kind(t.kind)&&t.arg==fi)callable=t.kind;
        require(f.blocks.size()*(slots.size()+max_stack)<=4u*1024u*1024u,"verifier state budget");
        std::vector<std::optional<State>> states(f.blocks.size());
        std::deque<Id> work{0};
        State first; first.initialized.resize(slots.size());first.allocated.resize(slots.size());first.variant.resize(slots.size(),none);
        std::fill_n(first.allocated.begin(),fl.lexical_count,true);
        std::fill_n(first.initialized.begin(),nc,true);
        for(Id p=fl.global_base;p<slots.size();++p)first.allocated[p]=first.initialized[p]=true;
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
            auto overlaps=[](const std::vector<Id>& a,const std::vector<Id>& b) {
                for(std::size_t k=0;k<std::min(a.size(),b.size());++k)if(a[k]!=b[k]&&a[k]!=none&&b[k]!=none)return false;
                return true;
            };
            auto live=[&](Id p,bool yes){if(p>=fl.global_base)return;require(state.allocated[p],"storage is not allocated");require(init[p]==yes,yes?"use of uninitialized or moved slot":"slot already initialized");
                if(yes)for(const auto& move:state.moved)require(move.first!=p,"partially moved slot");};
            auto projected_live=[&](const Abstract& x,bool yes) {
                if(x.place>=fl.global_base){require(yes||x.path.empty(),"external partial initialization unsupported");return;}
                if(x.path.empty()){live(x.place,yes);return;}
                require(state.allocated[x.place]&&init[x.place],"projection from uninitialized slot");
                if(yes){for(const auto& move:state.moved)require(move.first!=x.place||!overlaps(x.path,move.second),"partially moved projection");}
                else require(state.moved.count({x.place,x.path})!=0,"projection not moved");
            };
            auto projected_move=[&](const Abstract& x) {
                if(x.place>=fl.global_base){require(x.path.empty(),"external partial move unsupported");return;}
                if(x.path.empty()){init[x.place]=false;state.variant[x.place]=none;}
                else {require(std::find(x.path.begin(),x.path.end(),none)==x.path.end(),"dynamic-index move cannot be tracked");state.moved.insert({x.place,x.path});}
            };
            auto projected_init=[&](const Abstract& x,Id variant) {
                if(x.place>=fl.global_base)return;
                if(x.path.empty()){init[x.place]=true;state.variant[x.place]=variant;}
                else {state.moved.erase({x.place,x.path});}
            };
            auto access=[&](Id p,bool write){require(!conflict(p,write),"conflicting loan");};
            auto place=[&](Id t){auto a=pop();require(a.flavor==Flavor::place&&a.type==t,"expected typed place");return a;};
            auto ref=[&](Id t,bool mut){auto a=pop();require(a.type==t&&
                 (a.flavor==Flavor::exclusive||a.flavor==Flavor::ref_child_mut||(!mut&&(a.flavor==Flavor::shared||a.flavor==Flavor::ref_child_shared))),"reference permission/type mismatch");return a;};
            auto cleanup=[&](){
                require(state.regions.empty()&&state.handlers.empty(),"active region or handler at return");
                for(Id p=0;p<fl.global_base;++p) {
                    if(p>=sig.params.size()&&p<nc&&callable!=Kind::closure)live(p,true);
                    else if(init[p])copy(slots[p]); // owners must explicitly move or drop
                }
            };
            auto no_external_loan=[&](){for(const auto& x:s)if(x.place!=none)require(x.place<fl.global_base,"external place or loan across call");};
            auto exact=[&](const std::vector<Id>& v){
                require(s.size()==v.size(),"result stack not exact");
                for(std::size_t k=0;k<v.size();++k)require(s[k].flavor==Flavor::value&&s[k].type==v[k],"result signature mismatch");
            };
            auto edge=[&](Id target,State candidate) {
                const auto& b=at(f.blocks,target);
                require(candidate.stack.size()==b.input.size(),"block stack height mismatch");
                for(std::size_t k=0;k<b.input.size();++k) {
                    auto& a=candidate.stack[k];auto t=b.input[k];
                    require((a.flavor==Flavor::value||a.flavor==Flavor::cell_result) && a.type==t.type &&
                            (t.variant==none||t.variant==a.variant),"block stack signature mismatch or escaping loan");
                    a.variant=t.variant; // forgetting a refinement is safe
                }
                std::fill(candidate.variant.begin(),candidate.variant.end(),none);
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
                    case O::DROP:{auto x=pop();require(x.type==a()&&(x.flavor==Flavor::value||x.flavor==Flavor::region_closure||x.flavor==Flavor::cell_result),"drop type mismatch");break;}
                    case O::CLONE:{auto x=expect(a());require(clone_type(at(m.types,a())),"no Clone contract");push(x);push(x);break;}
                    case O::LOD:case O::UPLOD:case O::FRAME_LOD:{auto p=i.op==O::LOD?local(i):i.op==O::FRAME_LOD?frame_slot(i):capture(i);live(p,true);access(p,false);copy(slots[p]);val(slots[p]);break;}
                    case O::TAK:case O::UPTAK:case O::FRAME_TAK:{require(i.op!=O::UPTAK||callable==Kind::closure,"only FnOnce can take capture");auto p=i.op==O::TAK?local(i):i.op==O::FRAME_TAK?frame_slot(i):capture(i);live(p,true);access(p,true);init[p]=false;state.variant[p]=none;val(slots[p]);break;}
                    case O::STR:case O::UPSTR:case O::REPL:case O::UPREPL:case O::FRAME_STR:case O::FRAME_REPL:{
                        bool replace=i.op==O::REPL||i.op==O::UPREPL||i.op==O::FRAME_REPL;
                        require((i.op!=O::UPSTR&&i.op!=O::UPREPL)||callable!=Kind::closure_shared,"Fn cannot mutate capture");
                        auto p=i.op==O::STR||i.op==O::REPL?local(i):i.op==O::FRAME_STR||i.op==O::FRAME_REPL?frame_slot(i):capture(i);
                        auto incoming=expect(slots[p]);live(p,replace);access(p,true);init[p]=true;state.variant[p]=incoming.variant;if(replace)val(slots[p]);break;}
                    case O::GLOD:case O::GSTR:case O::GTAK:case O::GREPL:case O::GLDA:case O::TLS_LDA:case O::TASK_LDA:{
                        Id p;
                        if(i.op==O::TLS_LDA){at(m.tls,a());p=fl.tls_base+a();}
                        else if(i.op==O::TASK_LDA){at(m.tasklocals,a());p=fl.task_base+a();}
                        else {at(m.globals,a());p=fl.global_base+a();}
                        if(i.op==O::GLDA||i.op==O::TLS_LDA||i.op==O::TASK_LDA)push({slots[p],none,Flavor::place,p});
                        else if(i.op==O::GLOD){access(p,false);copy(slots[p]);val(slots[p]);}
                        else if(i.op==O::GTAK){access(p,true);val(slots[p]);}
                        else {expect(slots[p]);access(p,true);if(i.op==O::GREPL)val(slots[p]);}
                        break;}
                    case O::LDA:case O::UPLDA:{require(i.op!=O::UPLDA||callable!=Kind::closure_shared,"Fn capture place cannot escape read-only mode");auto p=i.op==O::LDA?local(i):capture(i);push({slots[p],none,Flavor::place,p});break;}
                    case O::P_LOD:case O::P_TAK:{auto x=place(a());projected_live(x,true);access(x.place,i.op==O::P_TAK);
                        if(i.op==O::P_LOD)copy(a());else {require(!(x.place>=sig.params.size()&&x.place<nc&&callable!=Kind::closure),"move from borrowed capture");require(at(m.types,slots[x.place]).kind!=Kind::guard,"cannot move out of mutex guard");projected_move(x);}val(a());break;}
                    case O::P_STR:case O::P_REPL:{auto incoming=expect(a());auto x=place(a());bool rep=i.op==O::P_REPL;
                        projected_live(x,rep);access(x.place,true);projected_init(x,incoming.variant);if(rep)val(a());break;}
                    case O::P_FIELD:case O::P_INDEX:case O::ADT_FIELD:{
                        if(i.op==O::P_INDEX)expect(u64);
                        auto x=pop();require(x.flavor==Flavor::place,"expected projected place");
                        const auto& t=at(m.types,x.type);
                        // The root may be partially moved; individual projections
                        // are checked on actual load, move or borrow.
                        require(init[x.place]&&state.allocated[x.place],"uninitialized projection root");
                        if(i.op==O::P_INDEX){require(t.kind==Kind::array&&t.variants[0][0]==a(),"array element mismatch");x.path.push_back(none);x.type=a();}
                        else if(i.op==O::P_FIELD){require(t.kind==Kind::record||(t.kind==Kind::guard&&a()==0),"record or guard field required");x.type=t.kind==Kind::guard?t.arg:at(t.variants[0],a());x.path.push_back(a());}
                        else {require(t.kind==Kind::sum&&x.path.empty()&&state.variant[x.place]==a(),"sum place not refined");x.type=at(at(t.variants,a()),b());x.path.push_back(b());}
                        push(x);break;}
                    case O::BRS:case O::BRM:case O::BINIT:{
                        auto x=pop();
                        require(x.flavor==Flavor::place,"borrow requires place");require(a()==fl.region[x.place],"borrow must use storage region");
                        const bool builder=i.op==O::BINIT, mut=i.op!=O::BRS;
                        projected_live(x,!builder);access(x.place,mut);
                        x.flavor=builder?Flavor::builder:mut?Flavor::exclusive:Flavor::shared;push(x);break;}
                    case O::BCLONE:{auto x=pop();require(x.flavor==Flavor::shared,"clone requires shared loan");push(x);push(x);break;}
                    case O::BEND:{auto x=pop();require(x.flavor==Flavor::shared||x.flavor==Flavor::exclusive||x.flavor==Flavor::builder,"end requires loan");break;}
                    case O::RLOD:{auto x=ref(a(),false);projected_live(x,true);copy(a());push(x);val(a());break;}
                    case O::RREPL:{auto incoming=expect(a());auto x=ref(a(),true);projected_live(x,true);projected_init(x,incoming.variant);push(x);val(a());break;}
                    case O::RINIT:{auto incoming=expect(a());auto x=pop();require(x.flavor==Flavor::builder&&x.type==a(),"expected init loan");
                        projected_live(x,false);projected_init(x,incoming.variant);x.flavor=Flavor::exclusive;push(x);break;}
                    case O::BREB:{
                        auto x=pop();require(x.flavor==Flavor::shared||x.flavor==Flavor::exclusive,"reborrow requires unsuspended parent");
                        require(a()<=1&&(a()==0||x.flavor==Flavor::exclusive)&&b()==fl.region[x.place],"reborrow permission/region");
                        auto child=x;child.flavor=a()?Flavor::ref_child_mut:Flavor::ref_child_shared;child.token=static_cast<Id>(pc);
                        x.previous=x.flavor;x.flavor=Flavor::ref_parent;x.token=child.token;push(x);push(child);break;}
                    case O::R_FIELD:case O::R_INDEX:{
                        if(i.op==O::R_INDEX)expect(u64);
                        auto x=pop();bool slice=x.flavor==Flavor::slice_mut||x.flavor==Flavor::slice_shared;
                        require(x.flavor==Flavor::shared||x.flavor==Flavor::exclusive||(slice&&i.op==O::R_INDEX),"invalid projection loan");
                        require(b()==fl.region[x.place],"reborrow region mismatch");
                        auto child=x;
                        if(i.op==O::R_FIELD){const auto& t=at(m.types,x.type);require(t.kind==Kind::record||((t.kind==Kind::rc||t.kind==Kind::arc||t.kind==Kind::gc)&&a()==0),"expected record or managed loan");child.type=t.kind==Kind::record?at(t.variants[0],a()):t.arg;child.path.push_back(a());}
                        else {if(!slice){const auto& t=at(m.types,x.type);require(t.kind==Kind::array&&t.variants[0][0]==a(),"array loan element mismatch");}
                            else {require(a()==x.type,"slice element mismatch");}child.type=a();child.path.push_back(none);}
                        child.flavor=(x.flavor==Flavor::exclusive||x.flavor==Flavor::slice_mut)?Flavor::ref_child_mut:Flavor::ref_child_shared;
                        if(i.op==O::R_FIELD&&(at(m.types,x.type).kind==Kind::rc||at(m.types,x.type).kind==Kind::arc||at(m.types,x.type).kind==Kind::gc))child.flavor=Flavor::ref_child_shared;
                        child.token=static_cast<Id>(pc);x.previous=x.flavor;x.flavor=Flavor::ref_parent;x.token=child.token;push(x);push(child);break;}
                    case O::BJOIN:{auto child=pop(),parent=pop();
                        require(parent.flavor==Flavor::ref_parent&&(child.flavor==Flavor::ref_child_mut||child.flavor==Flavor::ref_child_shared)&&
                            parent.place==child.place&&parent.token==child.token,"mismatched reborrow tokens");
                        parent.flavor=parent.previous;parent.previous=Flavor::value;parent.token=none;push(parent);break;}
                    case O::REG_ENTER:{
                        require(a()!=0&&std::find(state.regions.begin(),state.regions.end(),a())==state.regions.end(),"invalid/reentered region");
                        require(state.regions.size()<max_type_depth,"region depth limit");state.regions.push_back(a());break;}
                    case O::REG_LEAVE:{
                        no_external_loan();require(!state.regions.empty()&&state.regions.back()==a(),"region nesting mismatch");
                        if(!state.handlers.empty())require(state.regions.size()>state.handlers.back().second,"cannot leave region containing active handler");
                        for(Id p=0;p<slots.size();++p)if(fl.region[p]==a()) {
                            for(auto x:s)require(x.place!=p,"escaping region place/loan");
                            // REG.LEAVE is the explicit scoped drop operation; its
                            // owned scratch storage is destroyed after loan checks.
                            init[p]=false;state.allocated[p]=false;state.variant[p]=none;
                            for(auto it=state.moved.begin();it!=state.moved.end();)if(it->first==p)it=state.moved.erase(it);else ++it;
                        }
                        for(auto x:s)require(x.flavor!=Flavor::region_closure||x.token!=a(),"escaping stack closure");
                        state.defers.erase(std::remove(state.defers.begin(),state.defers.end(),a()),state.defers.end());
                        state.regions.pop_back();break;}
                    case O::ALLOCA:{auto p=fl.allocation[bi][pc];
                        require(!state.regions.empty()&&state.regions.back()==b()&&!state.allocated[p],"allocation site active or wrong region");
                        state.allocated[p]=true;push({a(),none,Flavor::place,p});break;}
                    case O::BUF_NEW:expect(u64);val(find_type(m,Kind::builder,a()));break;
                    case O::BUF_PUT:{expect(a());auto t=find_type(m,Kind::builder,a());expect(t);val(t);break;}
                    case O::BUF_SEAL:expect(find_type(m,Kind::builder,a()));val(find_type(m,Kind::buffer,a()));break;
                    case O::BUF_BORROW:{require(a()<=1,"bad slice permission");auto x=pop();
                        require(x.flavor==Flavor::place&&at(m.types,x.type).kind==Kind::buffer&&b()==fl.region[x.place],"expected region buffer place");
                        projected_live(x,true);access(x.place,a()!=0);x.type=at(m.types,x.type).arg;
                        x.flavor=a()?Flavor::slice_mut:Flavor::slice_shared;push(x);break;}
                    case O::SLICE_MAKE:{auto x=pop();const auto& t=at(m.types,x.type);require((x.flavor==Flavor::shared||x.flavor==Flavor::exclusive)&&t.kind==Kind::array&&t.variants[0][0]==a(),"array loan required");
                        x.type=a();x.flavor=x.flavor==Flavor::shared?Flavor::slice_shared:Flavor::slice_mut;push(x);break;}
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
                    case O::REC_NEW:case O::REC_UNPACK:{const auto& t=at(m.types,a());require(t.kind==Kind::record||t.kind==Kind::array,"expected record type");
                        if(i.op==O::REC_NEW){args(t.variants[0]);val(a());}
                        else{expect(a());results(t.variants[0]);}break;}
                    case O::ADT_NEW:case O::ADT_UNPACK:{const auto& t=at(m.types,a());
                        if(t.kind==Kind::cell_result){
                            require(i.op==O::ADT_UNPACK,"cell result cannot be forged");auto x=pop();require(x.flavor==Flavor::cell_result&&x.type==a()&&b()==x.variant&&b()<2,"unrefined cell result");
                            if(b()==0){x.type=t.arg;x.flavor=x.previous;x.previous=Flavor::value;x.variant=none;x.path.push_back(0);push(x);}break;}
                        require(t.kind==Kind::sum,"expected sum type");
                        const auto& fields=at(t.variants,b());
                        if(i.op==O::ADT_NEW){args(fields);val(a(),b());}
                        else{auto x=expect(a());require(x.variant==b(),"sum must be refined by construction or switch");results(fields);}break;}
                    case O::ADT_TAG:{require(at(m.types,a()).kind==Kind::sum,"expected sum");auto x=expect(a());push(x);val(u32);break;}
                    case O::ADT_SWITCH:{const auto& t=at(m.types,a());require(t.kind==Kind::sum||t.kind==Kind::cell_result,"expected sum");
                        auto x=pop();require(x.type==a()&&x.flavor==(t.kind==Kind::cell_result?Flavor::cell_result:Flavor::value),"switch value mismatch");
                        const auto& tab=at(f.case_tables,b());require(tab.size()==(t.kind==Kind::cell_result?2:t.variants.size()),"non-exhaustive switch");
                        // Analyze every alternative, even statically impossible ones; no hidden unverified blocks.
                        for(Id k=0;k<tab.size();++k){auto n=state;x.variant=k;n.stack.push_back(x);edge(tab[k],std::move(n));}break;}
                    case O::UJP:edge(a(),state);break;
                    case O::FJP:expect(boolean);edge(a(),state);edge(b(),state);break;
                    case O::XJP:expect(i32);for(auto t:at(f.case_tables,a()))edge(t,state);break;
                    case O::CAL:case O::TAL:{no_external_loan();const auto& target=at(m.functions,a());require(b()==0&&target.captures.empty()&&!target.async,"direct call requires synchronous body and no environment");
                        const auto& ts=at(m.signatures,target.signature);args(ts.params);
                        if(i.op==O::TAL){require(!f.async&&callable==Kind::closure&&s.empty()&&ts.results==sig.results,"tail-call signature or closure retention mismatch");cleanup();}
                        else results(ts.results);
                        break;}
                    case O::RET:case O::A_RET:require(gen==none&&f.async==(i.op==O::A_RET),"return kind mismatch");exact(sig.results);cleanup();break;
                    case O::RC_NEW:case O::ARC_NEW:case O::GC_NEW:case O::CELL_NEW:case O::MUTEX_NEW:{
                        expect(a());auto kind=i.op==O::RC_NEW?Kind::rc:i.op==O::ARC_NEW?Kind::arc:i.op==O::GC_NEW?Kind::gc:i.op==O::CELL_NEW?Kind::cell:Kind::mutex;
                        if(i.op==O::GC_NEW)require(gc_payload(m,a()),"GC payload must be immutable and resource-free");
                        if(i.op==O::ARC_NEW||i.op==O::MUTEX_NEW)require(gc_payload(m,a()),"payload not in structurally shareable data profile");
                        val(find_type(m,kind,a()));break;}
                    case O::CELL_BORROW:{require(a()<=1,"bad cell borrow mode");auto x=pop();auto t=at(m.types,x.type);require(x.flavor==Flavor::place&&t.kind==Kind::cell&&b()==fl.region[x.place],"cell place/region mismatch");projected_live(x,true);access(x.place,a()!=0);
                        x.type=find_type(m,Kind::cell_result,t.arg);x.flavor=Flavor::cell_result;x.previous=a()?Flavor::exclusive:Flavor::shared;push(x);break;}
                    case O::PIN_NEW:{auto own=find_type(m,Kind::own,a());expect(own);val(find_type(m,Kind::pinned,own));break;}
                    case O::PIN_INTO:{auto own=find_type(m,Kind::own,a());require(type_property(m,a(),true),"referent not Unpin");expect(find_type(m,Kind::pinned,own));val(own);break;}
                    case O::LOCK:{auto lease=plain();auto t=at(m.types,lease.type);require(t.kind==Kind::mutex,"expected mutex lease");val(find_type(m,Kind::future,find_type(m,Kind::guard,t.arg)));break;}
                    case O::UNLOCK:{auto guard=plain();auto t=at(m.types,guard.type);require(t.kind==Kind::guard,"expected guard");val(find_type(m,Kind::mutex,t.arg));break;}
                    case O::AT_LOAD:case O::AT_STORE:case O::AT_CAS:case O::AT_RMW:{
                        auto t=at(m.types,a());require(t.kind==Kind::atomic,"atomic descriptor required");
                        if(i.op==O::AT_RMW){require(b()<=5&&memory_order_allowed(m,arg(i,2)),"unsupported atomic RMW/order");if(t.arg==boolean)require(b()>=2,"boolean atomic arithmetic");}
                        else {
                            require(memory_order_allowed(m,b()),"atomic memory order not enabled");
                            if(i.op==O::AT_LOAD)require(b()!=3&&b()!=4,"illegal load order");
                            if(i.op==O::AT_STORE)require(b()!=2&&b()!=4,"illegal store order");
                            if(i.op==O::AT_CAS){auto failure=arg(i,2);require(memory_order_allowed(m,failure)&&failure!=3&&failure!=4&&
                                (failure==1||(failure==0&&b()==0)||(failure==2&&(b()==0||b()==2||b()==4))),"illegal CAS failure order");}
                        }
                        if(i.op!=O::AT_LOAD)expect(t.arg);
                        if(i.op==O::AT_CAS)expect(t.arg);
                        auto x=ref(a(),false);projected_live(x,true);push(x);
                        if(i.op==O::AT_CAS)val(boolean);
                        if(i.op!=O::AT_STORE)val(t.arg);
                        break;}
                    case O::FENCE:require(memory_order_allowed(m,a()),"fence order not enabled");break;
                    case O::ORD:{const auto& t=at(m.types,a());require(t.kind==Kind::character||t.kind==Kind::enumeration||a()==boolean,"ORD requires ordinal type");expect(a());val(i64);break;}
                    case O::CHR:require(at(m.types,a()).kind==Kind::character,"CHR needs character type");expect(u32);val(a());break;
                    case O::A_POLL:{require(f.async&&gen==none&&state.regions.empty(),"poll requires async scheduler frame and no active region");expect(singleton(m,Kind::waker));auto fval=plain();auto t=at(m.types,fval.type);require(t.kind==Kind::future,"poll needs future");val(unique_sum(m,{{fval.type},{t.arg}}));break;}
                    case O::EVENT_WAIT:{expect(u64);expect(singleton(m,Kind::event_cap));val(singleton(m,Kind::event_cap));val(find_type(m,Kind::future,u64));break;}
                    case O::PROC_SPAWN:expect(singleton(m,Kind::command));expect(singleton(m,Kind::process_cap));val(singleton(m,Kind::process_cap));val(unique_sum(m,{{singleton(m,Kind::process)},{i32}}));break;
                    case O::PROC_WAIT:expect(singleton(m,Kind::process));val(find_type(m,Kind::future,unique_record(m,{singleton(m,Kind::process),i32})));break;
                    case O::PROC_PIPE:require(a()<=2,"bad process pipe");expect(singleton(m,Kind::process));val(singleton(m,Kind::process));val(unique_sum(m,{{singleton(m,Kind::pipe)},{i32}}));break;
                    case O::PROC_TERMINATE:expect(singleton(m,Kind::process));expect(singleton(m,Kind::process_cap));val(singleton(m,Kind::process_cap));val(singleton(m,Kind::process));val(unique_sum(m,{{},{i32}}));break;
                    case O::CAL_NATIVE:{no_external_loan();const auto& ts=at(m.signatures,at(m.imports,a()));for(auto t:ts.params)require(scalar(at(m.types,t)),"native scalar parameter required");for(auto t:ts.results)require(native_result_type(at(m.types,t)),"native scalar/capability result required");args(ts.params);results(ts.results);break;}
                    case O::CAL_HOST:{
                        no_external_loan();
                        const auto* intrinsic=lookup_host_intrinsic(a());
                        require(intrinsic!=nullptr,"unknown host intrinsic");
                        if(intrinsic->parameter!=none)expect(intrinsic->parameter);
                        val(intrinsic->result);break;}
                    case O::CALV:{no_external_loan();const auto& w=at(m.witnesses,b());require(w.signature==a(),"witness signature mismatch");at(w.methods,arg(i,2));const auto& ts=at(m.signatures,a());require(!ts.params.empty(),"witness needs receiver");args(ts.params);results(ts.results);break;}
                    case O::TRY:{auto h=at(m.handlers,a());require(h.function==fi&&s.empty(),"handler must be local and empty entry stack");state.handlers.push_back({a(),state.regions.size()});break;}
                    case O::ENDTRY:require(!state.handlers.empty()&&state.handlers.back().second==state.regions.size(),"unbalanced handler");state.handlers.pop_back();break;
                    case O::RAISE:{require(s.size()==1,"raise exact exception stack");expect(a());require(!state.handlers.empty(),"unhandled typed exception");auto h=state.handlers.back();auto desc=at(m.handlers,h.first);require(desc.type==a(),"exception type does not match handler");
                        while(state.regions.size()>h.second){auto region=state.regions.back();state.regions.pop_back();
                            for(Id p=0;p<fl.global_base;++p)if(fl.region[p]==region){init[p]=false;state.allocated[p]=false;state.variant[p]=none;for(auto it=state.moved.begin();it!=state.moved.end();)if(it->first==p)it=state.moved.erase(it);else ++it;}
                            state.defers.erase(std::remove(state.defers.begin(),state.defers.end(),region),state.defers.end());}
                        require(state.regions.size()==h.second,"raise region mismatch");state.handlers.pop_back();val(a());edge(desc.block,state);break;}
                    case O::DEFER:{require(gen==none,"generator cleanup handlers not supported");auto x=plain();auto t=at(m.types,x.type);require(t.kind==Kind::closure,"defer requires FnOnce");const auto& target=at(m.functions,t.arg);const auto& ts=at(m.signatures,target.signature);
                        require(!target.async&&ts.params.empty()&&ts.results.empty()&&type_property(m,x.type),"defer must be synchronous unit cleanup and suspend-safe");
                        require(!a()||std::find(state.regions.begin(),state.regions.end(),a())!=state.regions.end(),"defer scope inactive");
                        require(state.defers.size()<max_stack,"defer stack bound");state.defers.push_back(a());break;}
                    case O::RX_COMPILE:{require(a()==0,"only bounded byte regex profile");expect(u32);expect(singleton(m,Kind::utf8));val(unique_sum(m,{{singleton(m,Kind::regex)},{i32}}));break;}
                    case O::RX_ISMATCH:case O::RX_FIND:{expect(singleton(m,Kind::utf8));expect(singleton(m,Kind::regex));val(singleton(m,Kind::regex));val(singleton(m,Kind::utf8));
                        if(i.op==O::RX_ISMATCH)val(boolean);else val(option_type(m,unique_record(m,{u64,u64})));break;}
                    case O::CMD_BIND:{const auto& layout=at(m.types,a());require(layout.kind==Kind::record,"command shape needs record");for(auto x:layout.variants[0])require(x==singleton(m,Kind::utf8),"command parameter type");
                        args(layout.variants[0]);expect(find_type(m,Kind::command_template,a()));val(unique_sum(m,{{singleton(m,Kind::command)},{i32}}));break;}
                    case O::GEN_NEW:{auto gt=generator_type(m,a());require(gt!=none,"generator function not declared");args(at(m.signatures,at(m.functions,a()).signature).params);val(gt);break;}
                    case O::GEN_NEXT:{no_external_loan();auto g=plain();require(at(m.types,g.type).kind==Kind::generator,"expected generator");val(gen_step(m,g.type));break;}
                    case O::GEN_YIELD:{require(gen!=none&&s.size()==1&&state.regions.empty()&&state.handlers.empty(),"invalid generator yield stack/region");
                        expect(at(m.types,gen).variants[0][0]);for(Id p=0;p<fl.global_base;++p)if(init[p])require(type_property(m,slots[p]),"unsuspendable generator frame");
                        auto resume=at(f.resumes,a());require(resume.pending==none,"generator resume has pending future");edge(resume.ready,state);break;}
                    case O::GEN_RET:require(gen!=none,"GEN.RET outside generator");exact(sig.results);cleanup();break;
                    case O::ACTOR_SPAWN:{require(f.async&&gen==none&&actor_message(m,a())==b()&&channel_payload(m,b()),"actor spawn descriptor");
                        expect(u32);expect(behavior_type(m,a()));expect(at(m.signatures,at(m.functions,a()).signature).params[0]);val(find_type(m,Kind::actor_ref,b()));break;}
                    case O::ACTOR_SELF:{behavior_type(m,fi);val(find_type(m,Kind::actor_ref,actor_message(m,fi)));break;}
                    case O::ACTOR_TRY_TELL:case O::ACTOR_TELL:{auto payload=plain(),actor=plain();auto t=at(m.types,actor.type);
                        require(t.kind==Kind::actor_ref&&t.arg==payload.type&&channel_payload(m,t.arg),"actor message mismatch");
                        if(i.op==O::ACTOR_TRY_TELL){push(actor);val(send_status(m,t.arg));}
                        else {val(find_type(m,Kind::future,send_result(m,t.arg,Kind::actor_ref)));}
                        break;}
                    case O::ACTOR_RECV:{auto mailbox=plain();auto t=at(m.types,mailbox.type);
                        require(t.kind==Kind::mailbox,"actor receive needs unique mailbox");val(find_type(m,Kind::future,recv_result(m,t.arg,Kind::mailbox)));break;}
                    case O::ACTOR_BECOME:{behavior_type(m,fi);auto message=actor_message(m,fi);
                        require(actor_message(m,a())==message,"replacement actor message mismatch");
                        expect(behavior_type(m,a()));expect(at(m.signatures,at(m.functions,a()).signature).params[0]);require(s.empty(),"become exact stack");
                        live(1,true);init[1]=false;cleanup();break;}
                    case O::SESSION_NEW:{protocol(m,a());val(session_type(m,a(),0,0));val(session_type(m,a(),0,1));break;}
                    case O::SESSION_ADVANCE:{require(a()<=1,"bad session action");auto payload=a()==0?plain():Abstract{none};auto ep=plain();auto t=at(m.types,ep.type);
                        require(t.kind==Kind::session_endpoint,"session endpoint required");auto result=session_result(m,t,a()==0);
                        if(a()==0)require(payload.type==at(m.types,protocol(m,t.arg)[t.variants[0][0]]).arg,"protocol payload mismatch");
                        val(find_type(m,Kind::future,result));break;}
                    case O::NURS_ENTER:require(a()<=1,"unknown nursery policy");val(singleton(m,Kind::nursery));break;
                    case O::NURS_EXIT:expect(singleton(m,Kind::nursery));val(find_type(m,Kind::future,unit_type(m)));break;
                    case O::TASK_SPAWN:{require(f.async&&gen==none&&a()==0,"only cooperative local task affinity");auto fval=plain();auto t=at(m.types,fval.type);
                        require(t.kind==Kind::future,"spawn requires future");expect(singleton(m,Kind::nursery));val(singleton(m,Kind::nursery));val(find_type(m,Kind::join,t.arg));break;}
                    case O::TASK_JOIN:case O::TASK_CANCEL:{auto x=plain();auto t=at(m.types,x.type);require(t.kind==Kind::join,"expected unique join owner");
                        if(i.op==O::TASK_CANCEL)push(x);else val(find_type(m,Kind::future,outcome_type(m,t.arg)));break;}
                    case O::TASK_ID:val(singleton(m,Kind::taskid));break;
                    case O::CHAN_SEND:case O::OFFER_SEND:{auto value=plain(),tx=plain();auto t=at(m.types,tx.type);
                        require(t.kind==Kind::tx&&value.type==t.arg&&channel_payload(m,t.arg),"send operand mismatch");
                        val(i.op==O::CHAN_SEND?find_type(m,Kind::future,send_result(m,t.arg)):find_type(m,Kind::send_offer,t.arg));break;}
                    case O::CHAN_RECV:case O::OFFER_RECV:{auto rx=plain();auto t=at(m.types,rx.type);require(t.kind==Kind::rx&&channel_payload(m,t.arg),"receive endpoint mismatch");
                        val(i.op==O::CHAN_RECV?find_type(m,Kind::future,recv_result(m,t.arg)):find_type(m,Kind::recv_offer,t.arg));break;}
                    case O::OFFER_TIMER:expect(u64);val(singleton(m,Kind::timer_offer));break;
                    case O::OFFER_CANCEL:{auto x=plain();auto t=at(m.types,x.type);
                        if(t.kind==Kind::send_offer){val(find_type(m,Kind::tx,t.arg));val(t.arg);}
                        else if(t.kind==Kind::recv_offer)val(find_type(m,Kind::rx,t.arg));
                        else {require(t.kind==Kind::timer_offer,"not an offer");val(u64);}break;}
                    case O::SELECT_NEW:{const auto& offers=select_offers(m,a());choice_type(m,a());args(offers);val(find_type(m,Kind::select_set,a()));break;}
                    case O::SELECT_AWAIT:{auto x=plain();auto t=at(m.types,x.type);require(t.kind==Kind::select_set,"not a select set");val(find_type(m,Kind::future,choice_type(m,t.arg)));break;}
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
                    case O::A_NEW:{const auto& constructor=at(m.functions,a());require(constructor.async&&generator_type(m,a())==none,"constructor is not ordinary async");for(const auto& type:m.types)require(type.kind!=Kind::behavior||type.arg!=a(),"actor must be spawned with mailbox");
                        const auto& cs=at(m.signatures,constructor.signature);args(cs.params);val(find_type(m,Kind::future,cs.results[0]));break;}
                    case O::AWAIT:{require(f.async&&gen==none&&s.size()==1&&state.regions.empty()&&state.handlers.empty(),"await requires async, exact stack and no live region");
                        for(Id p=0;p<fl.global_base;++p)if(init[p])require(type_property(m,slots[p]),"unsuspendable live value");
                        auto future=plain();const auto& t=at(m.types,future.type);
                        require(t.kind==Kind::future&&a()<fl.lexical_count&&slots[a()]==future.type&&!init[a()],"pending slot type or initializedness mismatch");
                        const auto& resume=at(f.resumes,arg(i,2));require(resume.pending==a()&&resume.ready==b(),"resume state mismatch");
                        val(t.arg);edge(b(),state);break;}
                    case O::TASK_YIELD:{require(f.async&&gen==none&&s.empty()&&state.regions.empty()&&state.handlers.empty(),"yield requires empty stack and no region");
                        for(Id p=0;p<fl.global_base;++p)if(init[p])require(type_property(m,slots[p]),"unsuspendable live value");
                        const auto& resume=at(f.resumes,a());require(resume.pending==none,"yield state must have no pending slot");edge(resume.ready,state);break;}
                    case O::BOX:expect(a());val(find_type(m,Kind::own,a()));break;
                    case O::UNBOX:expect(find_type(m,Kind::own,a()));val(a());break;
                    case O::CLNEW_HEAP:case O::CLNEW_STACK:{const auto& target=at(m.functions,b());
                        require(a()==b(),"environment ID must match function");
                        args(target.captures);auto ty=find_type(m,closure_mode(arg(i,2)),b());
                        if(i.op==O::CLNEW_STACK){auto r=arg(i,3);require(!r||std::find(state.regions.begin(),state.regions.end(),r)!=state.regions.end(),"stack closure region inactive");Abstract x{ty};x.flavor=Flavor::region_closure;x.token=r;push(x);}
                        else {val(ty);}
                        break;}
                    case O::CALC_O:{no_external_loan();const auto& ts=at(m.signatures,a());args(ts.params);auto c=pop();require(c.flavor==Flavor::value||c.flavor==Flavor::region_closure,"expected closure");
                        const auto& t=at(m.types,c.type);require(closure_kind(t.kind)&&at(m.functions,t.arg).signature==a(),"closure signature mismatch");results(ts.results);break;}
                    case O::CALC_S:case O::CALC_M:{no_external_loan();const auto& ts=at(m.signatures,a());args(ts.params);
                        auto c=pop();const auto& t=at(m.types,c.type);
                        bool mut=i.op==O::CALC_M;
                        require((mut?(c.flavor==Flavor::exclusive||c.flavor==Flavor::ref_child_mut):
                           (c.flavor==Flavor::shared||c.flavor==Flavor::exclusive||c.flavor==Flavor::ref_child_shared||c.flavor==Flavor::ref_child_mut))&&
                           (t.kind==Kind::closure_shared||(mut&&t.kind==Kind::closure_mut))&&at(m.functions,t.arg).signature==a(),"borrowed closure signature/permission mismatch");
                        projected_live(c,true);push(c);results(ts.results);break;}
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
