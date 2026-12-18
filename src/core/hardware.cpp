#include "hardware.hpp"
#include "hardware_detail.hpp"
#include <charconv>
#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <sstream>
#include <cstddef>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <mach/host_info.h>
#include <mach/processor_info.h>
#include <dlfcn.h>
#else
#include <dlfcn.h>
#endif

namespace primminer {
std::optional<CpuTicks> parse_linux_cpu_ticks(std::string_view line) {
    std::istringstream in{std::string(line)};
    std::string tag;
    // Linux aggregate CPU counters: user nice system idle iowait irq softirq
    // steal guest guest_nice. Guest time is already included in user/nice.
    std::array<std::uint64_t,8> t{};
    if(!(in>>tag)||tag!="cpu")return std::nullopt;
    for(auto& n:t){
        std::string token;if(!(in>>token))return std::nullopt;
        auto [end,ec]=std::from_chars(token.data(),token.data()+token.size(),n);
        if(ec!=std::errc{}||end!=token.data()+token.size())return std::nullopt;
    }
    std::uint64_t total=0;
    for(auto n:t){if(n>std::numeric_limits<std::uint64_t>::max()-total)return std::nullopt;total+=n;}
    return CpuTicks{total,t[3]+t[4]};
}
std::optional<double> cpu_busy_percent(CpuTicks before,CpuTicks after) {
    if(before.idle>before.total||after.idle>after.total||
       after.total<=before.total||after.idle<before.idle)return std::nullopt;
    auto total=after.total-before.total,idle=after.idle-before.idle;
    if(idle>total)return std::nullopt;
    return 100.0*double(total-idle)/double(total);
}
std::optional<CpuTicks> read_cpu_ticks() {
#if defined(_WIN32)
    FILETIME idle{},kernel{},user{};
    if(!GetSystemTimes(&idle,&kernel,&user))return std::nullopt;
    auto ticks=[](FILETIME t){return (std::uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
    const auto k=ticks(kernel),u=ticks(user),i=ticks(idle);
    if(i>k||u>std::numeric_limits<std::uint64_t>::max()-k)return std::nullopt;
    return CpuTicks{k+u,i};
#elif defined(__APPLE__)
    host_cpu_load_info_data_t stats{};
    mach_msg_type_number_t count=HOST_CPU_LOAD_INFO_COUNT;
    const auto host=mach_host_self();
    const auto code=host_statistics(host,HOST_CPU_LOAD_INFO,reinterpret_cast<host_info_t>(&stats),&count);
    mach_port_deallocate(mach_task_self(),host);
    if(code!=KERN_SUCCESS||count<HOST_CPU_LOAD_INFO_COUNT)return std::nullopt;
    std::uint64_t total=0;
    for(unsigned i=0;i<CPU_STATE_MAX;++i)total+=stats.cpu_ticks[i];
    return CpuTicks{total,stats.cpu_ticks[CPU_STATE_IDLE]};
#elif defined(__linux__)
    std::ifstream file("/proc/stat");std::string line;
    if(!std::getline(file,line))return std::nullopt;
    return parse_linux_cpu_ticks(line);
#else
    return std::nullopt;
#endif
}

namespace {
// OpenCL 1.0 ABI declarations are isolated for deterministic fake-driver tests.
using namespace detail;
class OpenClRuntime {
#if defined(_WIN32)
    HMODULE handle=LoadLibraryExW(L"OpenCL.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
#else
#if defined(__APPLE__)
    void* handle=dlopen("/System/Library/Frameworks/OpenCL.framework/OpenCL",RTLD_NOW|RTLD_LOCAL);
#else
    void* handle=dlopen("libOpenCL.so.1",RTLD_NOW|RTLD_LOCAL);
#endif
#endif
public:
    OpenClRuntime()=default;
    OpenClRuntime(const OpenClRuntime&)=delete;
    ~OpenClRuntime(){if(handle){
#if defined(_WIN32)
        FreeLibrary(handle);
#else
        dlclose(handle);
#endif
    }}
    template<class T> T find(const char* name)const{
        if(!handle)return nullptr;
#if defined(_WIN32)
        return reinterpret_cast<T>(GetProcAddress(handle,name));
#else
        return reinterpret_cast<T>(dlsym(handle,name));
#endif
    }
};
std::string safe_text(std::string s){
    for(auto& c:s)if(static_cast<unsigned char>(c)<32||static_cast<unsigned char>(c)==127)c=' ';
    while(!s.empty()&&s.back()==' ')s.pop_back();
    return s.empty()?"Unavailable":s;
}
std::string query_text(Info info,ClDevice device,ClUInt param){
    std::size_t len=0;
    if(info(device,param,0,nullptr,&len)!=cl_success||len==0||len>1024)return "Unavailable";
    std::string value(len,'\0');std::size_t actual=0;
    if(info(device,param,len,value.data(),&actual)!=cl_success||actual>len||actual==0)return "Unavailable";
    value.resize(actual);
    if(auto nul=value.find('\0');nul!=std::string::npos)value.resize(nul);
    return safe_text(std::move(value));
}
template<class T> std::optional<T> query_number(Info info,ClDevice device,ClUInt param){
    T n{};std::size_t len=0;
    if(info(device,param,sizeof(n),&n,&len)!=cl_success||len!=sizeof(n))return std::nullopt;
    return n;
}
}
GpuInventory discover_opencl_gpus() {
    OpenClRuntime runtime;
    return detail::enumerate(runtime.find<detail::Platforms>("clGetPlatformIDs"),
         runtime.find<detail::Devices>("clGetDeviceIDs"),runtime.find<detail::Info>("clGetDeviceInfo"));
}
GpuInventory detail::enumerate(Platforms platforms,Devices devices,Info info) {
    GpuInventory out;
    if(!platforms||!devices||!info)return out;
    ClUInt n=0;
    auto rc=platforms(0,nullptr,&n);
    if(rc==cl_platform_not_found||(rc==cl_success&&n==0)){out.state=GpuInventory::State::NoGpu;return out;}
    if(rc!=cl_success||n>32){out.state=GpuInventory::State::Incomplete;return out;}
    std::vector<ClPlatform> p(n);
    ClUInt actual=0;
    if(platforms(n,p.data(),&actual)!=cl_success||actual!=n){out.state=GpuInventory::State::Incomplete;return out;}
    bool incomplete=false;
    for(auto platform:p){
        if(!platform){incomplete=true;continue;}
        ClUInt count=0;
        rc=devices(platform,cl_gpu,0,nullptr,&count);
        if(rc==cl_device_not_found||(rc==cl_success&&count==0))continue;
        if(rc!=cl_success||count>64||count>64-out.devices.size()){incomplete=true;continue;}
        std::vector<ClDevice> ids(count);
        ClUInt reported=0;
        if(devices(platform,cl_gpu,count,ids.data(),&reported)!=cl_success||reported!=count){incomplete=true;continue;}
        for(auto device:ids){
            if(!device){incomplete=true;continue;}
            ComputeDevice d;
            d.name=query_text(info,device,cl_device_name);
            d.vendor=query_text(info,device,cl_device_vendor);
            d.driver=query_text(info,device,cl_driver_version);
            d.global_memory_bytes=query_number<ClULong>(info,device,cl_global_mem_size);
            d.compute_units=query_number<ClUInt>(info,device,cl_max_compute_units);
            out.devices.push_back(std::move(d));
        }
    }
    out.state=incomplete?GpuInventory::State::Incomplete:out.devices.empty()?GpuInventory::State::NoGpu:GpuInventory::State::Available;
    return out;
}
std::string format_gpu_inventory(const GpuInventory& inventory){
    std::ostringstream s;
    switch(inventory.state){
    case GpuInventory::State::NoRuntime:s<<"OpenCL runtime unavailable. This does not mean no GPU is installed.\n";break;
    case GpuInventory::State::NoGpu:s<<"No GPU entries reported by OpenCL. Other GPU APIs may still detect hardware.\n";break;
    case GpuInventory::State::Incomplete:s<<"OpenCL query incomplete; some devices may be missing.\n";break;
    case GpuInventory::State::Available:break;
    }
    s<<"OpenCL GPU entries: "<<inventory.devices.size()<<"\n"
     <<"Read-only inventory; entries are not necessarily unique physical devices. GPU mining is not implemented.\n";
    for(std::size_t i=0;i<inventory.devices.size();++i){
        const auto& d=inventory.devices[i];
        s<<"\n"<<(i+1)<<". "<<safe_text(d.name)<<"\n   Vendor: "<<safe_text(d.vendor)
         <<"\n   Driver: "<<safe_text(d.driver)<<"\n   Reported global memory: ";
        if(d.global_memory_bytes)s<<*d.global_memory_bytes/(1024*1024)<<" MiB";else s<<"Unavailable";
        s<<"\n   Compute units: ";
        if(d.compute_units)s<<*d.compute_units;else s<<"Unavailable";
        s<<"\n   GPU hashing: not enabled\n";
    }
    return s.str();
}
}
