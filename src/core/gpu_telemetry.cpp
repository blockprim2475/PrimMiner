#include "gpu_telemetry.hpp"
#include <algorithm>
#include <cstdio>
#include <sstream>
#include <iomanip>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#elif !defined(__APPLE__)
#include <dlfcn.h>
#endif

namespace primminer {
std::string pci_id(const std::array<std::uint32_t,4>& p){
    if(p[1]>255||p[2]>31||p[3]>7)return {};
    char buf[32]{};
    std::snprintf(buf,sizeof buf,"%08x:%02x:%02x.%x",static_cast<unsigned>(p[0]),static_cast<unsigned>(p[1]),static_cast<unsigned>(p[2]),static_cast<unsigned>(p[3]));
    return buf;
}
std::string uuid_id(const std::array<unsigned char,16>& u){
    if(std::all_of(u.begin(),u.end(),[](auto b){return b==0;})||
       std::all_of(u.begin(),u.end(),[](auto b){return b==255;}))return {};
    std::string s="GPU-";constexpr char hex[]="0123456789abcdef";
    for(unsigned i=0;i<u.size();++i){if(i==4||i==6||i==8||i==10)s+='-';s+=hex[u[i]>>4];s+=hex[u[i]&15];}
    return s;
}
std::string thermal_block(std::optional<unsigned> t){
    if(!t||*t==0||*t>125)return "Temperature unavailable or invalid; monitored workload blocked/stopped.";
    if(*t>=gpu_stop_temperature)return "Temperature reached the 75 C diagnostic cutoff; monitored workload blocked/stopped.";
    return {};
}
std::string format_telemetry(const GpuTelemetry& s){
    auto value=[](std::optional<unsigned> v,const char* unit){return v?std::to_string(*v)+unit:std::string("unavailable");};
    std::ostringstream watts;if(s.power_mw)watts<<std::fixed<<std::setprecision(1)<<*s.power_mw/1000.0<<" W";else watts<<"unavailable";
    const auto power=watts.str();
    return "Temperature: "+value(s.temperature," C")+" | GPU utilization: "+value(s.utilization,"%")+
        " | Memory utilization: "+value(s.memory_utilization,"%")+" | Reported fan: "+value(s.fan,"%")+" | Board power: "+power;
}
struct NvidiaMonitor::Impl {
#ifdef _WIN32
    HMODULE lib{};
#elif !defined(__APPLE__)
    void* lib{};
#endif
    using Device=void*;
    using Init=int(*)();using Lookup=int(*)(const char*,Device*);
    using Read=int(*)(Device,unsigned*);using Temp=int(*)(Device,unsigned,unsigned*);
    struct Util{unsigned gpu,memory;};
    using ReadUtil=int(*)(Device,Util*);
    Init shutdown{};bool initialized{};Device device{};
    Temp get_temp{};Read get_fan{},get_power{};ReadUtil get_util{};
    std::string reason="NVIDIA telemetry unavailable on this platform.";
    template<class T>T symbol(const char* n){
#ifdef _WIN32
        return lib?reinterpret_cast<T>(GetProcAddress(lib,n)):nullptr;
#elif !defined(__APPLE__)
        return lib?reinterpret_cast<T>(dlsym(lib,n)):nullptr;
#else
        (void)n;return nullptr;
#endif
    }
    explicit Impl(const GpuIdentity& id){
        if(!id.nvidia){reason="Selected GPU is not an NVIDIA device; native telemetry backend not yet supported.";return;}
#ifndef __APPLE__
#ifdef _WIN32
        lib=LoadLibraryExW(L"nvml.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!lib){
            PWSTR root=nullptr;
            if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFiles,0,nullptr,&root))&&root){
                const std::wstring path=std::wstring(root)+L"\\NVIDIA Corporation\\NVSMI\\nvml.dll";
                lib=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
            }
            if(root)CoTaskMemFree(root);
        }
#else
        lib=dlopen("libnvidia-ml.so.1",RTLD_NOW|RTLD_LOCAL);
#endif
        if(!lib){reason="NVIDIA driver telemetry library (NVML) unavailable.";return;}
        auto init=symbol<Init>("nvmlInit_v2");shutdown=symbol<Init>("nvmlShutdown");
        if(!init||!shutdown||init()!=0){reason="NVML initialization failed.";return;}
        initialized=true;
        // Never infer the physical device from a name, ordinal or memory size.
        auto pci=symbol<Lookup>("nvmlDeviceGetHandleByPciBusId_v2");
        auto uuid=symbol<Lookup>("nvmlDeviceGetHandleByUUID");
        Device a=nullptr,b=nullptr;
        if(id.pci&&pci){const auto key=pci_id(*id.pci);if(!key.empty()&&pci(key.c_str(),&a)!=0)a=nullptr;}
        if(id.uuid&&uuid){const auto key=uuid_id(*id.uuid);if(!key.empty()&&uuid(key.c_str(),&b)!=0)b=nullptr;}
        if(a&&b&&a!=b){reason="OpenCL PCI and UUID telemetry identities disagree; no device bound.";return;}
        device=a?a:b;
        if(!device){reason="No exact OpenCL PCI or UUID identity could be matched to NVML; monitored workload disabled.";return;}
        reason="Exact OpenCL-to-NVML device identity matched.";
        get_temp=symbol<Temp>("nvmlDeviceGetTemperature");
        get_fan=symbol<Read>("nvmlDeviceGetFanSpeed");get_power=symbol<Read>("nvmlDeviceGetPowerUsage");
        get_util=symbol<ReadUtil>("nvmlDeviceGetUtilizationRates");
#endif
    }
    ~Impl(){
        if(initialized&&shutdown)shutdown();
#ifdef _WIN32
        if(lib)FreeLibrary(lib);
#elif !defined(__APPLE__)
        if(lib)dlclose(lib);
#endif
    }
};
NvidiaMonitor::NvidiaMonitor(const GpuIdentity& id):p(std::make_unique<Impl>(id)){}
NvidiaMonitor::~NvidiaMonitor()=default;
std::string NvidiaMonitor::message()const{return p->reason;}
bool NvidiaMonitor::matched()const{return p->device!=nullptr;}
std::optional<unsigned> NvidiaMonitor::temperature()const{
    unsigned v=0;if(p->device&&p->get_temp&&p->get_temp(p->device,0,&v)==0&&v>0&&v<=125)return v;
    return {};
}
GpuTelemetry NvidiaMonitor::sample()const{
    GpuTelemetry s;s.temperature=temperature();if(!matched())return s;
    unsigned v=0;if(p->get_fan&&p->get_fan(p->device,&v)==0&&v<=200)s.fan=v;
    v=0;if(p->get_power&&p->get_power(p->device,&v)==0)s.power_mw=v;
    Impl::Util u{};if(p->get_util&&p->get_util(p->device,&u)==0){if(u.gpu<=100)s.utilization=u.gpu;if(u.memory<=100)s.memory_utilization=u.memory;}
    return s;
}
}
