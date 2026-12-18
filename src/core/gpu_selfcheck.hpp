#pragma once
#include <cstdint>
#include <string>
namespace primminer {
struct GpuSelfcheckResult{
    enum class State{Passed,Unavailable,Failed};
    State state{State::Unavailable};
    unsigned verified_hashes{};
    std::string device,message;
};
// Explicit developer diagnostic. Fixed synthetic inputs, one selected device,
// 68 digests, compare each against CPU reference. No mining or pool access.
GpuSelfcheckResult gpu_selfcheck(unsigned one_based_index);
namespace detail {
// Only used by the optional CPU OpenCL runtime fixture executable.
// Reports CPU-runtime validation, never physical GPU validation.
GpuSelfcheckResult opencl_cpu_fixture();
}
}
