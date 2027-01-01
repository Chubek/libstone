#include <archcompute/compute.hpp>
#include <simdette/simdette.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <condition_variable>
#include <deque>
#include <limits>
#include <future>
#include <mutex>
#include <thread>
#include <stdexcept>
namespace archcompute {
namespace {
static_assert(sizeof(float)==sizeof(Word)&&std::numeric_limits<float>::is_iec559);
class CpuPool {
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<std::function<void()>> queue_;
    std::vector<std::thread> workers_;
    bool stopping_=false;
    void stop() noexcept {
        {std::lock_guard lock(mutex_);stopping_=true;}
        ready_.notify_all();
        for(auto& worker:workers_)worker.join();
    }
public:
    explicit CpuPool(unsigned count){
        try {
            for(unsigned i=0;i<count;++i)workers_.emplace_back([this]{
                for(;;){
                    std::function<void()> job;
                    {
                        std::unique_lock lock(mutex_);
                        ready_.wait(lock,[this]{return stopping_||!queue_.empty();});
                        if(stopping_&&queue_.empty())return;
                        job=std::move(queue_.front());queue_.pop_front();
                    }
                    job();
                }
            });
        } catch(...) {stop();throw;}
    }
    ~CpuPool(){stop();}
    std::future<void> submit(std::function<void()> job){
        auto task=std::make_shared<std::packaged_task<void()>>(std::move(job));
        auto result=task->get_future();
        {std::lock_guard lock(mutex_);queue_.emplace_back([task]{(*task)();});}
        ready_.notify_one();
        return result;
    }
};
Word integer(Op op,Word a,Word b){
    switch(op){case AC_ADD:return a+b;case AC_SUB:return a-b;case AC_MUL:return a*b;
        case AC_AND:return a&b;case AC_OR:return a|b;case AC_XOR:return a^b;
        case AC_MIN:return std::min(a,b);case AC_MAX:return std::max(a,b);default:throw std::invalid_argument("invalid integer operation");}
}
Word floating(Op op,Word a,Word b){
    const float x=std::bit_cast<float>(a),y=std::bit_cast<float>(b);
    switch(op){case AC_ADD:return std::bit_cast<Word>(x+y);case AC_SUB:return std::bit_cast<Word>(x-y);case AC_MUL:return std::bit_cast<Word>(x*y);default:throw std::invalid_argument("invalid float operation");}
}
void check(Type type,Op op,std::span<const Word> a,std::span<const Word> b,std::span<Word> out){
    if(!valid_operation(type,op)||a.empty()||(op==AC_SUM?(!b.empty()||out.size()!=1):(a.size()!=b.size()||a.size()!=out.size())))throw std::invalid_argument("invalid CPU dispatch");
}
void scalar(Type t,Op op,std::span<const Word> a,std::span<const Word> b,std::span<Word> out){
    check(t,op,a,b,out);
    if(op==AC_SUM){Word v=0;for(auto x:a)v+=x;out[0]=v;return;}
    for(std::size_t i=0;i<a.size();++i)out[i]=t==AC_U32?integer(op,a[i],b[i]):floating(op,a[i],b[i]);
}
void simd(Type t,Op op,std::span<const Word> a,std::span<const Word> b,std::span<Word> out){
    check(t,op,a,b,out);
    using U=simdette::batch<Word>;using F=simdette::batch<float>;
    std::size_t i=0;
    if(op==AC_SUM){
        U s(Word{0});
        for(;a.size()-i>=U::width;i+=U::width)s=s+U(a.data()+i);
        Word result=0;for(auto v:s.array())result+=v;for(;i<a.size();++i)result+=a[i];out[0]=result;return;
    }
    if(t==AC_U32){
        for(;a.size()-i>=U::width;i+=U::width){
            U x(a.data()+i),y(b.data()+i),z;
            switch(op){case AC_ADD:z=x+y;break;case AC_SUB:z=x-y;break;case AC_MUL:z=x*y;break;
            case AC_AND:z=x&y;break;case AC_OR:z=x|y;break;case AC_XOR:z=x^y;break;
            case AC_MIN:z=x.zip(y,[](Word v,Word w){return std::min(v,w);});break;
            case AC_MAX:z=x.zip(y,[](Word v,Word w){return std::max(v,w);});break;default:throw std::invalid_argument("invalid SIMD op");}
            z.store_unaligned(out.data()+i);
        }
    }else{
        for(;a.size()-i>=F::width;i+=F::width){
            std::array<float,F::width> x{},y{};std::memcpy(x.data(),a.data()+i,F::bytes);std::memcpy(y.data(),b.data()+i,F::bytes);
            F p=F::from_array(x),q=F::from_array(y),r;
            switch(op){case AC_ADD:r=p+q;break;case AC_SUB:r=p-q;break;case AC_MUL:r=p*q;break;default:throw std::invalid_argument("invalid SIMD float op");}
            auto arr=r.array();std::memcpy(out.data()+i,arr.data(),F::bytes);
        }
    }
    if(i<a.size())scalar(t,op,a.subspan(i),b.subspan(i),out.subspan(i));
}
}
Provider scalar_cpu(){
    Resource r;r.id="cpu.scalar";r.domain="host.cpu";r.label="Portable scalar CPU";r.kind=AC_CPU;r.access=AC_NATIVE;
    r.type_mask|=AC_TYPE_BIT(AC_F32);r.ns_per_word=3.0;r.latency_ns=200;
    return {r,scalar};
}
Provider simd_cpu(){
    Resource r=scalar_cpu().resource;r.id="cpu.simd";r.label="Simdette CPU";
    r.ns_per_word=simdette::batch<Word>::width>1?1.0:3.0;r.latency_ns=300;
    return {r,simd};
}
Provider parallel_cpu(unsigned threads){
    if(!threads)threads=std::clamp(std::thread::hardware_concurrency(),1u,16u);
    if(threads>64)throw std::invalid_argument("CPU thread count limit");
    auto r=simd_cpu().resource;r.id="cpu.parallel."+std::to_string(threads);r.label="Multicore Simdette CPU";
    r.latency_ns=20000;r.ns_per_word=std::max(0.1,r.ns_per_word/threads);
    auto pool=std::make_shared<CpuPool>(threads);
    return {r,[threads,pool](Type t,Op op,std::span<const Word> a,std::span<const Word> b,std::span<Word> out){
        check(t,op,a,b,out);
        auto n=std::min<std::size_t>(threads,std::max<std::size_t>(1,a.size()/8192));
        if(n==1){simd(t,op,a,b,out);return;}
        std::vector<Word> partials(n);
        std::vector<std::future<void>> tasks;
        tasks.reserve(n);
        std::exception_ptr error;
        try {
            for(std::size_t i=0;i<n;++i){
                auto begin=(a.size()/n)*i, end=i+1==n?a.size():(a.size()/n)*(i+1);
                auto count=end-begin;
                tasks.push_back(pool->submit([&,i,begin,count](){
                    simd(t,op,a.subspan(begin,count),op==AC_SUM?std::span<const Word>{}:b.subspan(begin,count),
                         op==AC_SUM?std::span<Word>(&partials[i],1):out.subspan(begin,count));
                }));
            }
        } catch(...) {error=std::current_exception();}
        for(auto& task:tasks)try{task.get();}catch(...){if(!error)error=std::current_exception();}
        if(error)std::rethrow_exception(error);
        if(op==AC_SUM){Word v=0;for(auto x:partials)v+=x;out[0]=v;}
    }};
}
Provider virtual_device(Resource r){
    r.kind=AC_VIRTUAL;r.access=AC_SIMULATED;validate_resource(r);
    return {std::move(r),scalar};
}
}
