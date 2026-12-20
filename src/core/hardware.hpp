#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace primminer {
struct CpuTicks { std::uint64_t total{}, idle{}; };
std::optional<CpuTicks> read_cpu_ticks();
std::optional<CpuTicks> parse_linux_cpu_ticks(std::string_view line);
std::optional<double> cpu_busy_percent(CpuTicks before,CpuTicks after);

struct ComputeDevice {
    std::string name, vendor, driver;
    std::optional<std::uint64_t> global_memory_bytes;
    std::optional<unsigned> compute_units;
};
struct GpuInventory {
    enum class State { Available, NoGpu, NoRuntime, Incomplete };
    State state{State::NoRuntime};
    std::vector<ComputeDevice> devices;
};
// Read-only OpenCL device enumeration. No contexts, jobs or kernel execution.
// Driver entries can duplicate physical devices and do not prove mining support.
GpuInventory discover_opencl_gpus();
// Shared CLI/UI inventory protocol notice, not a permission to execute GPU work.
inline constexpr char gpu_inventory_notice[] = "Read-only inventory; entries are not necessarily unique physical devices. Continuous GPU mining is not implemented; bounded CLI diagnostics are separate.";
std::string format_gpu_inventory(const GpuInventory& inventory);
}
