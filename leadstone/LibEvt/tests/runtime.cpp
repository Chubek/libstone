#include <libevt/evt.h>
#include <algorithm>
#include <atomic>
#include <random>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>
#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/socket.h>
#endif
using namespace std::chrono_literals;
unsigned checks=0;
void ok(bool v,const char* msg){++checks;if(!v)throw std::runtime_error(msg);}
void status(int r,const char* msg){ok(r==EVT_OK,msg);}
struct Event{uint64_t time;evt_id id;};
void record(evt_loop* l,evt_id id,void* p){static_cast<std::vector<Event>*>(p)->push_back({evt_now(l),id});}
void nop(evt_loop*,evt_id,void*){}
void cleanup(void* p){++*static_cast<int*>(p);}
void virtual_tests(){
    auto* l=evt_loop_new(EVT_VIRTUAL);ok(l!=nullptr,"create virtual");ok(evt_now(l)==0,"clock origin");
    ok(evt_capabilities(l)&EVT_CAP_VIRTUAL,"virtual capability");
    std::vector<Event> trace;evt_id a,b,c;
    status(evt_timer_start(l,4,0,record,&trace,&a),"timer a");
    status(evt_timer_start(l,2,2,record,&trace,&b),"timer b");
    status(evt_timer_start(l,4,0,record,&trace,&c),"timer c");
    ok(evt_run(l,EVT_RUN_DEFAULT)==0&&trace.empty(),"virtual run doesn't advance");
    status(evt_advance(l,5),"advance");
    ok(trace.size()==4&&trace[0].time==2&&trace[0].id==b&&trace[1].id==a&&trace[2].id==b&&trace[3].id==c,"stable due/id order");
    ok(evt_now(l)==5,"advance horizon");
    status(evt_cancel(l,b),"cancel repeated timer");
    ok(evt_cancel(l,b)==EVT_ENOENT,"cancel twice");
    int disposed=0;
    status(evt_timer_start_ex(l,10,0,nop,&disposed,cleanup,&a),"owned timer");
    status(evt_cancel(l,a),"cancel owned timer");ok(disposed==1,"dispose cancel");
    status(evt_post_ex(l,nop,&disposed,cleanup,&a),"owned post");status(evt_run(l,EVT_RUN_DEFAULT),"run post");ok(disposed==2,"dispose after");
    struct Context{int calls;int recursive;int busy;};
    Context ctx{};
    status(evt_timer_start(l,2,3,[](evt_loop* p,evt_id id,void* data){
        auto& c=*static_cast<Context*>(data);++c.calls;
        c.recursive=evt_advance(p,1);c.busy=evt_loop_free(p);
        (void)evt_cancel(p,id);evt_stop(p);
    },&ctx,&a),"stop timer");
    status(evt_advance(l,100),"stopped advance");
    ok(evt_now(l)==7&&ctx.calls==1&&ctx.recursive==EVT_EBUSY&&ctx.busy==EVT_EBUSY,"stop leaves event timestamp");
    status(evt_timer_start_ex(l,100,0,nop,&disposed,cleanup,&a),"dispose on free");
    status(evt_loop_free(l),"free");ok(disposed==3,"dispose free");
    auto o=evt_default_options(EVT_VIRTUAL);o.callback_budget=5;o.max_pending=2;
    status(evt_loop_new_ex(&o,&l),"limited loop");
    status(evt_timer_start(l,1,1,nop,nullptr,&a),"repeat");
    status(evt_timer_start(l,50,0,nop,nullptr,&b),"second");
    ok(evt_post(l,nop,nullptr,&c)==EVT_ELIMIT&&c==0,"pending quota");
    ok(evt_advance(l,100)==EVT_ELIMIT&&evt_now(l)==5,"repeat callback budget");
    status(evt_cancel(l,a),"cancel limited");status(evt_cancel(l,b),"cancel second");
    status(evt_advance(l,std::numeric_limits<uint64_t>::max()-5),"advance final");
    ok(evt_advance(l,1)==EVT_EOVERFLOW,"advance overflow");ok(evt_post(l,nop,nullptr,&a)==0,"at final clock");
    ok(evt_timer_start(l,1,0,nop,nullptr,&b)==EVT_EOVERFLOW,"timer overflow");status(evt_loop_free(l),"free limited");
}
void differential_virtual(){
    std::mt19937_64 random(0x4c4942455654ULL);
    auto* l=evt_loop_new(EVT_VIRTUAL);ok(l!=nullptr,"differential loop");
    std::vector<Event> actual,expected;
    for(unsigned i=0;i<4096;i++){
        uint64_t due=random()%128;evt_id id=0;
        status(evt_timer_start(l,due,0,record,&actual,&id),"differential timer");
        if(random()%4==0)status(evt_cancel(l,id),"differential cancel");
        else expected.push_back({due,id});
    }
    std::sort(expected.begin(),expected.end(),[](const Event& x,const Event& y){return x.time!=y.time?x.time<y.time:x.id<y.id;});
    status(evt_advance(l,128),"differential advance");ok(actual.size()==expected.size(),"differential count");
    for(size_t i=0;i<expected.size();i++)ok(actual[i].time==expected[i].time&&actual[i].id==expected[i].id,"differential dispatch");
    status(evt_loop_free(l),"differential free");
}
#ifdef __linux__
void native_half_close(){
    int sockets[2];ok(socketpair(AF_UNIX,SOCK_STREAM,0,sockets)==0,"half-close socketpair");
    auto* l=evt_loop_new(EVT_NATIVE);ok(l!=nullptr,"half-close loop");
    struct Result{int calls=0;int result=0;unsigned flags=0;int cancel=EVT_EINVAL;} result;
    evt_id id=0;
    status(evt_poll_start(l,sockets[0],EVT_DISCONNECT,[](evt_loop* loop,evt_id watch,int rc,unsigned flags,void* data){
        auto& r=*static_cast<Result*>(data);++r.calls;r.result=rc;r.flags=flags;r.cancel=evt_cancel(loop,watch);
    },&result,&id),"half-close watch");
    ok(shutdown(sockets[1],SHUT_WR)==0,"peer write half-close");
    status(evt_run(l,EVT_RUN_NOWAIT),"half-close run");
    ok(result.calls==1&&result.result==EVT_OK&&(result.flags&EVT_DISCONNECT)&&result.cancel==EVT_OK,"half-close disconnect notification");
    status(evt_loop_free(l),"half-close loop free");
    close(sockets[0]);close(sockets[1]);
}
#endif
void live_tests(evt_backend backend){
    auto o=evt_default_options(backend);o.worker_count=1;
    evt_loop* l=nullptr;status(evt_loop_new_ex(&o,&l),"new live");
    ok(evt_backend_of(l)==EVT_NATIVE,"live backend is native");
    std::atomic<int> calls{0};std::atomic<int> foreign{0};auto owner=std::this_thread::get_id();
    status(evt_hold(l),"hold");
    std::thread producer([&]{
        foreign=evt_run(l,EVT_RUN_NOWAIT);
        for(int i=0;i<1000;i++){
            evt_id id;
            if(evt_post(l,[](evt_loop*,evt_id,void* p){++*static_cast<std::atomic<int>*>(p);},&calls,&id))std::terminate();
        }
        if(evt_release(l))std::terminate();
    });
    status(evt_run(l,EVT_RUN_DEFAULT),"live threaded run");producer.join();
    ok(calls==1000&&foreign==EVT_EOWNER,"thread post and owner");
    std::vector<std::thread> producers;status(evt_hold(l),"multi-producer hold");
    for(int p=0;p<4;p++)producers.emplace_back([&]{
        for(int i=0;i<1000;i++){evt_id id;if(evt_post(l,[](evt_loop*,evt_id,void* p){++*static_cast<std::atomic<int>*>(p);},&calls,&id))std::terminate();}
    });
    std::thread release([&]{for(auto& t:producers)t.join();if(evt_release(l))std::terminate();});
    status(evt_run(l,EVT_RUN_DEFAULT),"multi-producer run");release.join();
    ok(calls==5000,"all multi-producer posts");
    std::mutex mu;std::condition_variable cv;bool started=false,finish=false;
    struct Jobs{std::mutex* mu;std::condition_variable* cv;bool* started;bool* finish;std::thread::id owner;std::atomic<int> work{0};std::vector<int> results;};
    Jobs jobs{&mu,&cv,&started,&finish,owner,0,{}};
    evt_id a,b;
    auto after=[](evt_loop*,evt_id,int r,void* p){
        auto& j=*static_cast<Jobs*>(p);if(std::this_thread::get_id()!=j.owner)throw std::runtime_error("after thread");
        j.results.push_back(r);
    };
    status(evt_work_submit(l,[](void* p){
        auto& j=*static_cast<Jobs*>(p);++j.work;std::unique_lock lock(*j.mu);*j.started=true;j.cv->notify_one();j.cv->wait(lock,[&]{return *j.finish;});
    },after,&jobs,nullptr,&a),"work1");
    {std::unique_lock lock(mu);cv.wait(lock,[&]{return started;});}
    status(evt_work_submit(l,[](void* p){++static_cast<Jobs*>(p)->work;},after,&jobs,nullptr,&b),"work2");
    ok(evt_cancel(l,a)==EVT_EBUSY,"running worker cannot cancel");status(evt_cancel(l,b),"cancel queued worker");
    ok(evt_loop_free(l)==EVT_EBUSY,"free outstanding work");
    {std::lock_guard lock(mu);finish=true;}cv.notify_one();
    status(evt_run(l,EVT_RUN_DEFAULT),"worker completion");
    ok(jobs.work==1&&jobs.results.size()==2&&jobs.results[0]==EVT_ECANCELLED&&jobs.results[1]==EVT_OK,"worker cancellation and completion");
#ifndef _WIN32
    int fds[2];ok(pipe(fds)==0,"pipe");
    struct IO{int fd,read_count;};IO io{fds[0],0};
    status(evt_poll_start(l,fds[0],EVT_READABLE,[](evt_loop* p,evt_id id,int status,unsigned flags,void* data){
        auto& io=*static_cast<IO*>(data);if(status!=0||!(flags&EVT_READABLE))throw std::runtime_error("poll status");
        char c;if(read(io.fd,&c,1)!=1||c!='x')throw std::runtime_error("poll read");
        ++io.read_count;if(evt_cancel(p,id))throw std::runtime_error("poll cancel");
    },&io,&a),"poll init");
    ok(evt_poll_start(l,fds[0],EVT_READABLE,[](evt_loop*,evt_id,int,unsigned,void*){},nullptr,&b)==EVT_EBUSY,"duplicate descriptor");
    ok(evt_loop_free(l)==EVT_EBUSY,"free live watcher");
    ok(write(fds[1],"x",1)==1,"write");
    status(evt_run(l,EVT_RUN_DEFAULT),"poll run");ok(io.read_count==1,"readiness callback");
    close(fds[0]);close(fds[1]);
#endif
    std::vector<Event> trace;status(evt_timer_start(l,5,0,record,&trace,&a),"real timer");
    status(evt_run(l,EVT_RUN_DEFAULT),"real timer run");ok(trace.size()==1,"real timer dispatched");
    evt_stats s{};status(evt_get_stats(l,&s),"stats");ok(s.callbacks>=1003&&s.work==0&&s.watches==0,"stats values");
    status(evt_loop_free(l),"live free");
}
void retired_backend_tests(){
    auto options=evt_default_options(EVT_UV);
    auto* loop=evt_loop_new(EVT_REAL);
    ok(loop!=nullptr,"default live backend");
    auto* rejected=loop;
    ok(evt_loop_new_ex(&options,&rejected)==EVT_ENOTSUP&&rejected==nullptr,"UV backend unsupported");
    ok(evt_uv_loop(loop)==nullptr,"no borrowed UV loop");
    ok(!(evt_capabilities(loop)&(EVT_CAP_UV|EVT_CAP_SIGNAL|EVT_CAP_PHASE)),"no retired capabilities");
    auto callback=[](evt_loop*,evt_id,int,unsigned,void*){};
    evt_id id=1;
    ok(evt_signal_start(loop,1,callback,nullptr,&id)==EVT_ENOTSUP&&id==0,"signal watch unsupported");
    id=1;
    ok(evt_phase_start(loop,EVT_IDLE,callback,nullptr,&id)==EVT_ENOTSUP&&id==0,"phase watch unsupported");
    status(evt_loop_free(loop),"free default loop");
}
int main(){
    virtual_tests();differential_virtual();live_tests(EVT_REAL);retired_backend_tests();
#ifdef __linux__
    native_half_close();
#endif
    std::cout<<checks<<" scheduler, worker and reactor checks passed\n";
}
