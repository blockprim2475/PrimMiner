#include "gpu_selfcheck.hpp"
#include <iostream>
#include <cmath>
int main(){
    auto r=primminer::detail::opencl_cpu_fixture();
    std::cout<<"CPU OpenCL fixture device: "<<r.device<<"\n"<<r.message<<"\nVerified fixture digests: "<<r.verified_hashes<<"\n";
    // Explicitly invoked only on an installed CPU OpenCL runtime. A skipped or
    // unavailable runtime does not count as a validation success.
    if(r.state!=primminer::GpuSelfcheckResult::State::Passed||r.verified_hashes!=68)return 1;
    auto b=primminer::detail::opencl_cpu_benchmark_fixture();
    std::cout<<"Bounded CPU OpenCL benchmark fixture: "<<b.device<<"\n"<<b.message
             <<"\nVerified self-check digests: "<<b.verified_hashes<<"\nVerified benchmark digests: "<<b.verified_benchmark_hashes<<"\n";
    return b.state==primminer::GpuSelfcheckResult::State::Passed&&b.verified_hashes==68&&
      b.verified_benchmark_hashes==primminer::gpu_benchmark_hashes&&std::isfinite(b.dispatch_read_seconds)&&
      b.dispatch_read_seconds>0&&b.benchmark_wall_seconds>=b.dispatch_read_seconds?0:1;
}
