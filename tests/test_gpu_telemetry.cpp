#include "gpu_telemetry.hpp"
#include "gpu_selfcheck.hpp"
#include "gpu_batch_policy.hpp"
#include <limits>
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
    require(valid_gpu_monitor_hash_cap(1048576)&&valid_gpu_monitor_hash_cap(4194304));
    for(unsigned invalid:{0u,1048575u,1048577u,4194303u,4194305u,~0u}){
        require(!valid_gpu_monitor_hash_cap(invalid));
        require(gpu_monitored_test(1,5,3,{},8,invalid).state==GpuSelfcheckResult::State::Failed);
    }
    require(gpu_monitor_sustained_seconds==60&&gpu_monitor_sustained_hashes==134217728);
    using namespace std::chrono;
    const auto epoch=steady_clock::time_point{};
    const auto deadline=epoch+seconds(gpu_monitor_sustained_seconds);
    require(gpu_monitor_can_dispatch(epoch,deadline,0,gpu_monitor_sustained_hashes));
    require(gpu_monitor_can_dispatch(deadline-milliseconds(1),deadline,gpu_monitor_sustained_hashes-1,gpu_monitor_sustained_hashes));
    require(!gpu_monitor_can_dispatch(deadline,deadline,0,gpu_monitor_sustained_hashes));
    require(!gpu_monitor_can_dispatch(deadline+milliseconds(1),deadline,0,gpu_monitor_sustained_hashes));
    require(!gpu_monitor_can_dispatch(epoch,deadline,gpu_monitor_sustained_hashes,gpu_monitor_sustained_hashes));
    require(valid_gpu_monitor_budget(1,gpu_monitor_standard_hashes));
    require(valid_gpu_monitor_budget(10,gpu_monitor_extended_hashes));
    require(valid_gpu_monitor_budget(60,gpu_monitor_sustained_hashes));
    require(gpu_monitor_endurance_seconds==300&&gpu_monitor_endurance_hashes==671088640);
    require(valid_gpu_monitor_budget(300,gpu_monitor_endurance_hashes));
    require(!valid_gpu_monitor_budget(300,gpu_monitor_sustained_hashes));
    require(!valid_gpu_monitor_budget(60,gpu_monitor_endurance_hashes));
    require(!valid_gpu_monitor_budget(299,gpu_monitor_endurance_hashes));
    require(!valid_gpu_monitor_budget(301,gpu_monitor_endurance_hashes));
    require(!valid_gpu_monitor_budget(1800,gpu_monitor_endurance_hashes));
    require(!valid_gpu_monitor_hash_cap(gpu_monitor_endurance_hashes));
    require(gpu_monitored_sustained_test(1,3,{},8,1800).state==GpuSelfcheckResult::State::Failed);
    require(gpu_monitored_sustained_test(0,3,{},8,300).state==GpuSelfcheckResult::State::Failed);
    const auto long_deadline=epoch+seconds(300);
    require(gpu_monitor_can_dispatch(long_deadline-milliseconds(1),long_deadline,gpu_monitor_endurance_hashes-1,gpu_monitor_endurance_hashes));
    require(!gpu_monitor_can_dispatch(long_deadline,long_deadline,0,gpu_monitor_endurance_hashes));
    require(!gpu_monitor_can_dispatch(epoch,long_deadline,gpu_monitor_endurance_hashes,gpu_monitor_endurance_hashes));
    for(unsigned seconds:{0u,1u,10u,11u,59u,61u,300u,1800u})
        require(!valid_gpu_monitor_budget(seconds,gpu_monitor_sustained_hashes));
    for(unsigned cap:{0u,gpu_monitor_standard_hashes,gpu_monitor_extended_hashes,
                      gpu_monitor_sustained_hashes-1,gpu_monitor_sustained_hashes+1,~0u})
        require(!valid_gpu_monitor_budget(60,cap));
    require(gpu_monitored_test(1,60,3,{},8,gpu_monitor_sustained_hashes).state==GpuSelfcheckResult::State::Failed);
    require(gpu_monitored_test(1,10,3,{},8,gpu_monitor_sustained_hashes).state==GpuSelfcheckResult::State::Failed);
    require(gpu_monitored_sustained_test(0,3,{},8).state==GpuSelfcheckResult::State::Failed);
    require(gpu_monitored_sustained_test(65,3,{},8).state==GpuSelfcheckResult::State::Failed);
    require(gpu_monitored_sustained_test(1,0,{},8).state==GpuSelfcheckResult::State::Failed);
    require(gpu_monitored_sustained_test(1,4,{},8).state==GpuSelfcheckResult::State::Failed);
    require(gpu_monitored_sustained_test(1,3,{},16).state==GpuSelfcheckResult::State::Failed);
    MonitoredBatchPolicy low(1),medium(2),high(3);
    require(low.next(10000)==128&&low.pause_ms()==10);
    require(medium.next(10000)==256&&medium.pause_ms()==5);
    low.observe(0.001);medium.observe(0.100);
    require(low.next(10000)==128&&medium.next(10000)==256);
    require(high.next(10000)==512&&high.pause_ms()==0);
    high.observe(0.001);require(high.next(10000)==1024);
    high.observe(0.019);require(high.next(10000)==2048);
    high.observe(0.020);require(high.next(10000)==2048);
    high.observe(0.010);require(high.next(10000)==4096);
    high.observe(0.001);require(high.next(10000)==4096);
    require(high.next(127)==127&&high.next(0)==0);
    // Simulate the complete budgets without GPU access; no nonce or count overflow.
    for(unsigned cap:{gpu_monitor_standard_hashes,gpu_monitor_extended_hashes,gpu_monitor_sustained_hashes,gpu_monitor_endurance_hashes}){
        MonitoredBatchPolicy p(3);unsigned total=0,batches=0;
        while(total<cap){const auto next=p.next(cap-total);
            require(next>0&&next<=gpu_monitor_batch_max&&next<=cap-total);
            require(std::uint64_t(0x01000000u)+total+next<=(std::uint64_t{1}<<32));
            total+=next;++batches;p.observe(0.001);}
        require(total==cap&&batches>0&&p.next(cap-total)==0);
    }
    high.observe(0.051);require(high.next(10000)==2048);
    high.observe(std::numeric_limits<double>::quiet_NaN());require(high.next(10000)==1024);
    high.observe(0.1);require(high.next(10000)==512);
    high.observe(0.1);require(high.next(10000)==512);
    std::cout<<"Adaptive dispatch policy fixtures passed (limits, partial batch, latency up/downshift).\n";
    std::cout<<"Telemetry identity, failure and thermal cutoff fixtures passed (no physical GPU calls).\n";
}
