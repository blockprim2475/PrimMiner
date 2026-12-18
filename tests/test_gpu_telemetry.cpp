#include "gpu_telemetry.hpp"
#include "gpu_selfcheck.hpp"
#include <iostream>
#include <stdexcept>
using namespace primminer;
void require(bool b){if(!b)throw std::runtime_error("GPU telemetry guard fixture failure");}
int main(){
    require(!thermal_block(std::nullopt).empty());
    require(!thermal_block(126).empty());require(!thermal_block(75).empty());require(!thermal_block(100).empty());
    require(thermal_block(74).empty());require(thermal_block(22).empty());require(!thermal_block(0).empty());
    require(pci_id({0,2,31,7})=="00000000:02:1f.7");
    require(pci_id({0,256,0,0}).empty());require(pci_id({0,1,32,0}).empty());require(pci_id({0,1,1,8}).empty());
    require(uuid_id({0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15})=="GPU-00010203-0405-0607-0809-0a0b0c0d0e0f");
    require(uuid_id({}).empty());
    GpuIdentity unsupported;NvidiaMonitor m(unsupported);require(!m.matched());require(!m.temperature());require(!m.sample().fan);
    require(format_telemetry({}).find("Temperature: unavailable")!=std::string::npos);
    require(gpu_monitored_test(1,0,1,{}).state==GpuSelfcheckResult::State::Failed);
    require(gpu_monitored_test(1,11,1,{}).state==GpuSelfcheckResult::State::Failed);
    require(gpu_monitored_test(1,5,4,{}).state==GpuSelfcheckResult::State::Failed);
    require(gpu_monitored_test(0,5,1,{}).state==GpuSelfcheckResult::State::Failed);
    std::cout<<"Telemetry identity, failure and thermal cutoff fixtures passed (no physical GPU calls).\n";
}
