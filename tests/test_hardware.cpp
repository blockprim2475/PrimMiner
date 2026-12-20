#include "hardware.hpp"
#include "hardware_detail.hpp"
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
using namespace primminer;
using namespace primminer::detail;
namespace {
int scenario=0;
int platform_a,platform_b,gpu_a,gpu_b,gpu_c;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
ClInt PM_CL_CALL fake_platforms(ClUInt n,ClPlatform* p,ClUInt* found){
    if(scenario==1)return cl_platform_not_found;
    if(scenario==2){*found=10000;return cl_success;}
    *found=2;if(p){if(n<2)return -30;p[0]=&platform_a;p[1]=&platform_b;}return cl_success;
}
ClInt PM_CL_CALL fake_devices(ClPlatform p,ClULong type,ClUInt n,ClDevice* d,ClUInt* found){
    if(type!=cl_gpu)return -30;
    if(scenario==3&&p==&platform_b)return -30;
    if(scenario==4)return cl_device_not_found;
    if(p==&platform_a){*found=2;if(d){if(n<2)return -30;d[0]=&gpu_a;d[1]=&gpu_b;}}
    else if(p==&platform_b){*found=1;if(d){if(n<1)return -30;d[0]=&gpu_c;}}
    else return -30;
    return cl_success;
}
ClInt PM_CL_CALL fake_info(ClDevice d,ClUInt param,std::size_t size,void* value,std::size_t* found){
    const char* str=nullptr;ClULong memory=8192ULL*1024*1024;ClUInt units=24;
    const void* data=nullptr;std::size_t len=0;
    if(param==cl_device_name)str=d==&gpu_a?"Test GPU A":d==&gpu_b?"Test GPU B":"Test GPU C";
    else if(param==cl_device_vendor)str="Test Vendor";
    else if(param==cl_driver_version)str="Test Driver";
    else if(param==cl_global_mem_size){if(d==&gpu_b)return -30;data=&memory;len=sizeof memory;}
    else if(param==cl_max_compute_units){data=&units;len=sizeof units;}
    else return -30;
    if(str){data=str;len=std::strlen(str)+1;}
    if(found)*found=len;
    if(value){if(size<len)return -30;std::memcpy(value,data,len);}
    return cl_success;
}
}
int main(){
 try{
    auto t=parse_linux_cpu_ticks("cpu 100 20 30 200 10 5 4 1 10 3");
    require(t&&t->total==370&&t->idle==210,"guest excluded, iowait idle");
    require(!parse_linux_cpu_ticks("cpu0 1 2 3 4 5 6 7 8"),"aggregate only");
    require(!parse_linux_cpu_ticks("cpu 1 2 3 -4 5 6 7 8"),"reject invalid counter");
    require(!parse_linux_cpu_ticks("cpu 1 2 3"),"reject incomplete counters");
    require(!parse_linux_cpu_ticks("cpu 18446744073709551615 1 0 0 0 0 0 0"),"reject overflow");
    auto load=cpu_busy_percent({100,40},{200,65});
    require(load&&std::abs(*load-75.0)<1e-9,"delta CPU busy percentage");
    require(cpu_busy_percent({100,40},{200,140})==0.0,"idle");
    require(cpu_busy_percent({100,40},{200,40})==100.0,"busy");
    require(!cpu_busy_percent({200,40},{100,30}),"reset");
    require(!cpu_busy_percent({100,40},{110,70}),"reject inconsistent counters");
    require(!cpu_busy_percent({100,40},{100,40}),"no elapsed ticks");
    require(enumerate(nullptr,nullptr,nullptr).state==GpuInventory::State::NoRuntime,"missing runtime");
    auto inventory=enumerate(fake_platforms,fake_devices,fake_info);
    require(inventory.state==GpuInventory::State::Available&&inventory.devices.size()==3,"multiple platforms and GPU entries");
    require(inventory.devices[0].name=="Test GPU A"&&inventory.devices[0].global_memory_bytes==8192ULL*1024*1024&&inventory.devices[0].compute_units==24,"queried metadata");
    require(!inventory.devices[1].global_memory_bytes,"unavailable memory is not fabricated");
    auto report=format_gpu_inventory(inventory);
    require(report.find(gpu_inventory_notice)!=std::string::npos,"shared CLI/UI inventory notice");
    for(auto state:{GpuInventory::State::NoGpu,GpuInventory::State::NoRuntime,GpuInventory::State::Incomplete}){
        GpuInventory empty;empty.state=state;
        require(format_gpu_inventory(empty).find(gpu_inventory_notice)!=std::string::npos,"inventory notice retained for unavailable/partial GPU queries");
    }
    require(report.find("Test GPU B")!=std::string::npos&&report.find("GPU hashing: not enabled")!=std::string::npos,"message truthfulness");
    scenario=1;require(enumerate(fake_platforms,fake_devices,fake_info).state==GpuInventory::State::NoGpu,"no platform");
    scenario=2;require(enumerate(fake_platforms,fake_devices,fake_info).state==GpuInventory::State::Incomplete,"bounded platform count");
    scenario=3;auto partial=enumerate(fake_platforms,fake_devices,fake_info);
    require(partial.state==GpuInventory::State::Incomplete&&partial.devices.size()==2,"partial results");
    scenario=4;require(enumerate(fake_platforms,fake_devices,fake_info).state==GpuInventory::State::NoGpu,"no GPU");
    std::cout<<"CPU counter and local GPU inventory fixture checks passed\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
