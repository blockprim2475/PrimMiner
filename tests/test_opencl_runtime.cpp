#include "gpu_selfcheck.hpp"
#include <iostream>
#include <cmath>
#include <algorithm>
#include <thread>
int main(){
    auto r=primminer::detail::opencl_cpu_fixture();
    std::cout<<"CPU OpenCL fixture device: "<<r.device<<"\n"<<r.message<<"\nVerified fixture digests: "<<r.verified_hashes<<"\n";
    // Explicitly invoked only on an installed CPU OpenCL runtime. A skipped or
    // unavailable runtime does not count as a validation success.
    if(r.state!=primminer::GpuSelfcheckResult::State::Passed||r.verified_hashes!=68)return 1;
    auto t=primminer::detail::opencl_cpu_target_fixture();
    std::cout<<"CPU OpenCL target search fixture: "<<t.message<<"\n"
        <<t.target_attempted<<" nonces, "<<t.target_verified_candidates<<" candidates\n";
    if(t.state!=primminer::GpuSelfcheckResult::State::Passed||t.verified_hashes!=68||
        t.target_preflight_flags!=51||t.target_attempted!=8192||t.target_verified_candidates!=26)return 1;
    for(unsigned job:{1u,2u}){
        auto m=primminer::detail::opencl_cpu_mock_fixture(job);
        std::cout<<"CPU OpenCL mock scan "<<job<<": "<<m.message<<"\n";
        if(m.state!=primminer::GpuSelfcheckResult::State::Passed||m.verified_hashes!=68||
            m.target_preflight_flags!=51||m.target_attempted!=256||
            m.mock_candidates.size()!=(job==1?4u:3u)||
            m.mock_candidates.front().first!=(job==1?12u:39u))return 1;
    }
    auto v=primminer::detail::opencl_cpu_pilot_fixture(2,32,128);
    std::cout<<"Variable-work CPU OpenCL pilot fixture: "<<v.message<<"\n";
    if(v.state!=primminer::GpuSelfcheckResult::State::Passed||v.verified_hashes!=68||
       v.target_preflight_flags!=51||v.target_attempted!=128||v.target_verified_candidates!=2||
       v.mock_candidates.size()!=2||v.mock_candidates[0].first!=39||v.mock_candidates[1].first!=143)return 1;
    auto z=primminer::detail::opencl_cpu_pilot_fixture(2,0,32);
    if(z.state!=primminer::GpuSelfcheckResult::State::Passed||z.target_attempted!=32||
       z.target_verified_candidates!=0||!z.mock_candidates.empty())return 1;
    auto b=primminer::detail::opencl_cpu_benchmark_fixture();
    std::cout<<"Bounded CPU OpenCL benchmark fixture: "<<b.device<<"\n"<<b.message
             <<"\nVerified self-check digests: "<<b.verified_hashes<<"\nVerified benchmark digests: "<<b.verified_benchmark_hashes<<"\n";
    if(!(b.state==primminer::GpuSelfcheckResult::State::Passed&&b.verified_hashes==68&&
      b.verified_benchmark_hashes==primminer::gpu_benchmark_hashes&&std::isfinite(b.dispatch_read_seconds)&&
      b.dispatch_read_seconds>0&&b.benchmark_wall_seconds>=b.dispatch_read_seconds))return 1;
    for(unsigned requested:{1u,2u,4u,8u}){
        auto p=primminer::detail::opencl_cpu_persistent_fixture(requested);
        std::cout<<"Fixed persistent-buffer CPU OpenCL fixture: "<<p.device<<"\n"<<p.message
                 <<"\nRequested/effective verification workers: "<<requested<<"/"<<p.monitored_verification_workers
                 <<"\nVerified self-check digests: "<<p.verified_hashes
                 <<"\nVerified persistent digests: "<<p.verified_monitored_hashes
                 <<"\nCompleted persistent batches: "<<p.monitored_batches
                 <<"\nLargest batch: "<<p.monitored_largest_batch<<"\n";
        if(!(p.state==primminer::GpuSelfcheckResult::State::Passed&&p.verified_hashes==68&&
          p.verified_monitored_hashes==7807&&p.monitored_batches==5&&p.monitored_largest_batch==4096&&
          p.monitored_requested_workers==requested&&
          p.monitored_hash_cap==primminer::gpu_monitor_standard_hashes&&
          p.monitored_verification_workers==std::min(requested,std::max(1u,std::thread::hardware_concurrency()))&&
          p.monitored_dispatch_read_seconds>0&&p.monitored_cpu_verify_seconds>0&&
          p.monitored_enqueue_seconds>=0&&p.monitored_blocking_read_seconds>=0&&
          std::abs(p.monitored_enqueue_seconds+p.monitored_blocking_read_seconds-p.monitored_dispatch_read_seconds)<0.000001&&
          p.monitored_telemetry_samples==0&&
          p.monitored_seconds>=p.monitored_dispatch_read_seconds+p.monitored_cpu_verify_seconds))return 1;
    }
    return 0;
}
