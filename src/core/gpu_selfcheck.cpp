#include "gpu_selfcheck.hpp"
#include "gpu_kernel_embedded.hpp"
#include "hardware_detail.hpp"
#include "opencl_runtime.hpp"
#include "pow.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace primminer {
namespace {
using namespace detail;
using ClContext=void*;using ClQueue=void*;using ClProgram=void*;using ClKernel=void*;using ClMem=void*;using ClEvent=void*;
using ClContextProperty=std::intptr_t;
using ContextNotify=void(PM_CL_CALL*)(const char*,const void*,std::size_t,void*);
using ProgramNotify=void(PM_CL_CALL*)(ClProgram,void*);
using CreateContext=ClContext(PM_CL_CALL*)(const ClContextProperty*,ClUInt,const ClDevice*,ContextNotify,void*,ClInt*);
using CreateQueue=ClQueue(PM_CL_CALL*)(ClContext,ClDevice,ClULong,ClInt*);
using CreateProgram=ClProgram(PM_CL_CALL*)(ClContext,ClUInt,const char**,const std::size_t*,ClInt*);
using BuildProgram=ClInt(PM_CL_CALL*)(ClProgram,ClUInt,const ClDevice*,const char*,ProgramNotify,void*);
using CreateKernel=ClKernel(PM_CL_CALL*)(ClProgram,const char*,ClInt*);
using CreateBuffer=ClMem(PM_CL_CALL*)(ClContext,ClULong,std::size_t,void*,ClInt*);
using SetArg=ClInt(PM_CL_CALL*)(ClKernel,ClUInt,std::size_t,const void*);
using Enqueue=ClInt(PM_CL_CALL*)(ClQueue,ClKernel,ClUInt,const std::size_t*,const std::size_t*,const std::size_t*,ClUInt,const ClEvent*,ClEvent*);
using ReadBuffer=ClInt(PM_CL_CALL*)(ClQueue,ClMem,ClUInt,std::size_t,std::size_t,void*,ClUInt,const ClEvent*,ClEvent*);
using Release=ClInt(PM_CL_CALL*)(void*);
constexpr ClULong cl_cpu=1ULL<<1,cl_mem_write_only=1ULL<<1,cl_mem_read_only=1ULL<<2,cl_mem_copy_host_ptr=1ULL<<5;
constexpr ClContextProperty cl_context_platform=0x1084;
constexpr ClUInt cl_device_type=0x1000;
struct Resource {
    void* value;Release release;
    Resource(void* v,Release fn):value(v),release(fn){}
    Resource(const Resource&)=delete;
    ~Resource(){if(value)release(value);}
};
void check(ClInt code,const char* phase){
    if(code!=cl_success)throw std::runtime_error(std::string(phase)+" failed (OpenCL code "+std::to_string(code)+")");
}
void handle_check(const Resource& r,ClInt code,const char* phase){
    check(code,phase);if(!r.value)throw std::runtime_error(std::string(phase)+" returned no object");
}
struct DeviceSelection{ClPlatform platform{};ClDevice device{};};
std::optional<DeviceSelection> select_device(Platforms platforms,Devices devices,ClULong type,unsigned index){
    ClUInt n=0;
    auto rc=platforms(0,nullptr,&n);
    if(rc==cl_platform_not_found||(rc==cl_success&&n==0))return std::nullopt;
    check(rc,"Platform enumeration");
    if(n>32)throw std::runtime_error("Platform count exceeds diagnostic bound");
    std::vector<ClPlatform> list(n);ClUInt actual=0;
    check(platforms(n,list.data(),&actual),"Platform list");
    if(actual!=n)throw std::runtime_error("Platform list changed");
    std::vector<DeviceSelection> entries;
    for(auto p:list){
        if(!p)throw std::runtime_error("Invalid platform entry");
        ClUInt count=0;rc=devices(p,type,0,nullptr,&count);
        if(rc==cl_device_not_found||(rc==cl_success&&count==0))continue;
        check(rc,"Device enumeration");
        if(count>64-entries.size())throw std::runtime_error("Device count exceeds diagnostic bound");
        std::vector<ClDevice> found(count);actual=0;
        check(devices(p,type,count,found.data(),&actual),"Device list");
        if(actual!=count)throw std::runtime_error("Device list changed");
        for(auto d:found){if(!d)throw std::runtime_error("Invalid device entry");entries.push_back({p,d});}
    }
    if(index>entries.size())return std::nullopt;
    return entries[index-1];
}
std::string device_name(Info info,ClDevice d){
    std::size_t len=0,actual=0;
    if(info(d,cl_device_name,0,nullptr,&len)!=cl_success||len==0||len>1024)return "Unknown device";
    std::string s(len,'\0');
    if(info(d,cl_device_name,len,s.data(),&actual)!=cl_success||actual==0||actual>len)return "Unknown device";
    s.resize(actual);if(auto pos=s.find('\0');pos!=std::string::npos)s.resize(pos);
    for(auto& c:s)if(static_cast<unsigned char>(c)<32||static_cast<unsigned char>(c)==127)c=' ';
    return s.empty()?"Unknown device":s;
}
GpuSelfcheckResult run(ClULong device_type,unsigned index,bool benchmark){
    GpuSelfcheckResult out;
    if(index<1||index>64){out.state=GpuSelfcheckResult::State::Failed;out.message="Device index must be 1..64";return out;}
    try{
        OpenClRuntime rt;
        auto platforms=rt.find<Platforms>("clGetPlatformIDs");
        auto devices=rt.find<Devices>("clGetDeviceIDs");
        auto info=rt.find<Info>("clGetDeviceInfo");
        if(!platforms||!devices||!info){out.message="OpenCL runtime unavailable";return out;}
        auto selected=select_device(platforms,devices,device_type,index);
        if(!selected){out.message="Requested local OpenCL device was not found";return out;}
        const auto device=selected->device;
        out.device=device_name(info,device);
        ClULong reported_type=0;std::size_t size=0;
        check(info(device,cl_device_type,sizeof(reported_type),&reported_type,&size),"Device type");
        if(size!=sizeof reported_type||(reported_type&device_type)==0)throw std::runtime_error("Device type mismatch");
#define PM_LOAD(type,var,name) auto var=rt.find<type>(name);if(!var)throw std::runtime_error("Required OpenCL function unavailable: " name)
        PM_LOAD(CreateContext,create_context,"clCreateContext");
        PM_LOAD(CreateQueue,create_queue,"clCreateCommandQueue");
        PM_LOAD(CreateProgram,create_program,"clCreateProgramWithSource");
        PM_LOAD(BuildProgram,build,"clBuildProgram");
        PM_LOAD(CreateKernel,create_kernel,"clCreateKernel");
        PM_LOAD(CreateBuffer,create_buffer,"clCreateBuffer");
        PM_LOAD(SetArg,set_arg,"clSetKernelArg");
        PM_LOAD(Enqueue,enqueue,"clEnqueueNDRangeKernel");
        PM_LOAD(ReadBuffer,read,"clEnqueueReadBuffer");
        PM_LOAD(Release,release_context,"clReleaseContext");
        PM_LOAD(Release,release_queue,"clReleaseCommandQueue");
        PM_LOAD(Release,release_program,"clReleaseProgram");
        PM_LOAD(Release,release_kernel,"clReleaseKernel");
        PM_LOAD(Release,release_mem,"clReleaseMemObject");
#undef PM_LOAD
        const ClContextProperty properties[]={cl_context_platform,reinterpret_cast<ClContextProperty>(selected->platform),0};
        ClInt error=0;
        Resource context(create_context(properties,1,&device,nullptr,nullptr,&error),release_context);
        handle_check(context,error,"Context creation");
        Resource queue(create_queue(context.value,device,0,&error),release_queue);
        handle_check(queue,error,"Queue creation");
        const char* source=gpu_kernel_source;const std::size_t length=sizeof(gpu_kernel_source)-1;
        Resource program(create_program(context.value,1,&source,&length,&error),release_program);
        handle_check(program,error,"Program creation");
        check(build(program.value,1,&device,"-cl-std=CL1.2",nullptr,nullptr),"Kernel compilation");
        Resource kernel(create_kernel(program.value,"primminer_share_fixture",&error),release_kernel);
        handle_check(kernel,error,"Kernel creation");
        using clock=std::chrono::steady_clock;
        auto batch=[&](zeev::Work work,ClUInt start,std::size_t count,bool timed){
            // No path accepts arbitrary pool work or an unbounded range.
            if(count<1||count>gpu_benchmark_batch||
               std::uint64_t(start)+count>std::uint64_t(std::numeric_limits<ClUInt>::max())+1)
                throw std::runtime_error("Invalid offline diagnostic batch");
            std::vector<std::uint8_t> digests(count*32u);
            Resource input(create_buffer(context.value,cl_mem_read_only|cl_mem_copy_host_ptr,work.size(),work.data(),&error),release_mem);
            handle_check(input,error,"Input buffer");
            Resource output(create_buffer(context.value,cl_mem_write_only,digests.size(),nullptr,&error),release_mem);
            handle_check(output,error,"Output buffer");
            check(set_arg(kernel.value,0,sizeof(input.value),&input.value),"Input argument");
            check(set_arg(kernel.value,1,sizeof(start),&start),"Nonce argument");
            check(set_arg(kernel.value,2,sizeof(output.value),&output.value),"Output argument");
            auto begun=clock::now();
            check(enqueue(queue.value,kernel.value,1,nullptr,&count,nullptr,0,nullptr,nullptr),"Fixture dispatch");
            check(read(queue.value,output.value,1,0,digests.size(),digests.data(),0,nullptr,nullptr),"Fixture read");
            if(timed)out.dispatch_read_seconds+=std::chrono::duration<double>(clock::now()-begun).count();
            for(unsigned i=0;i<count;++i){
                auto candidate=work;zeev::set_nonce(candidate,start+i);
                auto digest=zeev::share_hash(candidate,zeev::WorkFormat::ZeevPreparedCommit);
                if(!std::equal(digest.begin(),digest.end(),digests.begin()+32u*i))
                    throw std::runtime_error("Digest mismatch: device output rejected");
                if(timed)++out.verified_benchmark_hashes;else ++out.verified_hashes;
            }
        };
        constexpr std::array<ClUInt,4> starts={0,255,0x12345678u,std::numeric_limits<ClUInt>::max()-16u};
        for(unsigned fixture=0;fixture<starts.size();++fixture){
            zeev::Work work{};
            if(fixture!=0)for(unsigned i=0;i<work.size();++i)work[i]=static_cast<std::uint8_t>(i*31u+fixture*91u);
            batch(work,starts[fixture],17,false);
        }
        if(benchmark){
            // After mandatory verified warm-up, 8 disjoint fixed 512-digest batches.
            // All output is verified on the host. Stop requesting work at the
            // first failure; no retries, no repeated or sustained GPU sessions.
            const auto begun=clock::now();
            zeev::Work work{};
            for(unsigned i=0;i<work.size();++i)work[i]=static_cast<std::uint8_t>(i*19u+73u);
            for(ClUInt start=0;start<gpu_benchmark_hashes;start+=gpu_benchmark_batch){
                if(clock::now()-begun>std::chrono::seconds(10))
                    throw std::runtime_error("Offline benchmark deadline exceeded");
                batch(work,0x00800000u+start,gpu_benchmark_batch,true);
            }
            out.benchmark_wall_seconds=std::chrono::duration<double>(clock::now()-begun).count();
            if(out.verified_benchmark_hashes!=gpu_benchmark_hashes||
               !std::isfinite(out.dispatch_read_seconds)||out.dispatch_read_seconds<=0||
               !std::isfinite(out.benchmark_wall_seconds)||out.benchmark_wall_seconds<=0||
               out.benchmark_wall_seconds<out.dispatch_read_seconds)
                throw std::runtime_error("Invalid measured benchmark result");
        }
        out.state=GpuSelfcheckResult::State::Passed;
        out.message=benchmark?"All self-check and benchmark digests matched CPU reference. No network or mining rewards.":
            "All fixed fixture digests matched CPU reference. No network or mining rewards.";
    }catch(const std::exception& e){out.state=GpuSelfcheckResult::State::Failed;out.message=e.what();}
    return out;
}
}
GpuSelfcheckResult gpu_selfcheck(unsigned index){return run(cl_gpu,index,false);}
GpuSelfcheckResult gpu_benchmark(unsigned index){return run(cl_gpu,index,true);}
GpuSelfcheckResult detail::opencl_cpu_fixture(){return run(cl_cpu,1,false);}
GpuSelfcheckResult detail::opencl_cpu_benchmark_fixture(){return run(cl_cpu,1,true);}
}
