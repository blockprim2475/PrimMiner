#include "gpu_selfcheck.hpp"
#include "gpu_batch_policy.hpp"
#include "gpu_target_fixture.hpp"
#include "gpu_mock_fixture.hpp"
#include "gpu_digest_verifier.hpp"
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
#include <sstream>
#include <thread>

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
GpuIdentity identity(Info info,ClDevice d){
    GpuIdentity id;
    ClUInt vendor=0;std::size_t n=0;
    if(info(d,0x1001,sizeof vendor,&vendor,&n)!=cl_success||n!=sizeof vendor||vendor!=0x10de)return id;
    id.nvidia=true;
    if(info(d,0x1030,0,nullptr,&n)!=cl_success||n<1||n>65536)return id;
    std::string ext(n,'\0');std::size_t actual=0;
    if(info(d,0x1030,n,ext.data(),&actual)!=cl_success||actual!=n)return id;
    if(auto pos=ext.find('\0');pos!=std::string::npos)ext.resize(pos);
    auto has=[&](const char* name){std::istringstream in(ext);std::string word;while(in>>word)if(word==name)return true;return false;};
    std::array<std::uint32_t,4> pci{};
    if(has("cl_khr_pci_bus_info")&&info(d,0x410f,sizeof pci,pci.data(),&actual)==cl_success&&actual==sizeof pci&&!pci_id(pci).empty())id.pci=pci;
    std::array<unsigned char,16> uuid{};
    if(has("cl_khr_device_uuid")&&info(d,0x106a,sizeof uuid,uuid.data(),&actual)==cl_success&&actual==sizeof uuid&&!uuid_id(uuid).empty())id.uuid=uuid;
    // NVIDIA's older OpenCL extension exposes only bus and slot, not PCI domain.
    // Do not guess a domain or trust enumeration order when KHR identifiers are absent.
    return id;
}
struct PilotScan { zeev::Work work; zeev::Hash target; std::uint32_t start; unsigned count; };
GpuSelfcheckResult run(ClULong device_type,unsigned index,bool benchmark,unsigned seconds=0,unsigned intensity=0,MonitorProgress progress={},bool persistent_fixture=false,unsigned verification_workers=1,unsigned hash_cap=gpu_monitor_standard_hashes,bool target_fixture=false,unsigned mock_job=0,const PilotScan* pilot=nullptr){
    GpuSelfcheckResult out;
    if(index<1||index>64){out.state=GpuSelfcheckResult::State::Failed;out.message="Device index must be 1..64";return out;}
    if(pilot&&(!valid_target_batch(pilot->start,pilot->count)||pilot->count>gpu_pilot_batch_max)){
        out.state=GpuSelfcheckResult::State::Failed;out.message="Invalid bounded GPU pilot range";return out;
    }
    // The CPU-only fixture exercises a fixed test sequence, never the monitored GPU loop.
    if(!valid_verifier_workers(verification_workers)){
        out.state=GpuSelfcheckResult::State::Failed;out.message="CPU verification workers must be 1, 2, 4 or 8";return out;
    }
    if((seconds&&!valid_gpu_monitor_budget(seconds,hash_cap))||
       (!seconds&&hash_cap!=gpu_monitor_standard_hashes)){
        out.state=GpuSelfcheckResult::State::Failed;out.message="Invalid diagnostic hash cap";return out;
    }
    if(persistent_fixture&&(device_type!=cl_cpu||seconds||benchmark)){
        out.state=GpuSelfcheckResult::State::Failed;out.message="Invalid persistent test mode";return out;
    }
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
        std::unique_ptr<NvidiaMonitor> monitor;
        auto thermal_check=[&]{
            if(!monitor)return;
            const auto blocked=thermal_block(monitor->temperature());
            if(!blocked.empty())throw std::runtime_error(blocked);
        };
        if(seconds||((target_fixture||mock_job||pilot)&&device_type==cl_gpu)){
            monitor=std::make_unique<NvidiaMonitor>(identity(info,device));
            if(!monitor->matched()){out.message=monitor->message();return out;}
            thermal_check();
        }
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
        auto batch=[&](zeev::Work work,ClUInt start,std::size_t count,int group){
            thermal_check();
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
            thermal_check();
            auto begun=clock::now();
            check(enqueue(queue.value,kernel.value,1,nullptr,&count,nullptr,0,nullptr,nullptr),"Fixture dispatch");
            check(read(queue.value,output.value,1,0,digests.size(),digests.data(),0,nullptr,nullptr),"Fixture read");
            if(group==1)out.dispatch_read_seconds+=std::chrono::duration<double>(clock::now()-begun).count();
            for(unsigned i=0;i<count;++i){
                auto candidate=work;zeev::set_nonce(candidate,start+i);
                auto digest=zeev::share_hash(candidate,zeev::WorkFormat::ZeevPreparedCommit);
                if(!std::equal(digest.begin(),digest.end(),digests.begin()+32u*i))
                    throw std::runtime_error("Digest mismatch: device output rejected");
                if(group==1)++out.verified_benchmark_hashes;else ++out.verified_hashes;
            }
            thermal_check();
        };
        constexpr std::array<ClUInt,4> starts={0,255,0x12345678u,std::numeric_limits<ClUInt>::max()-16u};
        for(unsigned fixture=0;fixture<starts.size();++fixture){
            zeev::Work work{};
            if(fixture!=0)for(unsigned i=0;i<work.size();++i)work[i]=static_cast<std::uint8_t>(i*31u+fixture*91u);
            batch(work,starts[fixture],17,false);
        }
        if(target_fixture||mock_job||pilot){
            // Byte-per-nonce flags; exact reference flags, then independent CPU rehash of positives.
            Resource search(create_kernel(program.value,"primminer_target_fixture",&error),release_kernel);
            handle_check(search,error,"Target kernel creation");
            auto work=pilot?pilot->work:mock_job?mock_work(mock_job):target_fixture_work();
            const auto target=pilot?pilot->target:mock_job?mock_target():target_fixture_target();
            auto scan=[&](const zeev::Hash& threshold,ClUInt start,std::size_t count,
                          std::span<const unsigned> expected,bool measured){
                if(!valid_target_batch(start,count))throw std::runtime_error("Invalid target fixture range");
                thermal_check();
                std::vector<std::uint8_t> flags(count,0xa5);
                Resource input(create_buffer(context.value,cl_mem_read_only|cl_mem_copy_host_ptr,
                    work.size(),work.data(),&error),release_mem);
                handle_check(input,error,"Target input buffer");
                // Buffer creation copies the threshold into driver memory.
                auto threshold_copy=threshold;
                Resource bound(create_buffer(context.value,cl_mem_read_only|cl_mem_copy_host_ptr,
                    threshold_copy.size(),threshold_copy.data(),&error),release_mem);
                handle_check(bound,error,"Target threshold buffer");
                Resource output(create_buffer(context.value,cl_mem_write_only|cl_mem_copy_host_ptr,
                    flags.size(),flags.data(),&error),release_mem);
                handle_check(output,error,"Target flag buffer");
                check(set_arg(search.value,0,sizeof(input.value),&input.value),"Target input argument");
                check(set_arg(search.value,1,sizeof(start),&start),"Target start argument");
                check(set_arg(search.value,2,sizeof(bound.value),&bound.value),"Target threshold argument");
                check(set_arg(search.value,3,sizeof(output.value),&output.value),"Target output argument");
                thermal_check();
                const auto begun=clock::now();
                check(enqueue(queue.value,search.value,1,nullptr,&count,nullptr,0,nullptr,nullptr),"Target fixture dispatch");
                check(read(queue.value,output.value,1,0,flags.size(),flags.data(),0,nullptr,nullptr),"Target flag read");
                const auto elapsed=std::chrono::duration<double>(clock::now()-begun).count();
                thermal_check();
                const auto hits=verify_target_flags(work,threshold,start,flags,expected);
                thermal_check();
                if(measured){
                    out.target_attempted+=static_cast<unsigned>(count);
                    out.target_verified_candidates+=hits;
                    out.target_dispatch_read_seconds+=elapsed;
                    if(mock_job||pilot)for(unsigned i=0;i<count;++i)if(flags[i]){
                        auto candidate=work;zeev::set_nonce(candidate,start+i);
                        out.mock_candidates.emplace_back(start+i,zeev::share_hash(candidate,zeev::WorkFormat::ZeevPreparedCommit));
                    }
                }else out.target_preflight_flags+=static_cast<unsigned>(count);
            };
            // Exact equality, all/none, and the end of the 32-bit nonce range.
            const auto edge=std::numeric_limits<ClUInt>::max()-16u;
            auto equal_work=work;zeev::set_nonce(equal_work,edge+8u);
            auto equal=zeev::share_hash(equal_work,zeev::WorkFormat::ZeevPreparedCommit);
            zeev::Hash all{};all.fill(0xff);zeev::Hash none{};
            for(const auto& threshold:{all,none,equal}){
                const auto expected=reference_offsets(work,threshold,edge,17);
                scan(threshold,edge,17,expected,false);
            }
            const auto begun=clock::now();
            if(pilot){
                // Deliberately verify every flag against the CPU for the first
                // variable-work alpha. The Python caller independently rehashes
                // the candidate it may submit. Never infer a sustained rate.
                const auto expected=reference_offsets(work,target,pilot->start,pilot->count);
                scan(target,pilot->start,pilot->count,expected,true);
            }else if(mock_job){
                const auto expected=mock_expected(mock_job);
                // Fixed synthetic node header, full exact expected range; one bounded batch.
                scan(target,0,mock_nonce_count,expected,true);
            }else for(unsigned offset=0;offset<target_fixture_count;offset+=target_fixture_batch){
                if(clock::now()-begun>std::chrono::seconds(10))
                    throw std::runtime_error("Target search deadline exceeded");
                std::vector<unsigned> expected;
                for(auto hit:target_fixture_offsets)
                    if(hit>=offset&&hit<offset+target_fixture_batch)expected.push_back(hit-offset);
                scan(target,target_fixture_start+offset,target_fixture_batch,expected,true);
            }
            out.target_elapsed_seconds=std::chrono::duration<double>(clock::now()-begun).count();
            if(out.target_attempted!=(pilot?pilot->count:mock_job?mock_nonce_count:target_fixture_count)||
               (!pilot&&out.target_verified_candidates!=(mock_job?mock_expected(mock_job).size():target_fixture_offsets.size()))||
               ((mock_job||pilot)&&out.mock_candidates.size()!=out.target_verified_candidates)||
               out.target_preflight_flags!=51||!std::isfinite(out.target_elapsed_seconds)||
               out.target_dispatch_read_seconds<=0||out.target_elapsed_seconds<out.target_dispatch_read_seconds)
                throw std::runtime_error("Incomplete target fixture result");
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
        if(seconds||persistent_fixture){
            // One immutable synthetic input and one reusable maximum-size output buffer.
            // The original short reference and benchmark paths above remain unchanged.
            // Only the nonce changes per dispatch. All output bytes in the active range
            // are still read back and individually checked against the CPU reference.
            const auto setup_started=clock::now();
            thermal_check();
            zeev::Work work{};
            for(unsigned i=0;i<work.size();++i)work[i]=static_cast<std::uint8_t>(i*23u+117u);
            std::vector<std::uint8_t> digests(gpu_monitor_batch_max*32u);
            Resource input(create_buffer(context.value,cl_mem_read_only|cl_mem_copy_host_ptr,work.size(),work.data(),&error),release_mem);
            handle_check(input,error,"Persistent input buffer");
            Resource output(create_buffer(context.value,cl_mem_write_only,digests.size(),nullptr,&error),release_mem);
            handle_check(output,error,"Persistent output buffer");
            check(set_arg(kernel.value,0,sizeof(input.value),&input.value),"Persistent input argument");
            check(set_arg(kernel.value,2,sizeof(output.value),&output.value),"Persistent output argument");
            GpuDigestVerifier verifier(verification_workers);
            out.monitored_requested_workers=verification_workers;
            out.monitored_verification_workers=verifier.workers();
            out.monitored_hash_cap=hash_cap;
            out.monitored_requested_seconds=seconds;
            thermal_check();
            out.persistent_setup_seconds=std::chrono::duration<double>(clock::now()-setup_started).count();
            auto persistent_batch=[&](ClUInt start,std::size_t count,
                std::optional<clock::time_point> deadline=std::nullopt)->std::optional<double>{
                if(count<1||count>gpu_monitor_batch_max||
                   std::uint64_t(start)+count>std::uint64_t(std::numeric_limits<ClUInt>::max())+1||
                   count>hash_cap-out.verified_monitored_hashes)
                    throw std::runtime_error("Invalid persistent diagnostic batch");
                check(set_arg(kernel.value,1,sizeof(start),&start),"Persistent nonce argument");
                thermal_check();
                // If telemetry consumed the remaining budget, do not enqueue a new batch.
                const auto dispatch_started=clock::now();
                if(deadline&&!gpu_monitor_can_dispatch(dispatch_started,*deadline,out.verified_monitored_hashes,hash_cap))
                    return std::nullopt;
                check(enqueue(queue.value,kernel.value,1,nullptr,&count,nullptr,0,nullptr,nullptr),"Persistent fixture dispatch");
                const auto enqueued=clock::now();
                check(read(queue.value,output.value,1,0,count*32u,digests.data(),0,nullptr,nullptr),"Persistent fixture read");
                const auto read_finished=clock::now();
                const auto dispatch_seconds=std::chrono::duration<double>(read_finished-dispatch_started).count();
                const auto enqueue_seconds=std::chrono::duration<double>(enqueued-dispatch_started).count();
                const auto read_seconds=std::chrono::duration<double>(read_finished-enqueued).count();
                thermal_check();
                const auto verify_started=clock::now();
                verifier.verify(work,start,static_cast<unsigned>(count),
                    std::span<const std::uint8_t>(digests.data(),count*32u));
                const auto verify_seconds=std::chrono::duration<double>(clock::now()-verify_started).count();
                thermal_check();
                // Accept a whole batch only after all digests and thermal checks succeed.
                out.verified_monitored_hashes+=static_cast<unsigned>(count);
                ++out.monitored_batches;
                out.monitored_largest_batch=std::max(out.monitored_largest_batch,static_cast<unsigned>(count));
                out.monitored_dispatch_read_seconds+=dispatch_seconds;
                out.monitored_enqueue_seconds+=enqueue_seconds;
                out.monitored_blocking_read_seconds+=read_seconds;
                out.monitored_cpu_verify_seconds+=verify_seconds;
                return dispatch_seconds;
            };
            const auto begun=clock::now();
            if(persistent_fixture){
                // Small, fixed correctness-only sequence using the CPU OpenCL runtime.
                // Exercise reuse with varying sizes and a non-power-of-two final batch.
                constexpr std::array<unsigned,5> counts={512,1024,2048,4096,127};
                for(const auto count:counts){
                    if(clock::now()-begun>std::chrono::seconds(20))throw std::runtime_error("CPU persistent fixture deadline exceeded");
                    persistent_batch(0x01000000u+out.verified_monitored_hashes,count);
                }
            }else{
                auto next_sample=begun;
                const auto deadline=begun+std::chrono::seconds(seconds);
                MonitoredBatchPolicy policy(intensity);
                auto publish=[&]{
                    auto s=monitor->sample();const auto blocked=thermal_block(s.temperature);
                    if(!blocked.empty())throw std::runtime_error(blocked);
                    ++out.monitored_telemetry_samples;
                    out.monitored_highest_sampled_temperature=std::max(out.monitored_highest_sampled_temperature,*s.temperature);
                    if(progress)progress(out.verified_monitored_hashes,std::chrono::duration<double>(clock::now()-begun).count(),s);
                };
                while(gpu_monitor_can_dispatch(clock::now(),deadline,out.verified_monitored_hashes,hash_cap)){
                    if(clock::now()>=next_sample){publish();next_sample=clock::now()+std::chrono::milliseconds(250);}
                    if(clock::now()>=deadline)break;
                    const auto count=policy.next(hash_cap-out.verified_monitored_hashes);
                    const auto latency=persistent_batch(0x01000000u+out.verified_monitored_hashes,count,deadline);
                    if(!latency)break;
                    policy.observe(*latency);
                    if(policy.pause_ms())std::this_thread::sleep_for(std::chrono::milliseconds(policy.pause_ms()));
                }
                thermal_check();publish();
                out.monitored_hash_cap_reached=out.verified_monitored_hashes==hash_cap;
            }
            out.monitored_seconds=std::chrono::duration<double>(clock::now()-begun).count();
            if(out.verified_monitored_hashes==0||out.monitored_batches==0||
               (seconds&&(out.monitored_telemetry_samples<2||
                 (!out.monitored_hash_cap_reached&&out.monitored_seconds<seconds)))||
               !std::isfinite(out.monitored_enqueue_seconds)||out.monitored_enqueue_seconds<0||
               !std::isfinite(out.monitored_blocking_read_seconds)||out.monitored_blocking_read_seconds<0||
               std::abs(out.monitored_enqueue_seconds+out.monitored_blocking_read_seconds-
                 out.monitored_dispatch_read_seconds)>0.000001||
               !std::isfinite(out.monitored_seconds)||out.monitored_seconds<=0||
               !std::isfinite(out.monitored_dispatch_read_seconds)||out.monitored_dispatch_read_seconds<=0||
               !std::isfinite(out.monitored_cpu_verify_seconds)||out.monitored_cpu_verify_seconds<=0||
               out.monitored_dispatch_read_seconds+out.monitored_cpu_verify_seconds>out.monitored_seconds)
                throw std::runtime_error("Invalid completed persistent diagnostic metrics.");
        }
        out.state=GpuSelfcheckResult::State::Passed;
        out.message=pilot?"Bounded GPU pilot scan passed; every target flag matched CPU reference.":mock_job?"Fixed mock job scan passed; every expected candidate matched and was CPU-verified.":target_fixture?"Offline target search passed; every expected candidate matched and was CPU-verified. No pool or rewards.":persistent_fixture?"Fixed CPU OpenCL persistent-buffer fixtures passed.":seconds?"Monitored offline test completed; all digests matched CPU reference. No network or mining rewards.":benchmark?"All self-check and benchmark digests matched CPU reference. No network or mining rewards.":
            "All fixed fixture digests matched CPU reference. No network or mining rewards.";
    }catch(const std::exception& e){out.state=GpuSelfcheckResult::State::Failed;out.message=e.what();}
    return out;
}
}
GpuSelfcheckResult gpu_selfcheck(unsigned index){return run(cl_gpu,index,false);}
GpuSelfcheckResult gpu_benchmark(unsigned index){return run(cl_gpu,index,true);}
GpuSelfcheckResult gpu_target_fixture(unsigned index){return run(cl_gpu,index,false,0,0,{},false,1,gpu_monitor_standard_hashes,true);}
GpuSelfcheckResult gpu_mock_scan(unsigned index,unsigned job){
    if(job<1||job>2){GpuSelfcheckResult r;r.state=GpuSelfcheckResult::State::Failed;r.message="Mock job must be 1 or 2";return r;}
    return run(cl_gpu,index,false,0,0,{},false,1,gpu_monitor_standard_hashes,false,job);
}
GpuSelfcheckResult gpu_pilot_scan(unsigned index,const zeev::Work& work,const zeev::Hash& target,
    std::uint32_t start,unsigned count){
    const PilotScan pilot{work,target,start,count};
    return run(cl_gpu,index,false,0,0,{},false,1,gpu_monitor_standard_hashes,false,0,&pilot);
}
GpuTelemetryReport gpu_telemetry(unsigned index){
    GpuTelemetryReport out;
    if(index<1||index>64){out.message="Device index must be 1..64";return out;}
    try{
        OpenClRuntime rt;
        auto platforms=rt.find<Platforms>("clGetPlatformIDs");auto devices=rt.find<Devices>("clGetDeviceIDs");auto info=rt.find<Info>("clGetDeviceInfo");
        if(!platforms||!devices||!info){out.message="OpenCL runtime unavailable";return out;}
        auto sel=select_device(platforms,devices,cl_gpu,index);
        if(!sel){out.message="Requested local OpenCL device was not found";return out;}
        out.device=device_name(info,sel->device);
        NvidiaMonitor m(identity(info,sel->device));out.matched=m.matched();out.message=m.message();out.sample=m.sample();
    }catch(const std::exception& e){out.message=e.what();}
    return out;
}
GpuSelfcheckResult gpu_monitored_test(unsigned index,unsigned seconds,unsigned intensity,MonitorProgress progress,unsigned verification_workers,unsigned hash_cap){
    if(seconds<1||seconds>gpu_monitor_max_seconds||intensity<1||intensity>3){GpuSelfcheckResult r;r.state=GpuSelfcheckResult::State::Failed;r.message="Duration must be 1..10 seconds and intensity 1..3.";return r;}
    if(!valid_verifier_workers(verification_workers)){GpuSelfcheckResult r;r.state=GpuSelfcheckResult::State::Failed;r.message="CPU verification workers must be 1, 2, 4 or 8.";return r;}
    if(!valid_gpu_monitor_hash_cap(hash_cap)){GpuSelfcheckResult r;r.state=GpuSelfcheckResult::State::Failed;r.message="Hash cap must be 1048576 (standard) or 4194304 (extended).";return r;}
    return run(cl_gpu,index,false,seconds,intensity,std::move(progress),false,verification_workers,hash_cap);
}
GpuSelfcheckResult gpu_monitored_sustained_test(unsigned index,unsigned intensity,MonitorProgress progress,unsigned verification_workers,unsigned seconds){
    const auto cap=gpu_monitor_long_cap(seconds);
    if(!cap){GpuSelfcheckResult r;r.state=GpuSelfcheckResult::State::Failed;r.message="Long duration must be 60 or 300 seconds.";return r;}
    if(intensity<1||intensity>3){GpuSelfcheckResult r;r.state=GpuSelfcheckResult::State::Failed;r.message="Intensity must be 1..3.";return r;}
    if(!valid_verifier_workers(verification_workers)){GpuSelfcheckResult r;r.state=GpuSelfcheckResult::State::Failed;r.message="CPU verification workers must be 1, 2, 4 or 8.";return r;}
    return run(cl_gpu,index,false,seconds,intensity,std::move(progress),false,verification_workers,cap);
}
GpuSelfcheckResult detail::opencl_cpu_fixture(){return run(cl_cpu,1,false);}
GpuSelfcheckResult detail::opencl_cpu_target_fixture(){return run(cl_cpu,1,false,0,0,{},false,1,gpu_monitor_standard_hashes,true);}
GpuSelfcheckResult detail::opencl_cpu_mock_fixture(unsigned job){
    if(job<1||job>2){GpuSelfcheckResult r;r.state=GpuSelfcheckResult::State::Failed;return r;}
    return run(cl_cpu,1,false,0,0,{},false,1,gpu_monitor_standard_hashes,false,job);
}
GpuSelfcheckResult detail::opencl_cpu_pilot_fixture(unsigned job,std::uint32_t start,unsigned count){
    const PilotScan pilot{mock_work(job),mock_target(),start,count};
    return run(cl_cpu,1,false,0,0,{},false,1,gpu_monitor_standard_hashes,false,0,&pilot);
}
GpuSelfcheckResult detail::opencl_cpu_benchmark_fixture(){return run(cl_cpu,1,true);}
GpuSelfcheckResult detail::opencl_cpu_persistent_fixture(unsigned verification_workers){return run(cl_cpu,1,false,0,0,{},true,verification_workers);}
}
