#include <libevt/evt.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cerrno>
#include <climits>
#include <cstdint>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <utility>
#include <vector>
#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

namespace {
using Clock=std::chrono::steady_clock;
constexpr uint64_t max_time=std::numeric_limits<uint64_t>::max();
constexpr size_t batch=64;
struct Task {
    evt_id id=0;
    uint64_t due=0,repeat=0;
    evt_callback fn=nullptr;
    void* data=nullptr;
    evt_dispose dispose=nullptr;
    bool running=false;
    ~Task(){if(dispose)try{dispose(data);}catch(...){}}
};
using TaskPtr=std::shared_ptr<Task>;
struct Work;
using WorkPtr=std::shared_ptr<Work>;
using WorkList=std::list<WorkPtr>;
struct Work {
    evt_id id=0;
    evt_work_callback run=nullptr;
    evt_after_work after=nullptr;
    evt_dispose dispose=nullptr;
    void* data=nullptr;
    enum State{queued,running,done,delivering} state=queued;
    WorkList::iterator position;
    int status=EVT_OK;
    ~Work(){if(dispose)try{dispose(data);}catch(...){}}
};
struct Watch {
    evt_loop* loop=nullptr;
    evt_id id=0;
    intptr_t descriptor=-1;
    unsigned interest=0;
    evt_io_callback fn=nullptr;
    void* data=nullptr;
};
using WatchPtr=std::shared_ptr<Watch>;
}
struct evt_loop {
    evt_backend backend=EVT_NATIVE;
    evt_options opts{};
    std::thread::id owner=std::this_thread::get_id();
    Clock::time_point epoch=Clock::now();
    std::mutex mu;
    std::condition_variable wake_cv,work_cv;
    std::atomic<bool> stopped{false};
    bool running=false,closing=false,workers_stop=false;
    uint64_t virtual_now=0,serial=0,callbacks=0;
    size_t holds=0;
    uint64_t wake_epoch=0;
    std::atomic<int> backend_error{0};
    int dispatch_error=EVT_OK;
    size_t current_callbacks=0;
    std::map<evt_id,TaskPtr> tasks;
    std::map<std::pair<uint64_t,evt_id>,TaskPtr> schedule;
    std::map<evt_id,WorkPtr> works;
    WorkList queued,executing,completed;
    std::vector<std::thread> workers;
    std::map<evt_id,WatchPtr> watches; // owner thread; modifications hold mu for size accounting
#ifndef _WIN32
    int wake_read=-1,wake_write=-1;
#endif
    bool on_owner()const{return std::this_thread::get_id()==owner;}
    uint64_t now_locked()const{
        if(backend==EVT_VIRTUAL)return virtual_now;
        auto d=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-epoch).count();
        return d<0?0:static_cast<uint64_t>(d);
    }
    void wake() noexcept{
        {std::lock_guard lock(mu);++wake_epoch;}
        wake_cv.notify_all();
#ifndef _WIN32
        if(backend==EVT_NATIVE&&wake_write>=0){
            char c=0;ssize_t n;
            do{n=::write(wake_write,&c,1);}while(n<0&&errno==EINTR);
        }
#endif
    }
    int allocate_id(evt_id& id) noexcept {
        if(tasks.size()+works.size()+watches.size()>=opts.max_pending)return EVT_ELIMIT;
        if(serial==max_time)return EVT_EOVERFLOW;
        id=++serial;return EVT_OK;
    }
    int permitted_callback() noexcept {
        if(stopped.load(std::memory_order_relaxed)) return 0;
        if(current_callbacks>=opts.callback_budget){dispatch_error=EVT_ELIMIT;return 0;}
        ++current_callbacks;if(callbacks!=max_time)++callbacks;return 1;
    }
    void worker() noexcept{
        for(;;){
            WorkPtr w;
            {
                std::unique_lock lock(mu);
                work_cv.wait(lock,[&]{return workers_stop||!queued.empty();});
                if(workers_stop&&queued.empty())return;
                w=queued.front();w->state=Work::running;
                executing.splice(executing.end(),queued,w->position);
            }
            int status=EVT_OK;
            try{w->run(w->data);}catch(...){status=EVT_ECALLBACK;}
            {
                std::lock_guard lock(mu);
                w->status=status;w->state=Work::done;
                completed.splice(completed.end(),executing,w->position);
            }
            wake();
        }
    }
    void join() noexcept{
        {std::lock_guard lock(mu);workers_stop=true;}
        work_cv.notify_all();
        for(auto& t:workers)if(t.joinable())t.join();
        workers.clear();
    }
};
namespace {
#ifndef _WIN32
void error_backend(evt_loop* l,int status) noexcept{l->backend_error.store(status,std::memory_order_relaxed);}
int create_pipe(evt_loop* l){
    int fds[2];
    if(::pipe(fds)<0){error_backend(l,errno);return EVT_EBACKEND;}
    for(int fd:fds){
        int fl=fcntl(fd,F_GETFL,0), clo=fcntl(fd,F_GETFD,0);
        if(fl<0||clo<0||fcntl(fd,F_SETFL,fl|O_NONBLOCK)<0||fcntl(fd,F_SETFD,clo|FD_CLOEXEC)<0){
            error_backend(l,errno);::close(fds[0]);::close(fds[1]);return EVT_EBACKEND;
        }
    }
    l->wake_read=fds[0];l->wake_write=fds[1];return EVT_OK;
}
void drain_pipe(evt_loop* l){
    char buf[128];for(;;){ssize_t n=::read(l->wake_read,buf,sizeof buf);if(n>0)continue;if(n<0&&errno==EINTR)continue;break;}
}
void emit_watch(const WatchPtr& w,int status,unsigned flags) noexcept{
    auto* l=w->loop;
    if(!l->permitted_callback())return;
    try{w->fn(l,w->id,status,flags,w->data);}catch(...){l->dispatch_error=EVT_ECALLBACK;l->stopped.store(true);}
}
#endif
// Completion and timer queues are always claimed under mu; callbacks and
// destructors run outside the lock, so posting/cancellation are reentrant.
int dispatch_one(evt_loop* l,uint64_t horizon,bool advancing){
    TaskPtr t;WorkPtr w;
    {
        std::lock_guard lock(l->mu);
        if(l->stopped.load()||l->dispatch_error)return 0;
        if(!l->completed.empty()){
            if(!l->permitted_callback())return 0;
            w=l->completed.front();l->completed.pop_front();
            w->state=Work::delivering;l->works.erase(w->id);
        }else{
            if(l->schedule.empty()||l->schedule.begin()->first.first>horizon)return 0;
            if(!l->permitted_callback())return 0;
            auto i=l->schedule.begin();t=i->second;l->schedule.erase(i);t->running=true;
            if(advancing)l->virtual_now=std::max(l->virtual_now,t->due);
            if(!t->repeat)l->tasks.erase(t->id);
        }
    }
    if(w){
        try{w->after(l,w->id,w->status,w->data);}
        catch(...){l->dispatch_error=EVT_ECALLBACK;l->stopped.store(true);}
        return 1;
    }
    try{t->fn(l,t->id,t->data);}
    catch(...){l->dispatch_error=EVT_ECALLBACK;l->stopped.store(true);}
    if(t->repeat){
        std::lock_guard lock(l->mu);
        auto i=l->tasks.find(t->id);
        if(i!=l->tasks.end()){
            if(l->dispatch_error||t->repeat>max_time-t->due){
                l->tasks.erase(i);
                if(!l->dispatch_error)l->dispatch_error=EVT_EOVERFLOW;
            }else{
                t->due+=t->repeat;t->running=false;
                try{l->schedule.emplace(std::make_pair(t->due,t->id),t);}
                catch(...){l->tasks.erase(i);l->dispatch_error=EVT_ENOMEM;}
            }
        }
    }
    return 1;
}
struct Ready {bool active=false,due=false;uint64_t delay=max_time,epoch=0;};
Ready ready(evt_loop* l){
    std::lock_guard lock(l->mu);
    Ready r;
    r.epoch=l->wake_epoch;
    r.active=!l->tasks.empty()||!l->works.empty()||l->holds||!l->watches.empty();
    if(!l->completed.empty()){r.due=true;r.delay=0;return r;}
    if(!l->schedule.empty()){
        uint64_t d=l->schedule.begin()->first.first,n=l->now_locked();
        r.delay=d>n?d-n:0;r.due=r.delay==0;
    }
    return r;
}
int io_wait(evt_loop* l,uint64_t delay,bool block,uint64_t epoch){
#ifndef _WIN32
    if(l->backend==EVT_NATIVE){
        std::vector<pollfd> fds;std::vector<evt_id> ids;
        fds.reserve(l->watches.size()+1);ids.reserve(l->watches.size());
        fds.push_back({l->wake_read,POLLIN,0});
        for(auto& [id,w]:l->watches){
            short e=0;if(w->interest&EVT_READABLE)e|=POLLIN;if(w->interest&EVT_WRITABLE)e|=POLLOUT;
            if(w->interest&EVT_PRIORITIZED)e|=POLLPRI;
#ifdef POLLRDHUP
            if(w->interest&EVT_DISCONNECT)e|=POLLRDHUP;
#endif
            fds.push_back({static_cast<int>(w->descriptor),e,0});ids.push_back(id);
        }
        int timeout=(!block||delay==0)?0:delay==max_time?-1:static_cast<int>(std::min<uint64_t>(delay,INT_MAX));
        int rc=::poll(fds.data(),static_cast<nfds_t>(fds.size()),timeout);
        if(rc<0){if(errno==EINTR)return EVT_OK;error_backend(l,errno);return EVT_EBACKEND;}
        if(fds[0].revents)drain_pipe(l);
        for(size_t i=1;i<fds.size()&&!l->stopped.load()&&!l->dispatch_error;i++){
            const auto e=fds[i].revents;if(!e)continue;
            auto it=l->watches.find(ids[i-1]);if(it==l->watches.end())continue;
            auto w=it->second;
            unsigned out=0;if(e&POLLIN)out|=EVT_READABLE;if(e&POLLOUT)out|=EVT_WRITABLE;
            if(e&POLLPRI)out|=EVT_PRIORITIZED;
            if(e&POLLHUP)out|=EVT_DISCONNECT;
#ifdef POLLRDHUP
            if(e&POLLRDHUP)out|=EVT_DISCONNECT;
#endif
            int status=EVT_OK;if(e&(POLLERR|POLLNVAL)){error_backend(l,e&POLLNVAL?EBADF:EIO);status=EVT_EBACKEND;}
            emit_watch(w,status,out);
        }
        return EVT_OK;
    }
#endif
    // Native timer-only fallback on platforms without POSIX descriptors.
    if(!block||delay==0)return EVT_OK;
    std::unique_lock lock(l->mu);
    auto pred=[&]{return l->wake_epoch!=epoch||l->stopped.load()||!l->completed.empty()||
        (!l->schedule.empty()&&l->schedule.begin()->first.first<=l->now_locked())||
        (!l->holds&&l->tasks.empty()&&l->works.empty());};
    if(pred())return EVT_OK;
    // Wake on any change; re-evaluate the exact deadline outside this wait.
    if(delay==max_time)l->wake_cv.wait(lock,pred);
    else l->wake_cv.wait_for(lock,std::chrono::milliseconds(std::min<uint64_t>(delay,INT_MAX)),pred);
    return EVT_OK;
}
struct RunGuard {
    evt_loop* l;
    explicit RunGuard(evt_loop* loop):l(loop){l->running=true;l->stopped.store(false);l->current_callbacks=0;l->dispatch_error=EVT_OK;}
    ~RunGuard(){l->running=false;}
};
} // namespace

extern "C" {
unsigned evt_abi_version(void){return LIBEVT_ABI_VERSION;}
const char* evt_strerror(int s){
    switch(s){case EVT_OK:return "success";case EVT_EINVAL:return "invalid argument";case EVT_ENOMEM:return "out of memory";
    case EVT_EBUSY:return "resource busy";case EVT_ENOENT:return "unknown id";case EVT_ENOTSUP:return "unsupported by backend";
    case EVT_ELIMIT:return "resource or callback budget exceeded";case EVT_EOVERFLOW:return "clock/id overflow";case EVT_EBACKEND:return "backend error";
    case EVT_EOWNER:return "owner thread required";case EVT_ECANCELLED:return "cancelled";case EVT_ECALLBACK:return "callback failed";
    case EVT_ECLOSED:return "loop closing";default:return "unknown error";}
}
evt_options evt_default_options(evt_backend b){return {LIBEVT_ABI_VERSION,b,65536,100000,4};}
int evt_loop_new_ex(const evt_options* o,evt_loop** out){
    if(out)*out=nullptr;
    if(!o||!out||o->abi_version!=LIBEVT_ABI_VERSION||o->backend<EVT_REAL||o->backend>EVT_UV||
       !o->max_pending||o->max_pending>1000000||!o->callback_budget||o->callback_budget>10000000||o->worker_count>64)return EVT_EINVAL;
    if(o->backend==EVT_UV)return EVT_ENOTSUP;
    std::unique_ptr<evt_loop> l;
    int rc=EVT_OK;
    try{
        l=std::make_unique<evt_loop>();l->opts=*o;l->backend=o->backend==EVT_REAL?EVT_NATIVE:o->backend;
#ifndef _WIN32
        if(l->backend==EVT_NATIVE)rc=create_pipe(l.get());
#endif
        if(!rc&&l->backend!=EVT_VIRTUAL){
            l->workers.reserve(o->worker_count);
            for(unsigned i=0;i<o->worker_count;i++)l->workers.emplace_back([p=l.get()]{p->worker();});
        }
        if(!rc){*out=l.release();return EVT_OK;}
    }catch(const std::bad_alloc&){rc=EVT_ENOMEM;}catch(...){rc=EVT_EBACKEND;}
    if(l){
        l->join();
#ifndef _WIN32
        if(l->wake_read>=0)::close(l->wake_read);
        if(l->wake_write>=0)::close(l->wake_write);
#endif
    }
    return rc;
}
evt_loop* evt_loop_new(evt_backend b){evt_loop* p=nullptr;auto o=evt_default_options(b);(void)evt_loop_new_ex(&o,&p);return p;}
int evt_loop_free(evt_loop* l){
    if(!l)return EVT_EINVAL;
    if(!l->on_owner())return EVT_EOWNER;
    if(l->running)return EVT_EBUSY;
    {
        std::lock_guard lock(l->mu);
        if(l->closing||l->holds||!l->works.empty()||!l->watches.empty())return EVT_EBUSY;
    }
    std::map<evt_id,TaskPtr> removed;
    {std::lock_guard lock(l->mu);l->closing=true;l->schedule.clear();removed.swap(l->tasks);}
    removed.clear();l->join();
#ifndef _WIN32
    if(l->wake_read>=0)::close(l->wake_read);
    if(l->wake_write>=0)::close(l->wake_write);
#endif
    delete l;return EVT_OK;
}
evt_backend evt_backend_of(const evt_loop* l){return l?l->backend:EVT_REAL;}
unsigned evt_capabilities(const evt_loop* l){
    if(!l)return 0;
    unsigned c=EVT_CAP_TIMERS|EVT_CAP_THREAD_POST;
    if(l->backend==EVT_VIRTUAL)return c|EVT_CAP_VIRTUAL;
    if(l->opts.worker_count)c|=EVT_CAP_WORK;
#ifndef _WIN32
    if(l->backend==EVT_NATIVE)c|=EVT_CAP_POLL;
#endif
    return c;
}
int evt_backend_error(const evt_loop* l){return l?l->backend_error.load():0;}
uint64_t evt_now(evt_loop* l){if(!l)return 0;std::lock_guard lock(l->mu);return l->now_locked();}
int evt_get_stats(evt_loop* l,evt_stats* o){
    if(!l||!o)return EVT_EINVAL;
    if(!l->on_owner())return EVT_EOWNER;
    std::lock_guard lock(l->mu);*o={l->now_locked(),l->callbacks,l->tasks.size(),l->watches.size(),l->works.size(),l->holds};return EVT_OK;
}
int evt_timer_start_ex(evt_loop* l,uint64_t delay,uint64_t repeat,evt_callback fn,void* data,evt_dispose dispose,evt_id* out){
    if(out)*out=0;
    if(!l||!fn||!out)return EVT_EINVAL;
    try{
        auto t=std::make_shared<Task>();t->repeat=repeat;t->fn=fn;t->data=data;
        {
            std::lock_guard lock(l->mu);
            if(l->closing)return EVT_ECLOSED;
            auto n=l->now_locked();if(delay>max_time-n)return EVT_EOVERFLOW;t->due=n+delay;
            int rc=l->allocate_id(t->id);if(rc)return rc;
            auto i=l->tasks.emplace(t->id,t).first;
            try{l->schedule.emplace(std::make_pair(t->due,t->id),t);}catch(...){l->tasks.erase(i);throw;}
            t->dispose=dispose;*out=t->id;
        }
        l->wake();return EVT_OK;
    }catch(const std::bad_alloc&){return EVT_ENOMEM;}catch(...){return EVT_EBACKEND;}
}
int evt_timer_start(evt_loop* l,uint64_t d,uint64_t r,evt_callback f,void* data,evt_id* out){return evt_timer_start_ex(l,d,r,f,data,nullptr,out);}
int evt_post_ex(evt_loop* l,evt_callback f,void* data,evt_dispose dispose,evt_id* out){return evt_timer_start_ex(l,0,0,f,data,dispose,out);}
int evt_post(evt_loop* l,evt_callback f,void* data,evt_id* out){return evt_post_ex(l,f,data,nullptr,out);}
int evt_cancel(evt_loop* l,evt_id id){
    if(!l||!id)return EVT_EINVAL;
    TaskPtr task;
    {
        std::lock_guard lock(l->mu);
        if(l->closing)return EVT_ECLOSED;
        if(auto i=l->tasks.find(id);i!=l->tasks.end()){
            task=i->second;l->schedule.erase({task->due,task->id});l->tasks.erase(i);
        }else if(auto j=l->works.find(id);j!=l->works.end()){
            auto& w=j->second;
            if(w->state!=Work::queued)return EVT_EBUSY;
            w->status=EVT_ECANCELLED;w->state=Work::done;l->completed.splice(l->completed.end(),l->queued,w->position);
        }else if(auto k=l->watches.find(id);k!=l->watches.end()){
            if(!l->on_owner())return EVT_EOWNER;
            l->watches.erase(k);
        }else return EVT_ENOENT;
    }
    task.reset();l->wake();return EVT_OK;
}
int evt_hold(evt_loop* l){if(!l)return EVT_EINVAL;{std::lock_guard lock(l->mu);if(l->closing)return EVT_ECLOSED;if(l->holds==SIZE_MAX)return EVT_EOVERFLOW;++l->holds;}l->wake();return EVT_OK;}
int evt_release(evt_loop* l){if(!l)return EVT_EINVAL;{std::lock_guard lock(l->mu);
    if(!l->holds)return EVT_EINVAL;
    --l->holds;}l->wake();return EVT_OK;}
void evt_stop(evt_loop* l){if(l){l->stopped.store(true);l->wake();}}
int evt_run(evt_loop* l,evt_run_mode mode){
    if(!l||mode<EVT_RUN_DEFAULT||mode>EVT_RUN_NOWAIT)return EVT_EINVAL;
    if(!l->on_owner())return EVT_EOWNER;
    if(l->running||l->closing)return EVT_EBUSY;
    RunGuard guard(l);
    try{
        for(;;){
            size_t n=0;
            while(n<batch&&!l->stopped.load()&&!l->dispatch_error&&dispatch_one(l,evt_now(l),false))++n;
            if(l->dispatch_error||l->stopped.load())break;
            auto r=ready(l);
            if(l->backend==EVT_VIRTUAL){
                if(mode!=EVT_RUN_DEFAULT||!r.due)break;
                continue;
            }
            if(!r.active)break;
            bool block=mode!=EVT_RUN_NOWAIT&&!r.due&&(mode!=EVT_RUN_ONCE||n==0);
            // After a managed batch, perform a nonblocking I/O iteration to
            // avoid timer storms starving descriptor readiness.
            if(n>=batch)block=false;
            int rc=io_wait(l,r.delay,block,r.epoch);if(rc){l->dispatch_error=rc;break;}
            if(mode!=EVT_RUN_DEFAULT){
                size_t m=0;
                while(m<batch&&!l->stopped.load()&&!l->dispatch_error&&dispatch_one(l,evt_now(l),false))++m;
                break;
            }
        }
        return l->dispatch_error;
    }catch(const std::bad_alloc&){return EVT_ENOMEM;}catch(...){return EVT_EBACKEND;}
}
int evt_advance(evt_loop* l,uint64_t delta){
    if(!l)return EVT_EINVAL;
    if(!l->on_owner())return EVT_EOWNER;
    if(l->backend!=EVT_VIRTUAL)return EVT_ENOTSUP;
    if(l->running||l->closing)return EVT_EBUSY;
    uint64_t n=evt_now(l);if(delta>max_time-n)return EVT_EOVERFLOW;auto target=n+delta;
    RunGuard guard(l);
    while(!l->stopped.load()&&!l->dispatch_error&&dispatch_one(l,target,true)){}
    if(!l->stopped.load()&&!l->dispatch_error){std::lock_guard lock(l->mu);l->virtual_now=target;}
    return l->dispatch_error;
}
int evt_poll_start(evt_loop* l,intptr_t fd,unsigned interest,evt_io_callback fn,void* data,evt_id* out){
    if(out)*out=0;
    if(!l||!fn||!out)return EVT_EINVAL;
    if(!l->on_owner())return EVT_EOWNER;
#ifdef _WIN32
    (void)fd;(void)interest;(void)data;
    return EVT_ENOTSUP;
#else
    if(l->backend==EVT_VIRTUAL)return EVT_ENOTSUP;
    if(!interest||(interest&~(EVT_READABLE|EVT_WRITABLE|EVT_DISCONNECT|EVT_PRIORITIZED)))return EVT_EINVAL;
    if(fd<0||fd>INT_MAX)return EVT_EINVAL;
    for(const auto& [id,w]:l->watches)if(w->descriptor==fd)return EVT_EBUSY;
    try{
        auto w=std::make_shared<Watch>();w->loop=l;w->descriptor=fd;w->interest=interest;w->fn=fn;w->data=data;
        {std::lock_guard lock(l->mu);if(l->closing)return EVT_ECLOSED;int rc=l->allocate_id(w->id);if(rc)return rc;l->watches.emplace(w->id,w);}
        *out=w->id;l->wake();return EVT_OK;
    }catch(const std::bad_alloc&){return EVT_ENOMEM;}catch(...){return EVT_EBACKEND;}
#endif
}
int evt_signal_start(evt_loop* l,int sig,evt_io_callback fn,void*,evt_id* out){
    if(out)*out=0;
    if(!l||!fn||!out||sig<=0)return EVT_EINVAL;
    return l->on_owner()?EVT_ENOTSUP:EVT_EOWNER;
}
int evt_phase_start(evt_loop* l,evt_phase p,evt_io_callback fn,void*,evt_id* out){
    if(out)*out=0;
    if(!l||!fn||!out||p<EVT_IDLE||p>EVT_CHECK)return EVT_EINVAL;
    return l->on_owner()?EVT_ENOTSUP:EVT_EOWNER;
}
int evt_work_submit(evt_loop* l,evt_work_callback f,evt_after_work a,void* data,evt_dispose dispose,evt_id* out){
    if(out)*out=0;
    if(!l||!f||!a||!out)return EVT_EINVAL;
    if(l->backend==EVT_VIRTUAL||!l->opts.worker_count)return EVT_ENOTSUP;
    try{
        auto w=std::make_shared<Work>();w->run=f;w->after=a;w->data=data;
        {
            std::lock_guard lock(l->mu);if(l->closing)return EVT_ECLOSED;
            int rc=l->allocate_id(w->id);if(rc)return rc;
            auto i=l->works.emplace(w->id,w).first;
            try{l->queued.push_back(w);w->position=std::prev(l->queued.end());}catch(...){l->works.erase(i);throw;}
            w->dispose=dispose;*out=w->id;
        }
        l->work_cv.notify_one();l->wake();return EVT_OK;
    }catch(const std::bad_alloc&){return EVT_ENOMEM;}catch(...){return EVT_EBACKEND;}
}
struct uv_loop_s* evt_uv_loop(evt_loop*){return nullptr;}
} // extern C
