#pragma once
#include <algorithm>
#include <cmath>

namespace primminer {
inline constexpr unsigned gpu_monitor_batch_max=4096;
inline constexpr unsigned gpu_monitor_batch_min_high=512;

// The presets express dispatch sizing and host pauses, not target utilization.
// High adapts conservatively using host dispatch + blocking read latency.
class MonitoredBatchPolicy {
    unsigned intensity_;
    unsigned preferred_;
public:
    explicit MonitoredBatchPolicy(unsigned intensity):intensity_(intensity),
        preferred_(intensity==1?128u:intensity==2?256u:gpu_monitor_batch_min_high){}
    unsigned pause_ms()const{return intensity_==1?10u:intensity_==2?5u:0u;}
    unsigned next(unsigned remaining)const{return std::min(preferred_,remaining);}
    void observe(double dispatch_read_seconds){
        if(intensity_!=3)return;
        if(!std::isfinite(dispatch_read_seconds)||dispatch_read_seconds<0||dispatch_read_seconds>0.050)
            preferred_=std::max(gpu_monitor_batch_min_high,preferred_/2);
        else if(dispatch_read_seconds<0.020)
            preferred_=std::min(gpu_monitor_batch_max,preferred_*2);
    }
};
}
