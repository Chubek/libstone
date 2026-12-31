#include <archcompute/compute.hpp>
#include <algorithm>
#include <bit>
#include <memory>
#include <mutex>
#include <stdexcept>
#ifdef ARCHCOMPUTE_OPENCL
#define CL_TARGET_OPENCL_VERSION 120
#ifdef __APPLE__
#include <OpenCL/opencl.h>
#else
#include <CL/cl.h>
#endif
namespace archcompute {
namespace {
void check(cl_int err,const char* call){if(err!=CL_SUCCESS)throw std::runtime_error(std::string(call)+": OpenCL status "+std::to_string(err));}
template<class T>T info(cl_device_id d,cl_device_info param){T v{};check(clGetDeviceInfo(d,param,sizeof(v),&v,nullptr),"clGetDeviceInfo");return v;}
std::string device_name(cl_device_id d){
    std::size_t n=0;check(clGetDeviceInfo(d,CL_DEVICE_NAME,0,nullptr,&n),"CL_DEVICE_NAME");
    if(!n||n>512)throw std::runtime_error("invalid OpenCL device name");
    std::string s(n,'\0');check(clGetDeviceInfo(d,CL_DEVICE_NAME,n,s.data(),nullptr),"CL_DEVICE_NAME");if(auto pos=s.find('\0');pos!=std::string::npos)s.resize(pos);return s;
}
constexpr const char* kernel_text=R"CLC(
__kernel void ac_vec(__global const uint *a, __global const uint *b,
                     __global uint *out, uint type, uint op) {
    size_t i=get_global_id(0); uint x=a[i],y=b[i],z=0;
    if(type==2u){
        float p=as_float(x),q=as_float(y),r=0.0f;
        if(op==1u)r=p+q;else if(op==2u)r=p-q;else if(op==3u)r=p*q;
        z=as_uint(r);
    }else{
        switch(op){case 1:z=x+y;break;case 2:z=x-y;break;case 3:z=x*y;break;
        case 4:z=x&y;break;case 5:z=x|y;break;case 6:z=x^y;break;
        case 7:z=min(x,y);break;case 8:z=max(x,y);break;}
    }
    out[i]=z;
}
)CLC";
struct Mem{
    cl_mem handle{};
    ~Mem(){if(handle)clReleaseMemObject(handle);}
    Mem()=default;Mem(const Mem&)=delete;Mem& operator=(const Mem&)=delete;
};
struct State{
    std::mutex mutex;
    cl_device_id device{};
    cl_context context{};
    cl_command_queue queue{};
    cl_program program{};
    cl_kernel kernel{};
    ~State(){if(kernel)clReleaseKernel(kernel);if(program)clReleaseProgram(program);if(queue)clReleaseCommandQueue(queue);if(context)clReleaseContext(context);}
    explicit State(cl_device_id d):device(d){}
    void initialize(){
        if(kernel)return;
        // This provider is serialized by the engine's execution domain.
        if(context)throw std::runtime_error("previous OpenCL initialization failed");
        cl_int e=0;context=clCreateContext(nullptr,1,&device,nullptr,nullptr,&e);check(e,"clCreateContext");
        queue=clCreateCommandQueue(context,device,0,&e);check(e,"clCreateCommandQueue");
        auto text=kernel_text;program=clCreateProgramWithSource(context,1,&text,nullptr,&e);check(e,"clCreateProgramWithSource");
        e=clBuildProgram(program,1,&device,"-cl-std=CL1.2",nullptr,nullptr);
        if(e!=CL_SUCCESS){
            std::size_t n=0;clGetProgramBuildInfo(program,device,CL_PROGRAM_BUILD_LOG,0,nullptr,&n);
            std::string log;if(n&&n<=65536){log.resize(n);clGetProgramBuildInfo(program,device,CL_PROGRAM_BUILD_LOG,n,log.data(),nullptr);}
            throw std::runtime_error("OpenCL program build failed: "+std::to_string(e)+" "+log);
        }
        kernel=clCreateKernel(program,"ac_vec",&e);check(e,"clCreateKernel");
    }
    void dispatch(Type t,Op op,std::span<const Word> a,std::span<const Word> b,std::span<Word> out){
        if(!valid_operation(t,op)||op==AC_SUM||a.empty()||b.size()!=a.size()||out.size()!=a.size())throw std::invalid_argument("invalid OpenCL dispatch");
        std::lock_guard lock(mutex);
        initialize();cl_int e=0;auto bytes=a.size_bytes();Mem x,y,z;
        x.handle=clCreateBuffer(context,CL_MEM_READ_ONLY|CL_MEM_COPY_HOST_PTR,bytes,const_cast<Word*>(a.data()),&e);check(e,"clCreateBuffer A");
        y.handle=clCreateBuffer(context,CL_MEM_READ_ONLY|CL_MEM_COPY_HOST_PTR,bytes,const_cast<Word*>(b.data()),&e);check(e,"clCreateBuffer B");
        z.handle=clCreateBuffer(context,CL_MEM_WRITE_ONLY,bytes,nullptr,&e);check(e,"clCreateBuffer output");
        cl_uint ty=t,operation=op;
        check(clSetKernelArg(kernel,0,sizeof(x.handle),&x.handle),"clSetKernelArg A");
        check(clSetKernelArg(kernel,1,sizeof(y.handle),&y.handle),"clSetKernelArg B");
        check(clSetKernelArg(kernel,2,sizeof(z.handle),&z.handle),"clSetKernelArg output");
        check(clSetKernelArg(kernel,3,sizeof(ty),&ty),"clSetKernelArg type");
        check(clSetKernelArg(kernel,4,sizeof(operation),&operation),"clSetKernelArg operation");
        auto n=a.size();check(clEnqueueNDRangeKernel(queue,kernel,1,nullptr,&n,nullptr,0,nullptr,nullptr),"clEnqueueNDRangeKernel");
        check(clEnqueueReadBuffer(queue,z.handle,CL_TRUE,0,bytes,out.data(),0,nullptr,nullptr),"clEnqueueReadBuffer");
    }
};
}
bool opencl_available() noexcept{return true;}
std::vector<Provider> opencl_devices(){
    cl_uint np=0;auto e=clGetPlatformIDs(0,nullptr,&np);
    if(e==-1001||(!np&&e==CL_SUCCESS))return {}; // CL_PLATFORM_NOT_FOUND_KHR
    check(e,"clGetPlatformIDs");if(np>32)throw std::runtime_error("OpenCL platform limit");
    std::vector<cl_platform_id> platforms(np);check(clGetPlatformIDs(np,platforms.data(),nullptr),"clGetPlatformIDs");
    std::vector<Provider> out;
    for(std::size_t i=0;i<platforms.size();++i){
        cl_uint nd=0;e=clGetDeviceIDs(platforms[i],CL_DEVICE_TYPE_ALL,0,nullptr,&nd);if(e==CL_DEVICE_NOT_FOUND)continue;
        check(e,"clGetDeviceIDs");if(!nd)continue;if(nd>32||out.size()+nd>32)throw std::runtime_error("OpenCL device limit");
        std::vector<cl_device_id> devices(nd);check(clGetDeviceIDs(platforms[i],CL_DEVICE_TYPE_ALL,nd,devices.data(),nullptr),"clGetDeviceIDs");
        for(std::size_t j=0;j<devices.size();++j){
            auto d=devices[j];
            if(!info<cl_bool>(d,CL_DEVICE_AVAILABLE)||!info<cl_bool>(d,CL_DEVICE_COMPILER_AVAILABLE))continue;
            if(bool(info<cl_bool>(d,CL_DEVICE_ENDIAN_LITTLE))!=(std::endian::native==std::endian::little))continue;
            auto typ=info<cl_device_type>(d,CL_DEVICE_TYPE);
            Resource r;r.id="opencl."+std::to_string(i)+"."+std::to_string(j);r.domain=typ&CL_DEVICE_TYPE_CPU?"host.cpu":r.id;
            r.label=device_name(d);r.access=AC_RUNTIME;r.kind=typ&CL_DEVICE_TYPE_GPU?AC_GPU:typ&CL_DEVICE_TYPE_CPU?AC_CPU:AC_OTHER;
            auto alloc=info<cl_ulong>(d,CL_DEVICE_MAX_MEM_ALLOC_SIZE),global=info<cl_ulong>(d,CL_DEVICE_GLOBAL_MEM_SIZE);
            r.memory_bytes=std::min<std::uint64_t>(global,alloc>UINT64_MAX/3?UINT64_MAX:alloc*3);
            r.max_words=std::min<std::uint64_t>(alloc/4,1u<<24);if(r.memory_bytes<12||r.max_words==0)continue;
            r.op_mask=integer_ops&~AC_OP_BIT(AC_SUM);
            constexpr cl_device_fp_config required=CL_FP_DENORM|CL_FP_INF_NAN|CL_FP_ROUND_TO_NEAREST;
            if((info<cl_device_fp_config>(d,CL_DEVICE_SINGLE_FP_CONFIG)&required)==required)r.type_mask|=AC_TYPE_BIT(AC_F32);
            r.latency_ns=50000;r.ns_per_word=1;r.transfer_ns_per_word=2;
            auto state=std::make_shared<State>(d);validate_resource(r);
            out.push_back({std::move(r),[state](Type t,Op op,std::span<const Word> a,std::span<const Word> b,std::span<Word> out){state->dispatch(t,op,a,b,out);}});
        }
    }
    return out;
}
}
#else
namespace archcompute {
bool opencl_available() noexcept{return false;}
std::vector<Provider> opencl_devices(){return {};}
}
#endif
