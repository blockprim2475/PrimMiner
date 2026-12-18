#include "gpu_selfcheck.hpp"
#include <iostream>
int main(){
    auto r=primminer::detail::opencl_cpu_fixture();
    std::cout<<"CPU OpenCL fixture device: "<<r.device<<"\n"<<r.message<<"\nVerified fixture digests: "<<r.verified_hashes<<"\n";
    // Explicitly invoked only on an installed CPU OpenCL runtime. A skipped or
    // unavailable runtime does not count as a validation success.
    return r.state==primminer::GpuSelfcheckResult::State::Passed&&r.verified_hashes==68?0:1;
}
