#ifndef LIBEVT_EVT_HPP
#define LIBEVT_EVT_HPP
#include <libevt/evt.h>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>
namespace libevt {
class Error: public std::runtime_error {
public:
    explicit Error(int status):std::runtime_error(evt_strerror(status)),status_(status){}
    int status()const noexcept{return status_;}
private:int status_;
};
inline void check(int status){if(status!=EVT_OK)throw Error(status);}
using Callback=std::function<void(evt_loop*,evt_id)>;
class Loop {
    evt_loop* handle_=nullptr;
    static void invoke(evt_loop* l,evt_id id,void* data){(*static_cast<Callback*>(data))(l,id);}
    static void dispose(void* data){delete static_cast<Callback*>(data);}
public:
    explicit Loop(evt_backend b=EVT_REAL):Loop(evt_default_options(b)){}
    explicit Loop(const evt_options& opts){check(evt_loop_new_ex(&opts,&handle_));}
    Loop(const Loop&)=delete;Loop& operator=(const Loop&)=delete;
    // Busy close is a lifetime-contract violation. Close borrowed I/O handles,
    // release holds and drain jobs before destroying the owning loop.
    ~Loop(){if(handle_&&evt_loop_free(handle_)!=EVT_OK)std::terminate();}
    evt_loop* get()const noexcept{return handle_;}
    int try_close()noexcept{if(!handle_)return EVT_OK;int r=evt_loop_free(handle_);if(!r)handle_=nullptr;return r;}
    void close(){check(try_close());}
    evt_backend backend()const noexcept{return evt_backend_of(handle_);}
    unsigned capabilities()const noexcept{return evt_capabilities(handle_);}
    uint64_t now()const{return evt_now(handle_);}
    evt_stats stats()const{evt_stats s{};check(evt_get_stats(handle_,&s));return s;}
    evt_id timer(uint64_t delay,uint64_t repeat,Callback callback){
        auto holder=std::make_unique<Callback>(std::move(callback));evt_id id=0;
        check(evt_timer_start_ex(handle_,delay,repeat,invoke,holder.get(),dispose,&id));holder.release();return id;
    }
    evt_id after(uint64_t delay,Callback callback){return timer(delay,0,std::move(callback));}
    evt_id every(uint64_t delay,Callback callback){
        if(!delay)throw Error(EVT_EINVAL);
        return timer(delay,delay,std::move(callback));
    }
    evt_id post(Callback callback){return timer(0,0,std::move(callback));}
    void cancel(evt_id id){check(evt_cancel(handle_,id));}
    void stop()noexcept{evt_stop(handle_);}
    void run(evt_run_mode mode=EVT_RUN_DEFAULT){check(evt_run(handle_,mode));}
    void advance(uint64_t ms){check(evt_advance(handle_,ms));}
    evt_id work(std::function<void()> job,std::function<void(int)> complete){
        struct Job{std::function<void()> work;std::function<void(int)> done;};
        auto j=std::make_unique<Job>(Job{std::move(job),std::move(complete)});evt_id id=0;
        check(evt_work_submit(handle_,[](void* p){static_cast<Job*>(p)->work();},
          [](evt_loop*,evt_id,int status,void* p){static_cast<Job*>(p)->done(status);},j.get(),
          [](void* p){delete static_cast<Job*>(p);},&id));
        j.release();return id;
    }
};
class Hold {
    evt_loop* loop_;
public:
    explicit Hold(evt_loop* l):loop_(l){check(evt_hold(l));}
    explicit Hold(Loop& l):Hold(l.get()){}
    Hold(const Hold&)=delete;Hold& operator=(const Hold&)=delete;
    Hold(Hold&& other)noexcept:loop_(std::exchange(other.loop_,nullptr)){}
    ~Hold(){if(loop_)(void)evt_release(loop_);}
    void release(){if(loop_){check(evt_release(loop_));loop_=nullptr;}}
};
// Nonblocking, bounded, thread-safe FIFO channel for loop handlers.
// A closed channel drains already accepted values. No thread blocks in send
// or receive, and payloads are ordinary C++ values (including move-only T).
template<class T> class Channel {
    mutable std::mutex mu_;
    std::deque<T> values_;
    size_t capacity_;
    bool closed_=false;
public:
    explicit Channel(size_t capacity):capacity_(capacity){if(!capacity)throw Error(EVT_EINVAL);}
    int send(T value){
        std::lock_guard lock(mu_);
        if(closed_)return EVT_ECLOSED;
        if(values_.size()>=capacity_)return EVT_ELIMIT;
        values_.push_back(std::move(value));return EVT_OK;
    }
    std::optional<T> receive(){
        std::lock_guard lock(mu_);if(values_.empty())return std::nullopt;
        std::optional<T> out(std::in_place,std::move(values_.front()));values_.pop_front();return out;
    }
    void close(){std::lock_guard lock(mu_);closed_=true;}
    bool closed()const{std::lock_guard lock(mu_);return closed_;}
    size_t size()const{std::lock_guard lock(mu_);return values_.size();}
};
// A bounded actor mailbox. A single scheduled drain delivers messages serially
// on the loop owner thread, in FIFO order, at most 32 per event-loop turn.
// Close drops undelivered messages. The loop must outlive the mailbox and
// producers must be quiesced before destroying either.
template<class T> class Mailbox {
    struct State {
        evt_loop* loop;
        size_t capacity;
        std::function<void(T)> handler;
        std::mutex mu;
        std::deque<T> queue;
        bool closed=false,scheduled=false;
        evt_id id=0;
        int failure=EVT_OK;
        State(evt_loop* l,size_t c,std::function<void(T)> h):loop(l),capacity(c),handler(std::move(h)){}
    };
    using Ptr=std::shared_ptr<State>;
    Ptr state_;
    static int schedule_locked(const Ptr& s){
        std::unique_ptr<Ptr> holder;
        try{holder=std::make_unique<Ptr>(s);}catch(const std::bad_alloc&){return EVT_ENOMEM;}
        evt_id id{};
        int r=evt_post_ex(s->loop,drain,holder.get(),[](void* p){delete static_cast<Ptr*>(p);},&id);
        if(!r){holder.release();s->scheduled=true;s->id=id;}
        return r;
    }
    static void drain(evt_loop*,evt_id,void* data){
        Ptr s=*static_cast<Ptr*>(data);
        try{
            for(size_t n=0;n<32;n++){
                std::optional<T> item;
                {std::lock_guard lock(s->mu);
                 if(s->closed||s->queue.empty()){s->scheduled=false;return;}
                 item.emplace(std::move(s->queue.front()));s->queue.pop_front();}
                s->handler(std::move(*item));
            }
            std::lock_guard lock(s->mu);
            if(s->closed||s->queue.empty()){s->scheduled=false;return;}
            int rc=schedule_locked(s);
            if(rc){s->scheduled=false;s->closed=true;s->failure=rc;s->queue.clear();}
        }catch(...){
            std::lock_guard lock(s->mu);s->closed=true;s->scheduled=false;s->failure=EVT_ECALLBACK;s->queue.clear();throw;
        }
    }
public:
    Mailbox(Loop& l,size_t capacity,std::function<void(T)> handler){
        if(!capacity||!handler)throw Error(EVT_EINVAL);
        state_=std::make_shared<State>(l.get(),capacity,std::move(handler));
    }
    Mailbox(const Mailbox&)=delete;Mailbox& operator=(const Mailbox&)=delete;
    ~Mailbox(){close();}
    int send(T value){
        auto s=state_;std::lock_guard lock(s->mu);
        if(s->closed)return EVT_ECLOSED;
        if(s->queue.size()>=s->capacity)return EVT_ELIMIT;
        try{s->queue.push_back(std::move(value));}catch(const std::bad_alloc&){return EVT_ENOMEM;}
        if(!s->scheduled){int r=schedule_locked(s);if(r){s->queue.pop_back();return r;}}
        return EVT_OK;
    }
    void close()noexcept{
        auto s=state_;evt_id id=0;
        {std::lock_guard lock(s->mu);s->closed=true;s->queue.clear();if(s->scheduled)id=s->id;s->scheduled=false;}
        if(id)(void)evt_cancel(s->loop,id);
    }
    int failure()const{auto s=state_;std::lock_guard lock(s->mu);return s->failure;}
};
} // namespace libevt
#endif
