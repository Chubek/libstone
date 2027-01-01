#pragma once
#include "verify.hpp"
#include "literals.hpp"
#include <functional>
#include <utility>
#include <memory>
#include <deque>
#include <new>
#include <atomic>
#include <map>
namespace p8code {
struct Channel;
struct SharedStorage;
struct GeneratorState;
struct GcNode;
struct ProcessResource;
struct EventRegistration;
struct TaskControl {bool cancel=false,done=false;};
struct CellLease;
struct SessionState {bool live[2]{true,true};};
struct NurseryState {std::vector<Id> children;bool cancel=false,exited=false;Id policy=0;};
enum class FutureAction : std::uint8_t {body,timer,send,recv,select,join,internal_join,nursery,lock,event,session_send,session_recv,process_wait};

struct Value {
    Id type=none;
    alignas(std::atomic_ref<Word>::required_alignment) Word bits=0;
    Id variant=none;
    Flavor flavor=Flavor::value;
    Id place=none;
    Word offset=0, length=0;
    Id token=none; Flavor previous=Flavor::value;
    std::vector<Id> path{};
    unsigned depth=1;
    std::vector<Value> fields;
    std::shared_ptr<Channel> channel;
    std::shared_ptr<SharedStorage> managed;
    std::shared_ptr<GeneratorState> generator;
    std::shared_ptr<GcNode> gc;
    std::shared_ptr<CellLease> cell_loan;
    std::shared_ptr<std::string> text;
    std::shared_ptr<ByteRegex> regex;
    std::shared_ptr<CommandPlan> command;
    std::shared_ptr<ProcessResource> process;
    std::shared_ptr<EventRegistration> event;
    std::shared_ptr<TaskControl> task_control;
    bool cancel_on_drop=false;
    bool guard_owner=false;
    std::shared_ptr<SessionState> session;
    Id role=0;
    bool sender=false;
    Word deadline=0;
    FutureAction action=FutureAction::body;
    std::shared_ptr<NurseryState> nursery;
    bool nursery_owner=false;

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
struct SharedStorage {Value payload;bool locked=false;std::size_t readers=0;bool writer=false;explicit SharedStorage(Value v):payload(std::move(v)){}};
struct GcNode {Value payload;explicit GcNode(Value v):payload(std::move(v)){}};
struct CellLease {std::shared_ptr<SharedStorage> storage;bool writer;CellLease(std::shared_ptr<SharedStorage> s,bool w):storage(std::move(s)),writer(w){if(w)storage->writer=true;else ++storage->readers;}
    ~CellLease(){if(writer)storage->writer=false;else --storage->readers;}};
inline void Value::release() noexcept {
    if(guard_owner&&managed)managed->locked=false;
    if(cancel_on_drop&&task_control&&!task_control->done)task_control->cancel=true;
    if(session)session->live[role]=false;
    if(nursery_owner&&nursery&&!nursery->exited)nursery->cancel=true;
    if(channel) {
        if(sender)--channel->senders;
        else {channel->receiver=false;channel->queue.clear();}
        channel.reset();
    }
}
struct Suspension {
        Id function=none, block=0;
        std::vector<std::optional<Value>> local;
        std::vector<Value> stack;
        std::optional<Value> pending;
        std::vector<std::pair<Id,Value>> defers;
        bool started=false, done=false;
    };
struct GeneratorState {Suspension frame;std::vector<Value> arguments;};
// Host authority is supplied by the embedding application, not by module bytes.
struct ProcessProvider {
    virtual ~ProcessProvider()=default;
    virtual std::optional<Word> spawn(const CommandPlan&)=0;
    virtual std::optional<std::int32_t> poll(Word process)=0;
    virtual std::optional<Word> take_pipe(Word process,Id stream)=0;
    virtual bool terminate(Word process)=0;
    virtual void close_process(Word process) noexcept=0;
    virtual void close_pipe(Word pipe) noexcept=0;
};
struct EventProvider {
    virtual ~EventProvider()=default;
    virtual std::optional<Word> register_wait(Id kind,Word registration)=0;
    virtual std::optional<Word> poll(Word token)=0;
    virtual void deregister(Word token) noexcept=0;
};
struct ProcessResource {
    std::shared_ptr<ProcessProvider> provider;Word id;Id authority;bool pipe,active=false;
    ProcessResource(std::shared_ptr<ProcessProvider> p,Word i,Id a,bool b):provider(std::move(p)),id(i),authority(a),pipe(b){}
    ~ProcessResource(){if(!active)return;if(pipe)provider->close_pipe(id);else provider->close_process(id);}
};
struct EventRegistration {
    std::shared_ptr<EventProvider> provider;Word token;bool active=false;
    EventRegistration(std::shared_ptr<EventProvider> p,Word t):provider(std::move(p)),token(t){}
    ~EventRegistration(){if(active)provider->deregister(token);}
};
struct HostServices {
    using Native=std::function<std::vector<Word>(const std::vector<Word>&)>;
    std::map<Id,Native> native;
    std::map<Id,std::shared_ptr<ProcessProvider>> processes;
    std::map<Id,std::shared_ptr<EventProvider>> events;
    std::function<bool()> wait; // trusted bounded host wait; false = no progress
    std::map<HostIntrinsic,HostIntrinsicCallback> intrinsics;
};
inline HostServices standard_host_services() {
    using I=HostIntrinsic;
    HostServices host;
    host.intrinsics.emplace(I::monotonic_ns,make_host_intrinsic(I::monotonic_ns));
    host.intrinsics.emplace(I::unix_seconds,make_host_intrinsic(I::unix_seconds));
    host.intrinsics.emplace(I::stdin_read_byte,make_host_intrinsic(I::stdin_read_byte,stdin));
    host.intrinsics.emplace(I::stdout_write_byte,make_host_intrinsic(I::stdout_write_byte,stdout));
    host.intrinsics.emplace(I::stderr_write_byte,make_host_intrinsic(I::stderr_write_byte,stderr));
    host.intrinsics.emplace(I::stdout_flush,make_host_intrinsic(I::stdout_flush,stdout));
    host.intrinsics.emplace(I::stderr_flush,make_host_intrinsic(I::stderr_flush,stderr));
    return host;
}
inline std::memory_order host_order(Id x){
    switch(x){case 0:return std::memory_order_seq_cst;case 1:return std::memory_order_relaxed;case 2:return std::memory_order_acquire;case 3:return std::memory_order_release;case 4:return std::memory_order_acq_rel;default:throw Error("invalid memory order");}
}
struct Limits {
    std::uint64_t fuel=100000;
    std::uint64_t constructed_fields=100000; // cumulative, including empty aggregate allocation
    unsigned call_depth=64;
    unsigned value_depth=128;
};
struct Execution { std::vector<Value> results; std::uint64_t steps=0, virtual_time=0; };
namespace detail { struct MachinaProgram; }
class Interpreter {
    const Module& m_;
    Limits limits_;
    const HostServices* host_=nullptr;
    bool running_=false;
    std::uint64_t steps_=0, fields_=0, virtual_time_=0;
    std::map<Id,std::shared_ptr<const detail::MachinaProgram>> machina_programs_;
    std::optional<std::vector<Value>> execute_machina(Id function,const std::vector<Value>& arguments,unsigned depth);
    enum class TaskStatus { running,done,cancelled };
    struct Task {
        Suspension frame;
        std::vector<Value> arguments;
        std::optional<Value> result;
        TaskStatus status=TaskStatus::running;
        std::shared_ptr<TaskControl> control=std::make_shared<TaskControl>();
        bool cancel=false;
        Id logical=0,child=none;
        std::shared_ptr<NurseryState> membership;
        std::shared_ptr<Channel> actor;
        Id actor_type=none;
    };
    std::deque<Task> tasks_;
    std::vector<std::shared_ptr<GcNode>> gc_heap_;
    void collect(){
        std::map<const GcNode*,std::size_t> ids;for(std::size_t i=0;i<gc_heap_.size();++i)ids.emplace(gc_heap_[i].get(),i);
        std::vector<std::vector<std::size_t>> edges(gc_heap_.size());std::vector<std::size_t> incoming(gc_heap_.size());
        for(std::size_t i=0;i<gc_heap_.size();++i){std::vector<const Value*> todo{&gc_heap_[i]->payload};while(!todo.empty()){
            auto v=todo.back();todo.pop_back();
            if(v->gc){auto it=ids.find(v->gc.get());if(it!=ids.end()){edges[i].push_back(it->second);++incoming[it->second];}}
            for(const auto& x:v->fields)todo.push_back(&x);
        }}
        std::vector<bool> marked(gc_heap_.size());std::vector<std::size_t> todo;
        for(std::size_t i=0;i<gc_heap_.size();++i)if(static_cast<std::size_t>(gc_heap_[i].use_count())>incoming[i]+1)todo.push_back(i);
        while(!todo.empty()){auto i=todo.back();todo.pop_back();if(marked[i])continue;marked[i]=true;for(auto j:edges[i])todo.push_back(j);}
        for(std::size_t i=gc_heap_.size();i>0;--i)if(!marked[i-1])gc_heap_.erase(gc_heap_.begin()+static_cast<std::ptrdiff_t>(i-1));
    }
    using Storage=std::vector<std::optional<Value>>;
    Storage globals_,tls_;
    std::map<Id,Storage> tasklocals_;
    Value constant_value(Id t,Id c){Value v(t,m_.constants[c].bits);if(m_.types[t].kind==Kind::utf8)v.text=std::make_shared<std::string>(m_.texts[v.bits]);return v;}
    Storage init_storage(const std::vector<StorageDecl>& decls) {
        Storage s(decls.size());for(std::size_t i=0;i<decls.size();++i)if(decls[i].initial!=none)s[i].emplace(constant_value(decls[i].type,decls[i].initial));return s;
    }
    Storage& task_storage(){
        auto logical=tasks_.empty()?0:tasks_[current_].logical;
        auto it=tasklocals_.find(logical);if(it==tasklocals_.end())it=tasklocals_.emplace(logical,init_storage(m_.tasklocals)).first;return it->second;
    }
    Id current_=0;
    Value packed(Id t,std::vector<Value> v={},Id tag=none) {
        require(fields_<=limits_.constructed_fields&&v.size()+1<=limits_.constructed_fields-fields_,"aggregate allocation budget exhausted");
        fields_+=v.size()+1;Value x(t);x.variant=tag;
        for(const auto& y:v)x.depth=std::max(x.depth,y.depth+1);
        require(x.depth<=limits_.value_depth,"value nesting budget exhausted");
        x.fields=std::move(v);return x;
    }
    static std::vector<Value> one(Value x){std::vector<Value> v;v.push_back(std::move(x));return v;}
    static std::vector<Value> two(Value x,Value y){auto v=one(std::move(x));v.push_back(std::move(y));return v;}
    Id spawn(Value future,std::shared_ptr<NurseryState> membership={},Id logical=none) {
        require(tasks_.size()<max_items,"scheduler task limit");
        Id id=static_cast<Id>(tasks_.size());Task t;t.logical=logical==none?id:logical;t.membership=std::move(membership);
        if(future.action==FutureAction::body){t.frame.function=static_cast<Id>(future.bits);t.arguments=std::move(future.fields);}
        else t.frame.pending.emplace(std::move(future));
        tasks_.push_back(std::move(t));return id;
    }
    void cancel_task(Id id) {
        auto& t=tasks_.at(id);if(t.status!=TaskStatus::running)return;
        t.cancel=true;t.control->cancel=true;if(t.child!=none)cancel_task(t.child);
    }
    void finish(Task& t,Value value) {
        t.frame.pending.reset();t.child=none;
        if(t.frame.function==none){t.result.emplace(std::move(value));t.status=TaskStatus::done;t.control->done=true;if(&tasks_[t.logical]==&t)tasklocals_.erase(t.logical);}
        else t.frame.stack=one(std::move(value));
    }
    Value send_done(Value& op,bool committed,Id tag=0) {
        auto tx=std::move(op.fields[0]);auto t=m_.types[tx.type].arg;auto payload=std::move(op.fields[1]);
        auto endpoint=m_.types[tx.type].kind;auto status=packed(send_status(m_,t),committed?std::vector<Value>{}:one(std::move(payload)),tag);
        return packed(send_result(m_,t,endpoint),two(std::move(tx),std::move(status)));
    }
    Value recv_done(Value& op,std::optional<Value> payload) {
        auto rx=std::move(op.fields[0]);auto t=m_.types[rx.type].arg;
        auto endpoint=m_.types[rx.type].kind;auto opt=payload?packed(option_type(m_,t),one(std::move(*payload)),1):packed(option_type(m_,t),{},0);
        return packed(recv_result(m_,t,endpoint),two(std::move(rx),std::move(opt)));
    }
    Value select_done(Value& op,std::size_t n,Value result) {
        auto choice=m_.types[op.type].arg;
        std::vector<Value> v=one(std::move(result));
        for(std::size_t j=0;j<op.fields.size();++j)if(j!=n)v.push_back(std::move(op.fields[j]));
        return packed(choice,std::move(v),static_cast<Id>(n));
    }
    struct Partner {Task* task=nullptr;Value* op=nullptr;std::size_t choice=0;};
    Partner partner(Task& current,Value& operation) {
        auto desired=operation.action==FutureAction::send?FutureAction::recv:FutureAction::send;
        for(auto& t:tasks_)if(&t!=&current&&t.status==TaskStatus::running&&!t.cancel&&!t.control->cancel&&
           !(t.membership&&t.membership->cancel)&&t.frame.pending) {
            auto& op=*t.frame.pending;
            auto matches=[&](Value& x){return x.action==desired&&x.fields[0].channel==operation.fields[0].channel;};
            if(op.action==FutureAction::select) {
                for(std::size_t i=0;i<op.fields.size();++i)if(matches(op.fields[i]))return {&t,&op.fields[i],i};
            }else if(matches(op))return {&t,&op,0};
        }
        return {};
    }
    std::optional<Value> poll_offer(Task& task,Value& op) {
        if(op.action==FutureAction::timer) {
            if(virtual_time_>=op.deadline)return Value(unit_type(m_));
            return {};
        }
        auto& ch=*op.fields[0].channel;
        if(op.action==FutureAction::send) {
            if(!ch.receiver)return send_done(op,false,2);
            if(ch.capacity&&ch.queue.size()<ch.capacity){ch.queue.push_back(std::move(op.fields[1]));return send_done(op,true);}
        }else {
            require(op.action==FutureAction::recv,"bad communication operation");
            if(!ch.queue.empty()){auto payload=std::move(ch.queue.front());ch.queue.pop_front();return recv_done(op,std::move(payload));}
            if(!ch.senders)return recv_done(op,{});
        }
        // A zero-capacity handoff (or an empty/full queue) commits both waiters
        // atomically in the single scheduler thread. No copy of the message.
        auto other=partner(task,op);
        if(!other.task)return {};
        // With a nonempty buffered queue a receiver must take the oldest item.
        // Only pair directly when the queue is empty.
        if(!ch.queue.empty())return {};
        Value mine, theirs;
        if(op.action==FutureAction::send){
            auto payload=std::move(op.fields[1]);mine=send_done(op,true);theirs=recv_done(*other.op,std::move(payload));
        }else{
            auto payload=std::move(other.op->fields[1]);theirs=send_done(*other.op,true);mine=recv_done(op,std::move(payload));
        }
        auto& pending=*other.task->frame.pending;
        if(pending.action==FutureAction::select)theirs=select_done(pending,other.choice,std::move(theirs));
        finish(*other.task,std::move(theirs));
        return mine;
    }
    Value session_success(Value& op,std::optional<Value> received={}) {
        auto result=m_.types[op.type].arg;auto endpoint=std::move(op.fields[0]);const auto& et=m_.types[endpoint.type];
        endpoint.type=session_type(m_,et.arg,et.variants[0][0]+1,et.variants[0][1]);
        auto v=one(std::move(endpoint));if(received)v.push_back(std::move(*received));return packed(result,std::move(v),0);
    }
    std::optional<Value> poll_session(Task& task,Value& op) {
        auto& endpoint=op.fields[0];auto session=endpoint.session;
        if(!session->live[1-endpoint.role])return packed(m_.types[op.type].arg,{},1);
        auto opposite=op.action==FutureAction::session_send?FutureAction::session_recv:FutureAction::session_send;
        for(auto& peer:tasks_)if(&peer!=&task&&peer.status==TaskStatus::running&&!peer.cancel&&!peer.control->cancel&&!(peer.membership&&peer.membership->cancel)&&peer.frame.pending) {
            auto& other=*peer.frame.pending;
            if(other.action!=opposite||other.fields[0].session!=session)continue;
            require(m_.types[endpoint.type].variants[0][0]==m_.types[other.fields[0].type].variants[0][0],"session position mismatch");
            Value mine,theirs;
            if(op.action==FutureAction::session_send){auto payload=std::move(op.fields[1]);mine=session_success(op);theirs=session_success(other,std::move(payload));}
            else{auto payload=std::move(other.fields[1]);theirs=session_success(other);mine=session_success(op,std::move(payload));}
            finish(peer,std::move(theirs));return mine;
        }
        return {};
    }
    std::optional<Value> poll(Task& t) {
        auto& op=*t.frame.pending;
        switch(op.action) {
        case FutureAction::body:{Value f=std::move(op);auto result_type=f.type;
            auto child=spawn(std::move(f),{},t.logical);t.child=child;
            t.frame.pending.emplace(result_type,child);t.frame.pending->action=FutureAction::internal_join;t.frame.pending->task_control=tasks_[child].control;t.frame.pending->cancel_on_drop=true;return {};}
        case FutureAction::timer:case FutureAction::send:case FutureAction::recv:return poll_offer(t,op);
        case FutureAction::session_send:case FutureAction::session_recv:return poll_session(t,op);
        case FutureAction::select:
            for(std::size_t i=0;i<op.fields.size();++i)if(auto v=poll_offer(t,op.fields[i]))return select_done(op,i,std::move(*v));
            return {};
        case FutureAction::join:case FutureAction::internal_join:{
            auto& child=tasks_.at(static_cast<Id>(op.bits));if(child.status==TaskStatus::running)return {};
            if(op.action==FutureAction::internal_join){require(child.status==TaskStatus::done&&child.result.has_value(),"awaited body cancelled");auto v=std::move(*child.result);child.result.reset();return v;}
            auto type=m_.types[op.type].arg;
            if(child.status==TaskStatus::cancelled)return packed(type,{},2);
            require(child.result.has_value(),"joined task already consumed");
            auto v=std::move(*child.result);child.result.reset();return packed(type,one(std::move(v)),0);}
        case FutureAction::event:{auto value=op.event->provider->poll(op.event->token);if(!value)return {};return Value(u64,*value);}
        case FutureAction::process_wait:{auto& p=op.fields[0];auto status=p.process->provider->poll(p.process->id);if(!status)return {};
            return packed(m_.types[op.type].arg,two(std::move(p),Value(i32,static_cast<std::uint32_t>(*status))));}
        case FutureAction::lock:{auto& lease=op.fields[0];if(lease.managed->locked)return {};
            lease.managed->locked=true;Value guard(m_.types[op.type].arg);guard.managed=std::move(lease.managed);guard.guard_owner=true;return guard;}
        case FutureAction::nursery:{
            auto n=op.fields[0].nursery;for(auto id:n->children)if(tasks_[id].status==TaskStatus::running)return {};
            n->exited=true;return Value(unit_type(m_));}
        default:throw Error("unsupported future action");
        }
    }
    std::optional<Word> next_deadline()const {
        std::optional<Word> deadline;
        auto timer=[&](const Value& v){if(v.action==FutureAction::timer&&v.deadline>virtual_time_&&(!deadline||v.deadline<*deadline))deadline=v.deadline;};
        for(const auto& t:tasks_)if(t.status==TaskStatus::running&&t.frame.pending){
            auto& op=*t.frame.pending;timer(op);if(op.action==FutureAction::select)for(const auto& x:op.fields)timer(x);
        }return deadline;
    }
    std::vector<Value> execute(Id function,std::vector<Value> arguments,
                               std::vector<Value> captures,unsigned depth,std::vector<Value>* retained=nullptr,Suspension* suspended=nullptr) {
        require(depth<=limits_.call_depth,"call depth exhausted");
        using O=Opcode;
        for(;;) {
            if(!suspended&&!retained&&captures.empty())
                if(auto result=execute_machina(function,arguments,depth))return std::move(*result);
            const auto& f=m_.functions[function];const auto& sig=m_.signatures[f.signature];
            const auto fl=layout(m_,f);const auto& frame=fl.types;
            std::vector<std::optional<Value>> local(frame.size());
            std::size_t next=0;
            std::vector<Value> s;
            std::vector<std::pair<Id,Value>> defers;
            std::vector<Id> regions;
            std::vector<std::pair<Id,std::size_t>> handlers;
            if(suspended&&suspended->started) {
                local=std::move(suspended->local);s=std::move(suspended->stack);defers=std::move(suspended->defers);
            } else {
                for(auto& x:arguments)local[next++].emplace(std::move(x));
                for(auto& x:captures)local[next++].emplace(std::move(x));
                if(suspended)suspended->started=true;
            }
            auto pop=[&](){auto x=std::move(s.back());s.pop_back();return x;};
            auto push=[&](Value x){s.push_back(std::move(x));};
            auto slot=[&](Id p)->std::optional<Value>&{
                if(p>=fl.task_base)return task_storage().at(p-fl.task_base);
                if(p>=fl.tls_base)return tls_.at(p-fl.tls_base);
                if(p>=fl.global_base)return globals_.at(p-fl.global_base);
                return local.at(p);
            };
            auto take=[&](Id l){auto& v=slot(l);require(v.has_value(),"take of uninitialized storage");auto x=std::move(*v);v.reset();return x;};
            auto copy=[&](const Value& x){
                // Only scalars and explicit shared loan tokens are duplicated.
                require(x.fields.empty(),"internal non-Copy value");
                Value y(x.type,x.bits);y.flavor=x.flavor;y.place=x.place;y.variant=x.variant;y.offset=x.offset;y.length=x.length;y.token=x.token;y.previous=x.previous;y.path=x.path;y.cell_loan=x.cell_loan;y.text=x.text;y.regex=x.regex;y.command=x.command;return y;
            };
            auto target=[&](const Value& x)->Value&{
                Value* v=nullptr;if(x.cell_loan)v=&x.cell_loan->storage->payload;else {require(slot(x.place).has_value(),"uninitialized place");v=&*slot(x.place);}
                for(auto n:x.path){if(v->managed&&n==0)v=&v->managed->payload;else if(v->gc&&n==0)v=&v->gc->payload;else {require(n<v->fields.size(),"projected index out of bounds");v=&v->fields[n];}}
                return *v;
            };
            auto take_place=[&](const Value& x){if(x.path.empty()&&!x.cell_loan)return take(x.place);auto& v=target(x);auto y=std::move(v);v=Value{};return y;};
            auto store_place=[&](const Value& x,Value y){if(x.path.empty()&&!x.cell_loan)slot(x.place).emplace(std::move(y));else {
                target(x)=std::move(y);auto recount=[&](auto&& self,Value& v,unsigned d)->unsigned{
                    require(d<=limits_.value_depth,"projected value depth limit");v.depth=1;
                    for(auto& child:v.fields)v.depth=std::max(v.depth,1+self(self,child,d+1));
                    return v.depth;};
                if(x.cell_loan)recount(recount,x.cell_loan->storage->payload,1);else recount(recount,*slot(x.place),1);
            }};
            auto pop_many=[&](std::size_t n) {
                std::vector<Value> v(n);for(std::size_t k=n;k>0;--k)v[k-1]=pop();return v;
            };
            auto extend=[&](std::vector<Value> v){for(auto& x:v)push(std::move(x));};
            auto pack=[&](Id t,std::vector<Value> v,Id tag=none){return packed(t,std::move(v),tag);};
            Id block=suspended?suspended->block:0;std::size_t pc=0;bool tail=false;
            auto jump=[&](Id b){block=b;pc=0;};
            auto run_defers=[&](Id scope){
                for(std::size_t j=defers.size();j>0;--j)if(defers[j-1].first==scope){
                    auto c=std::move(defers[j-1].second);defers.erase(defers.begin()+static_cast<std::ptrdiff_t>(j-1));execute(m_.types[c.type].arg,{},std::move(c.fields),depth+1);
                }
            };
            auto leave=[&](Id region){run_defers(region);for(Id p=0;p<fl.global_base;++p)if(fl.region[p]==region)local[p].reset();regions.pop_back();};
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
                case O::NOP:break;case O::SAFEPOINT:collect();break;
                case O::TRAP:throw Error("explicit trap "+std::to_string(a()));
                case O::STP:case O::RET:case O::A_RET:case O::GEN_RET:
                    run_defers(0);
                    if(suspended)suspended->done=true;
                    if(retained)for(std::size_t k=0;k<f.captures.size();++k)retained->push_back(take(static_cast<Id>(sig.params.size()+k)));
                    return s;
                case O::LDC:push(constant_value(a(),b()));break;
                case O::LDI:push(Value(a(),static_cast<Word>(i.args[1])&mask(m_.types[a()].arg)));break;
                case O::DUP:push(copy(s.back()));break;
                case O::SWAP:{auto y=pop(),x=pop();push(std::move(y));push(std::move(x));break;}
                case O::ROT:{auto z=pop(),y=pop(),x=pop();push(std::move(y));push(std::move(z));push(std::move(x));break;}
                case O::POP:case O::DROP:case O::BEND:(void)pop();break;
                case O::LOD:case O::UPLOD:case O::FRAME_LOD:push(copy(*local[i.op==O::LOD?b():i.op==O::FRAME_LOD?a():cap()]));break;
                case O::TAK:case O::UPTAK:case O::FRAME_TAK:push(take(i.op==O::TAK?b():i.op==O::FRAME_TAK?a():cap()));break;
                case O::STR:case O::UPSTR:case O::FRAME_STR:local[i.op==O::STR?b():i.op==O::FRAME_STR?a():cap()].emplace(pop());break;
                case O::REPL:case O::UPREPL:case O::FRAME_REPL:{auto p=i.op==O::REPL?b():i.op==O::FRAME_REPL?a():cap();auto y=pop();push(take(p));local[p].emplace(std::move(y));break;}
                case O::GLOD:case O::GSTR:case O::GTAK:case O::GREPL:case O::GLDA:case O::TLS_LDA:case O::TASK_LDA:{
                    auto p=(i.op==O::TLS_LDA?fl.tls_base:i.op==O::TASK_LDA?fl.task_base:fl.global_base)+a();
                    if(i.op==O::GLDA||i.op==O::TLS_LDA||i.op==O::TASK_LDA){Value v(frame[p]);v.flavor=Flavor::place;v.place=p;push(std::move(v));}
                    else if(i.op==O::GLOD){require(slot(p).has_value(),"load of uninitialized global");push(copy(*slot(p)));}
                    else if(i.op==O::GTAK)push(take(p));
                    else {auto y=pop();if(i.op==O::GREPL)push(take(p));else require(!slot(p).has_value(),"initialize live global");slot(p).emplace(std::move(y));}
                    break;}
                case O::LDA:case O::UPLDA:{auto p=i.op==O::LDA?b():cap();Value x(frame[p]);x.flavor=Flavor::place;x.place=p;push(std::move(x));break;}
                case O::P_LOD:{auto x=pop();push(copy(target(x)));break;}
                case O::P_TAK:push(take_place(pop()));break;
                case O::P_STR:case O::P_REPL:{auto y=pop(),x=pop();if(i.op==O::P_REPL)push(take_place(x));
                    else require(x.path.empty()?!slot(x.place).has_value():target(x).type==none,"initialize live place");
                    store_place(x,std::move(y));break;}
                case O::P_FIELD:case O::P_INDEX:case O::ADT_FIELD:{
                    auto index=i.op==O::P_INDEX?pop().bits:i.op==O::ADT_FIELD?b():a();auto x=pop();auto& v=target(x);
                    require((v.guard_owner&&v.managed&&index==0)||index<v.fields.size(),"place projection out of bounds");
                    if(i.op==O::ADT_FIELD)require(v.variant==a(),"sum place discriminator mismatch");
                    x.path.push_back(static_cast<Id>(index));x.type=i.op==O::P_INDEX?a():i.op==O::P_FIELD?(m_.types[x.type].kind==Kind::guard?m_.types[x.type].arg:m_.types[x.type].variants[0][a()]):m_.types[x.type].variants[a()][b()];push(std::move(x));break;}
                case O::BRS:case O::BRM:case O::BINIT:{auto x=pop();
                    auto initialized=x.path.empty()?slot(x.place).has_value():target(x).type!=none;require(initialized==(i.op!=O::BINIT),"borrow initializedness mismatch");
                    x.flavor=i.op==O::BRS?Flavor::shared:i.op==O::BRM?Flavor::exclusive:Flavor::builder;push(std::move(x));break;}
                case O::BCLONE:push(copy(s.back()));break;
                case O::RLOD:{auto x=pop();auto y=copy(target(x));push(std::move(x));push(std::move(y));break;}
                case O::RREPL:{auto y=pop(),x=pop();auto old=take_place(x);store_place(x,std::move(y));push(std::move(x));push(std::move(old));break;}
                case O::RINIT:{auto y=pop(),x=pop();require(x.path.empty()?!slot(x.place).has_value():target(x).type==none,"initialize live loan");store_place(x,std::move(y));x.flavor=Flavor::exclusive;push(std::move(x));break;}
                case O::BREB:{auto parent=pop();auto child=copy(parent);child.flavor=a()?Flavor::ref_child_mut:Flavor::ref_child_shared;
                    parent.previous=parent.flavor;parent.flavor=Flavor::ref_parent;push(std::move(parent));push(std::move(child));break;}
                case O::R_FIELD:case O::R_INDEX:{
                    auto index=i.op==O::R_INDEX?pop().bits:a();auto parent=pop(),child=copy(parent);
                    bool slice=parent.flavor==Flavor::slice_mut||parent.flavor==Flavor::slice_shared;
                    if(slice){require(index<parent.length,"slice reborrow bounds");index+=parent.offset;}
                    require((index==0&&(target(parent).managed||target(parent).gc))||index<target(parent).fields.size(),"reborrow bounds");child.path.push_back(static_cast<Id>(index));
                    child.type=i.op==O::R_INDEX?a():m_.types[parent.type].kind==Kind::record?m_.types[parent.type].variants[0][a()]:m_.types[parent.type].arg;
                    child.flavor=parent.flavor==Flavor::exclusive||parent.flavor==Flavor::slice_mut?Flavor::ref_child_mut:Flavor::ref_child_shared;
                    if(i.op==O::R_FIELD&&(m_.types[parent.type].kind==Kind::rc||m_.types[parent.type].kind==Kind::arc||m_.types[parent.type].kind==Kind::gc))child.flavor=Flavor::ref_child_shared;
                    parent.previous=parent.flavor;parent.flavor=Flavor::ref_parent;push(std::move(parent));push(std::move(child));break;}
                case O::BJOIN:{(void)pop();auto x=pop();x.flavor=x.previous;x.previous=Flavor::value;push(std::move(x));break;}
                case O::REG_ENTER:regions.push_back(a());break;
                case O::REG_LEAVE:leave(a());break;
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
                    x.length=target(x).fields.size();push(std::move(x));break;}
                case O::SLICE_MAKE:{auto x=pop();x.length=target(x).fields.size();x.type=a();x.flavor=x.flavor==Flavor::shared?Flavor::slice_shared:Flavor::slice_mut;push(std::move(x));break;}
                case O::SLICE_SUB:{auto n=pop().bits,start=pop().bits;auto x=pop();
                    require(start<=x.length&&n<=x.length-start,"slice bounds");x.offset+=start;x.length=n;push(std::move(x));break;}
                case O::SLICE_LEN:{auto n=s.back().length;push(Value(u64,n));break;}
                case O::SLICE_GET:{auto index=pop().bits;auto x=pop();require(index<x.length,"slice index out of bounds");
                    auto y=copy(target(x).fields[static_cast<std::size_t>(x.offset+index)]);push(std::move(x));push(std::move(y));break;}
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
                    timer.action=FutureAction::timer;timer.deadline=time;push(std::move(timer));break;}
                case O::CLONE:{auto& v=s.back();auto x=copy(v);x.managed=v.managed;x.gc=v.gc;if(v.channel){require(v.sender&&m_.types[v.type].kind==Kind::actor_ref,"invalid endpoint clone");x.channel=v.channel;x.sender=true;++x.channel->senders;}push(std::move(x));break;}
                case O::RC_NEW:case O::ARC_NEW:case O::CELL_NEW:case O::MUTEX_NEW:{
                    auto value=pop();require(fields_<limits_.constructed_fields,"managed allocation budget");++fields_;
                    auto kind=i.op==O::RC_NEW?Kind::rc:i.op==O::ARC_NEW?Kind::arc:i.op==O::CELL_NEW?Kind::cell:Kind::mutex;
                    Value v(find_type(m_,kind,a()));v.managed=std::make_shared<SharedStorage>(std::move(value));push(std::move(v));break;}
                case O::GC_NEW:{auto value=pop();require(fields_<limits_.constructed_fields,"GC allocation budget");++fields_;
                    if(gc_heap_.size()>=max_items)collect();
                    require(gc_heap_.size()<max_items,"GC live object limit");
                    Value v(find_type(m_,Kind::gc,a()));v.gc=std::make_shared<GcNode>(std::move(value));gc_heap_.push_back(v.gc);push(std::move(v));break;}
                case O::CELL_BORROW:{auto x=pop();auto storage=target(x).managed;require(storage!=nullptr,"invalid cell");
                    auto t=m_.types[x.type].arg;auto result=find_type(m_,Kind::cell_result,t);
                    if(storage->writer||(a()!=0&&storage->readers)){push(pack(result,{},1));break;}
                    Value loan(t);loan.place=x.place;loan.flavor=a()?Flavor::exclusive:Flavor::shared;loan.cell_loan=std::make_shared<CellLease>(std::move(storage),a()!=0);
                    push(pack(result,one(std::move(loan)),0));break;}
                case O::PIN_NEW:{auto v=pop();v.type=find_type(m_,Kind::pinned,v.type);push(std::move(v));break;}
                case O::PIN_INTO:{auto v=pop();v.type=find_type(m_,Kind::own,a());push(std::move(v));break;}
                case O::LOCK:{auto v=pop();auto type=find_type(m_,Kind::guard,m_.types[v.type].arg);
                    auto fvalue=pack(find_type(m_,Kind::future,type),one(std::move(v)));fvalue.action=FutureAction::lock;push(std::move(fvalue));break;}
                case O::UNLOCK:{auto g=pop();require(g.guard_owner&&g.managed&&g.managed->locked,"invalid mutex guard");
                    g.managed->locked=false;g.guard_owner=false;Value lease(find_type(m_,Kind::mutex,m_.types[g.type].arg));lease.managed=std::move(g.managed);push(std::move(lease));break;}
                case O::AT_LOAD:case O::AT_STORE:case O::AT_CAS:case O::AT_RMW:{
                    Word desired=i.op==O::AT_LOAD?0:pop().bits,old=i.op==O::AT_CAS?pop().bits:0;
                    auto x=pop();auto type=m_.types[a()].arg;auto& v=target(x);std::atomic_ref<Word> atomic(v.bits);bool exchanged=false;
                    if(i.op==O::AT_LOAD)old=atomic.load(host_order(b()));
                    else if(i.op==O::AT_STORE)atomic.store(desired,host_order(b()));
                    else if(i.op==O::AT_CAS)exchanged=atomic.compare_exchange_strong(old,desired,host_order(b()),host_order(arg(i,2)));
                    else {old=atomic.load(std::memory_order_relaxed);Word next;do {
                        if(b()==5)next=desired;
                        else {auto operation=b()==0?O::ADD:b()==1?O::SUB:b()==2?O::BAND:b()==3?O::BOR:O::BXOR;
                            if(type==boolean){require(b()>=2,"boolean atomic arithmetic");next=operation==O::BAND?old&desired:operation==O::BOR?old|desired:old^desired;}
                            else next=evaluate(operation,m_.types[type],old,desired,1);}
                    }while(!atomic.compare_exchange_weak(old,next,host_order(arg(i,2)),std::memory_order_relaxed));}
                    push(std::move(x));if(i.op==O::AT_CAS)push(Value(boolean,exchanged));if(i.op!=O::AT_STORE)push(Value(type,old));break;}
                case O::FENCE:std::atomic_thread_fence(host_order(a()));break;
                case O::ORD:{auto x=pop();push(Value(i64,x.bits));break;}
                case O::CHR:{auto x=pop().bits;auto t=m_.types[a()];require(t.arg==8?x<=255:x<=0x10ffff&&!(x>=0xd800&&x<=0xdfff),"invalid character");push(Value(a(),x));break;}
                case O::TRY:handlers.push_back({a(),regions.size()});break;
                case O::ENDTRY:handlers.pop_back();break;
                case O::RAISE:{auto exception=pop();auto h=handlers.back();handlers.pop_back();while(regions.size()>h.second)leave(regions.back());push(std::move(exception));jump(m_.handlers[h.first].block);break;}
                case O::DEFER:defers.emplace_back(a(),pop());break;
                case O::A_POLL:{(void)pop();auto future=pop();auto type=unique_sum(m_,{{future.type},{m_.types[future.type].arg}});
                    Task probe;probe.logical=tasks_[current_].logical;probe.frame.pending.emplace(std::move(future));auto result=poll(probe);
                    if(result)push(pack(type,one(std::move(*result)),1));else push(pack(type,one(std::move(*probe.frame.pending)),0));break;}
                case O::EVENT_WAIT:{auto registration=pop().bits;auto cap=pop();require(host_&&host_->events.count(static_cast<Id>(cap.bits)),"event capability denied");
                    auto provider=host_->events.at(static_cast<Id>(cap.bits));require(provider!=nullptr,"no event provider");
                    auto lease=std::make_shared<EventRegistration>(provider,0);auto token=provider->register_wait(a(),registration);require(token.has_value(),"event registration refused");lease->token=*token;lease->active=true;
                    Value future(find_type(m_,Kind::future,u64));future.action=FutureAction::event;future.event=std::move(lease);push(std::move(cap));push(std::move(future));break;}
                case O::PROC_SPAWN:{auto command=pop(),cap=pop();require(cap.bits==a()&&host_&&host_->processes.count(a()),"process capability denied");auto provider=host_->processes.at(a());require(provider!=nullptr,"no process provider");
                    auto owner=std::make_shared<ProcessResource>(provider,0,a(),false);auto result=provider->spawn(*command.command);if(result){owner->id=*result;owner->active=true;}auto type=unique_sum(m_,{{singleton(m_,Kind::process)},{i32}});push(std::move(cap));
                    if(result){Value p(singleton(m_,Kind::process));p.process=std::move(owner);push(pack(type,one(std::move(p)),0));}
                    else {push(pack(type,one(Value(i32,1)),1));}break;}
                case O::PROC_WAIT:{auto p=pop();auto type=find_type(m_,Kind::future,unique_record(m_,{p.type,i32}));auto future=pack(type,one(std::move(p)));future.action=FutureAction::process_wait;push(std::move(future));break;}
                case O::PROC_PIPE:{auto p=pop();auto resource=p.process;auto owner=std::make_shared<ProcessResource>(resource->provider,0,resource->authority,true);auto handle=resource->provider->take_pipe(resource->id,a());if(handle){owner->id=*handle;owner->active=true;}auto type=unique_sum(m_,{{singleton(m_,Kind::pipe)},{i32}});push(std::move(p));
                    if(handle){Value pipe(singleton(m_,Kind::pipe));pipe.process=std::move(owner);push(pack(type,one(std::move(pipe)),0));}
                    else {push(pack(type,one(Value(i32,1)),1));}break;}
                case O::PROC_TERMINATE:{auto p=pop(),cap=pop();require(host_&&cap.bits==p.process->authority&&host_->processes.count(static_cast<Id>(cap.bits))&&host_->processes.at(static_cast<Id>(cap.bits))==p.process->provider,"terminate capability denied");
                    bool ok=p.process->provider->terminate(p.process->id);push(std::move(cap));push(std::move(p));auto type=unique_sum(m_,{{},{i32}});
                    push(ok?pack(type,{},0):pack(type,one(Value(i32,1)),1));break;}
                case O::CAL_NATIVE:{
                    require(host_&&host_->native.count(a()),"native import capability not granted");const auto& ts=m_.signatures[m_.imports[a()]];
                    auto values=pop_many(ts.params.size());std::vector<Word> words;for(const auto& v:values)words.push_back(v.bits);
                    auto result=host_->native.at(a())(words);require(result.size()==ts.results.size(),"native result arity mismatch");
                    for(std::size_t j=0;j<result.size();++j){
                        auto type=m_.types[ts.results[j]];
                        if(type.kind==Kind::process_cap)require(result[j]<none&&host_->processes.count(static_cast<Id>(result[j]))&&host_->processes.at(static_cast<Id>(result[j])),"native process authority absent");
                        else if(type.kind==Kind::event_cap)require(result[j]<none&&host_->events.count(static_cast<Id>(result[j]))&&host_->events.at(static_cast<Id>(result[j])),"native event authority absent");
                        else require(!(result[j]&~mask(type.arg)),"noncanonical native result");
                        push(Value(ts.results[j],result[j]));}break;}
                case O::CAL_HOST:{
                    const auto* intrinsic=lookup_host_intrinsic(a());
                    require(host_&&host_->intrinsics.count(intrinsic->id),"host intrinsic capability not granted");
                    const auto& callback=host_->intrinsics.at(intrinsic->id);
                    require(bool(callback),"host intrinsic callback absent");
                    const Word argument=intrinsic->parameter==none?0:pop().bits;
                    const Word result=callback(argument);
                    require((result&~mask(m_.types[intrinsic->result].arg))==0,"noncanonical host intrinsic result");
                    if(intrinsic->id==HostIntrinsic::stdin_read_byte)
                        require(result<=255||result==host_read_eof||result==host_read_error,"invalid host byte read result");
                    push(Value(intrinsic->result,result));break;}
                case O::CALV:{auto f=m_.witnesses[b()].methods[arg(i,2)];auto av=pop_many(m_.signatures[a()].params.size());extend(execute(f,std::move(av),{},depth+1));break;}
                case O::RX_COMPILE:{
                    auto flags=pop().bits;auto input=pop();auto type=unique_sum(m_,{{singleton(m_,Kind::regex)},{i32}});std::optional<ByteRegex> regex;
                    try{require(flags==0,"unsupported regex flags");regex=ByteRegex::compile(*input.text);}catch(const Error&){}
                    if(regex){Value r(singleton(m_,Kind::regex));r.regex=std::make_shared<ByteRegex>(std::move(*regex));push(pack(type,one(std::move(r)),0));}
                    else {push(pack(type,one(Value(i32,1)),1));}
                    break;}
                case O::RX_ISMATCH:case O::RX_FIND:{auto input=pop(),regex=pop();auto match=regex.regex->find(*input.text);
                    push(std::move(regex));push(std::move(input));if(i.op==O::RX_ISMATCH)push(Value(boolean,match.has_value()));
                    else {auto record=unique_record(m_,{u64,u64});auto opt=option_type(m_,record);if(match)push(pack(opt,one(pack(record,two(Value(u64,match->begin),Value(u64,match->end)))),1));else push(pack(opt,{},0));}break;}
                case O::CMD_BIND:{auto args=pop_many(m_.types[a()].variants[0].size());auto desc_value=pop();const auto& desc=m_.commands[desc_value.bits];
                    CommandTemplate templ{desc.program,{},desc.arity};for(const auto& part:desc.args){if(part.slot==none)templ.arguments.emplace_back(part.literal);else templ.arguments.emplace_back(ArgumentSlot{part.slot});}
                    std::vector<std::string> values;for(const auto& arg:args)values.push_back(*arg.text);auto type=unique_sum(m_,{{singleton(m_,Kind::command)},{i32}});
                    std::optional<CommandPlan> plan;try{plan=templ.bind(values);}catch(const Error&){}
                    if(plan){Value v(singleton(m_,Kind::command));v.command=std::make_shared<CommandPlan>(std::move(*plan));push(pack(type,one(std::move(v)),0));}else {push(pack(type,one(Value(i32,1)),1));}
                    break;}
                case O::GEN_NEW:{auto type=generator_type(m_,a());require(fields_<limits_.constructed_fields,"generator allocation budget");++fields_;
                    Value g(type);g.generator=std::make_shared<GeneratorState>();g.generator->frame.function=a();
                    g.generator->arguments=pop_many(m_.signatures[m_.functions[a()].signature].params.size());push(std::move(g));break;}
                case O::GEN_NEXT:{auto g=pop();auto& state=*g.generator;require(!state.frame.done,"completed generator");
                    auto result=execute(state.frame.function,std::move(state.arguments),{},depth+1,nullptr,&state.frame);
                    require(result.size()==1,"invalid generator suspension result");auto type=gen_step(m_,g.type);
                    if(state.frame.done)push(pack(type,std::move(result),1));
                    else {result.push_back(std::move(g));push(pack(type,std::move(result),0));}break;}
                case O::GEN_YIELD:{require(suspended,"generator suspension without frame");auto r=one(pop());
                    suspended->block=f.resumes[a()].ready;suspended->local=std::move(local);suspended->stack.clear();suspended->defers=std::move(defers);return r;}
                case O::ACTOR_SPAWN:{
                    require(suspended,"actor spawn requires scheduler frame");auto capacity=pop().bits;(void)pop();auto state=pop();
                    require(capacity<=max_code&&fields_<limits_.constructed_fields&&capacity<limits_.constructed_fields-fields_,"mailbox budget");fields_+=capacity+1;
                    auto ch=std::make_shared<Channel>();ch->capacity=static_cast<std::size_t>(capacity);
                    auto type=find_type(m_,Kind::actor_ref,b());Value ref(type),mailbox(find_type(m_,Kind::mailbox,b()));
                    ref.channel=ch;ref.sender=true;mailbox.channel=ch;
                    require(tasks_.size()<max_items,"actor task limit");Task actor;actor.logical=static_cast<Id>(tasks_.size());actor.frame.function=a();
                    actor.actor=ch;actor.actor_type=type;actor.arguments=two(std::move(state),std::move(mailbox));tasks_.push_back(std::move(actor));push(std::move(ref));break;}
                case O::ACTOR_SELF:{require(!tasks_.empty(),"no actor context");auto& task=tasks_[tasks_[current_].logical];require(task.actor!=nullptr,"no actor identity");
                    Value ref(task.actor_type);ref.channel=task.actor;ref.sender=true;++ref.channel->senders;push(std::move(ref));break;}
                case O::ACTOR_BECOME:{require(suspended&&!tasks_.empty()&&tasks_[current_].actor,"become outside actor turn");
                    (void)pop();auto state=pop();auto mailbox=take(1);auto& task=tasks_[current_];task.arguments=two(std::move(state),std::move(mailbox));
                    run_defers(0);*suspended=Suspension{};suspended->function=a();return {};}
                case O::ACTOR_TELL:{auto payload=pop(),ref=pop();auto type=send_result(m_,m_.types[ref.type].arg,Kind::actor_ref);
                    auto v=pack(find_type(m_,Kind::future,type),two(std::move(ref),std::move(payload)));v.action=FutureAction::send;push(std::move(v));break;}
                case O::ACTOR_RECV:{auto mailbox=pop();auto type=recv_result(m_,m_.types[mailbox.type].arg,Kind::mailbox);
                    auto v=pack(find_type(m_,Kind::future,type),one(std::move(mailbox)));v.action=FutureAction::recv;push(std::move(v));break;}
                case O::SESSION_NEW:{require(fields_<limits_.constructed_fields,"session allocation budget");++fields_;auto session=std::make_shared<SessionState>();
                    Value first(session_type(m_,a(),0,0)),second(session_type(m_,a(),0,1));first.session=session;second.session=std::move(session);second.role=1;
                    push(std::move(first));push(std::move(second));break;}
                case O::SESSION_ADVANCE:{std::optional<Value> payload;if(a()==0)payload.emplace(pop());auto endpoint=pop();auto result=session_result(m_,m_.types[endpoint.type],a()==0);
                    auto v=one(std::move(endpoint));if(payload)v.push_back(std::move(*payload));
                    auto future=pack(find_type(m_,Kind::future,result),std::move(v));future.action=a()==0?FutureAction::session_send:FutureAction::session_recv;push(std::move(future));break;}
                case O::NURS_ENTER:{Value n(singleton(m_,Kind::nursery));n.nursery=std::make_shared<NurseryState>();n.nursery->policy=a();n.nursery_owner=true;push(std::move(n));break;}
                case O::NURS_EXIT:{auto nursery=pop();auto v=pack(find_type(m_,Kind::future,unit_type(m_)),one(std::move(nursery)));v.action=FutureAction::nursery;push(std::move(v));break;}
                case O::TASK_SPAWN:{require(suspended,"spawn requires scheduler frame");auto future=pop(),nursery=pop();
                    auto result=m_.types[future.type].arg;auto id=spawn(std::move(future),nursery.nursery);
                    nursery.nursery->children.push_back(id);push(std::move(nursery));push(Value(find_type(m_,Kind::join,result),id));break;}
                case O::TASK_CANCEL:{auto x=pop();cancel_task(static_cast<Id>(x.bits));push(std::move(x));break;}
                case O::TASK_JOIN:{auto x=pop();Value future(find_type(m_,Kind::future,outcome_type(m_,m_.types[x.type].arg)),x.bits);
                    future.action=FutureAction::join;push(std::move(future));break;}
                case O::TASK_ID:push(Value(singleton(m_,Kind::taskid),tasks_.empty()?0:tasks_[current_].logical));break;
                case O::CHAN_SEND:case O::OFFER_SEND:{auto payload=pop(),tx=pop();auto t=m_.types[tx.type].arg;
                    auto type=i.op==O::CHAN_SEND?find_type(m_,Kind::future,send_result(m_,t)):find_type(m_,Kind::send_offer,t);
                    auto v=pack(type,two(std::move(tx),std::move(payload)));v.action=FutureAction::send;push(std::move(v));break;}
                case O::CHAN_RECV:case O::OFFER_RECV:{auto rx=pop();auto t=m_.types[rx.type].arg;
                    auto type=i.op==O::CHAN_RECV?find_type(m_,Kind::future,recv_result(m_,t)):find_type(m_,Kind::recv_offer,t);
                    auto v=pack(type,one(std::move(rx)));v.action=FutureAction::recv;push(std::move(v));break;}
                case O::OFFER_TIMER:{Value v(singleton(m_,Kind::timer_offer));v.deadline=pop().bits;v.action=FutureAction::timer;push(std::move(v));break;}
                case O::OFFER_CANCEL:{auto v=pop();if(v.action==FutureAction::timer)push(Value(u64,v.deadline));else extend(std::move(v.fields));break;}
                case O::SELECT_NEW:{auto v=pack(find_type(m_,Kind::select_set,a()),pop_many(select_offers(m_,a()).size()));v.action=FutureAction::select;push(std::move(v));break;}
                case O::SELECT_AWAIT:{auto v=pop();v.type=find_type(m_,Kind::future,choice_type(m_,m_.types[v.type].arg));push(std::move(v));break;}
                case O::CHAN_NEW:{auto cap=pop().bits;require(cap<=max_code&&fields_<limits_.constructed_fields&&
                    cap<limits_.constructed_fields-fields_,"channel capacity budget");fields_+=cap+1;
                    auto ch=std::make_shared<Channel>();ch->capacity=static_cast<std::size_t>(cap);
                    Value tx(find_type(m_,Kind::tx,a())),rx(find_type(m_,Kind::rx,a()));
                    tx.channel=ch;tx.sender=true;rx.channel=std::move(ch);push(std::move(tx));push(std::move(rx));break;}
                case O::CHAN_CLONE_TX:{auto& tx=s.back();require(tx.channel->senders<std::numeric_limits<std::size_t>::max(),"sender limit");
                    Value x(tx.type);x.channel=tx.channel;x.sender=true;++x.channel->senders;push(std::move(x));break;}
                case O::CHAN_TRY_SEND:case O::ACTOR_TRY_TELL:{auto payload=pop(),tx=pop();auto& ch=*tx.channel;Id tag=0;std::vector<Value> ret;
                    auto type=send_status(m_,m_.types[tx.type].arg);
                    if(!ch.receiver)tag=2;else if(ch.queue.size()>=ch.capacity)tag=1;
                    if(tag==1&&ch.queue.empty()&&!tasks_.empty()){
                        // Use the same registration order as the async scheduler.
                        Value probe;probe.action=FutureAction::send;probe.fields=two(std::move(tx),std::move(payload));
                        auto other=partner(tasks_[current_],probe);
                        tx=std::move(probe.fields[0]);payload=std::move(probe.fields[1]);
                        if(other.task){auto delivered=recv_done(*other.op,std::move(payload));auto& pending=*other.task->frame.pending;
                            if(pending.action==FutureAction::select)delivered=select_done(pending,other.choice,std::move(delivered));
                            finish(*other.task,std::move(delivered));tag=0;}
                        else ret.push_back(std::move(payload));
                    }else if(tag)ret.push_back(std::move(payload));
                    else ch.queue.push_back(std::move(payload));
                    push(std::move(tx));push(pack(type,std::move(ret),tag));break;}
                case O::CHAN_TRY_RECV:{auto rx=pop();auto& ch=*rx.channel;Id tag=0;std::vector<Value> ret;
                    auto type=recv_status(m_,m_.types[rx.type].arg);
                    if(!ch.queue.empty()){ret.push_back(std::move(ch.queue.front()));ch.queue.pop_front();}
                    else {
                        tag=ch.senders?1:2;
                        if(tag==1&&!tasks_.empty()){Value probe;probe.action=FutureAction::recv;probe.fields=one(std::move(rx));
                            auto other=partner(tasks_[current_],probe);rx=std::move(probe.fields[0]);
                            if(other.task){ret.push_back(std::move(other.op->fields[1]));auto committed=send_done(*other.op,true);auto& pending=*other.task->frame.pending;
                                if(pending.action==FutureAction::select)committed=select_done(pending,other.choice,std::move(committed));
                                finish(*other.task,std::move(committed));tag=0;}
                        }
                    }
                    push(std::move(rx));push(pack(type,std::move(ret),tag));break;}
                case O::CHAN_CLOSE_TX:case O::CHAN_CLOSE_RX:(void)pop();break;
                case O::A_NEW:{const auto& callee=m_.functions[a()];const auto& cs=m_.signatures[callee.signature];
                    auto future=pack(find_type(m_,Kind::future,cs.results[0]),pop_many(cs.params.size()));future.bits=a();push(std::move(future));break;}
                case O::AWAIT:case O::TASK_YIELD:{
                    require(suspended,"suspension outside scheduler");
                    if(i.op==O::AWAIT){suspended->pending.emplace(pop());suspended->block=b();}
                    else suspended->block=f.resumes[a()].ready;
                    suspended->local=std::move(local);suspended->stack=std::move(s);suspended->defers=std::move(defers);return {};}
                case O::CAL:{const auto& callee=m_.functions[a()];
                    auto av=pop_many(m_.signatures[callee.signature].params.size());
                    extend(execute(a(),std::move(av),{},depth+1));break;}
                case O::TAL:{const auto& callee=m_.functions[a()];
                    arguments=pop_many(m_.signatures[callee.signature].params.size());
                    run_defers(0);captures.clear();function=a();tail=true;break;}
                case O::BOX:{std::vector<Value> v;v.push_back(pop());push(pack(find_type(m_,Kind::own,a()),std::move(v)));break;}
                case O::UNBOX:{auto x=pop();push(std::move(x.fields[0]));break;}
                case O::CLNEW_HEAP:case O::CLNEW_STACK:push(pack(find_type(m_,closure_mode(arg(i,2)),b()),pop_many(m_.functions[b()].captures.size())));break;
                case O::CALC_O:{auto av=pop_many(m_.signatures[a()].params.size());auto closure=pop();
                    extend(execute(m_.types[closure.type].arg,std::move(av),std::move(closure.fields),depth+1));break;}
                case O::CALC_S:case O::CALC_M:{
                    auto av=pop_many(m_.signatures[a()].params.size());auto loan=pop();auto& c=target(loan);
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
    explicit Interpreter(const Module& m,Limits l={},const HostServices* host=nullptr):m_(m),limits_(l),host_(host) {
        require(l.call_depth>0&&l.call_depth<=128&&l.value_depth>0&&l.value_depth<=128,"invalid machine limits");
    }
    Execution run(const std::vector<Word>& args={}) {
        // Verify every invocation, not merely a producer's assertion of verification.
        require(!running_,"interpreter is not reentrant");running_=true;struct Reset{bool& flag;~Reset(){flag=false;}} reset{running_};
        verify(m_);machina_programs_.clear();tasks_.clear();gc_heap_.clear();globals_=init_storage(m_.globals);tls_=init_storage(m_.tls);tasklocals_.clear();steps_=fields_=virtual_time_=0;
        const auto& sig=m_.signatures[m_.functions[m_.entry].signature];
        require(args.size()==sig.params.size(),"entry argument count");
        std::vector<Value> v;
        for(std::size_t i=0;i<args.size();++i) {
            auto t=m_.types[sig.params[i]];
            require(scalar(t)&&!(args[i]&~mask(t.arg)),"entry ABI accepts only canonical scalar values");
            v.emplace_back(sig.params[i],args[i]);
        }
        if(!m_.functions[m_.entry].async) {
            auto r=execute(m_.entry,std::move(v),{},1);globals_.clear();tls_.clear();tasklocals_.clear();return {std::move(r),steps_,virtual_time_};
        }
        tasks_.clear();Task entry;entry.frame.function=m_.entry;entry.arguments=std::move(v);tasks_.push_back(std::move(entry));
        for(;;) {
            bool progress=false, live=false;
            for(Id i=0;i<tasks_.size();++i) {
                auto& t=tasks_[i];if(t.status!=TaskStatus::running)continue;live=true;current_=i;
                if(t.cancel||t.control->cancel||(t.membership&&t.membership->cancel)){
                    if(t.child!=none)cancel_task(t.child);
                    for(auto it=t.frame.defers.rbegin();it!=t.frame.defers.rend();++it){auto c=std::move(it->second);execute(m_.types[c.type].arg,{},std::move(c.fields),1);}
                    t.frame=Suspension{};t.arguments.clear();t.status=TaskStatus::cancelled;t.control->done=true;if(t.logical==i)tasklocals_.erase(i);progress=true;continue;
                }
                if(t.frame.pending) {
                    auto previous=tasks_.size();
                    if(auto r=poll(t)){finish(t,std::move(*r));progress=true;}
                    if(tasks_.size()!=previous)progress=true;
                } else {
                    auto result=execute(t.frame.function,std::move(t.arguments),{},1,nullptr,&t.frame);
                    if(t.frame.done){
                        require(result.size()==1,"async body result count");t.result.emplace(std::move(result[0]));t.status=TaskStatus::done;t.control->done=true;if(t.logical==i)tasklocals_.erase(i);
                    }
                    progress=true;
                }
            }
            if(tasks_[0].status!=TaskStatus::running)for(Id i=1;i<tasks_.size();++i)if(tasks_[i].actor&&tasks_[i].status==TaskStatus::running)cancel_task(i);
            if(!live)break;
            if(!progress){if(auto deadline=next_deadline())virtual_time_=*deadline;
                else {bool external=false;for(const auto& t:tasks_)if(t.status==TaskStatus::running&&t.frame.pending&&(t.frame.pending->action==FutureAction::event||t.frame.pending->action==FutureAction::process_wait))external=true;
                    require(external&&host_&&host_->wait&&steps_<limits_.fuel&&host_->wait(),"scheduler deadlock or host stopped");++steps_;}}
        }
        require(tasks_[0].status==TaskStatus::done&&tasks_[0].result.has_value(),"root task did not complete");
        auto r=one(std::move(*tasks_[0].result));tasks_.clear();globals_.clear();tls_.clear();tasklocals_.clear();return {std::move(r),steps_,virtual_time_};
    }
};
} // namespace p8code
