#pragma once
#include <cstdint>
#include <string>
#include <functional>
#include <utility>
#include "gpu_telemetry.hpp"
#include "pow.hpp"
namespace primminer {
struct GpuSelfcheckResult{
    enum class State{Passed,Unavailable,Failed};
    State state{State::Unavailable};
    unsigned verified_hashes{};
    unsigned verified_benchmark_hashes{};
    unsigned verified_monitored_hashes{};
    double monitored_seconds{};
    double persistent_setup_seconds{},monitored_dispatch_read_seconds{},monitored_cpu_verify_seconds{};
    double monitored_enqueue_seconds{},monitored_blocking_read_seconds{};
    unsigned monitored_telemetry_samples{},monitored_highest_sampled_temperature{};
    unsigned monitored_batches{},monitored_largest_batch{},monitored_requested_workers{},monitored_verification_workers{},monitored_hash_cap{},monitored_requested_seconds{};
    bool monitored_hash_cap_reached{};
    double dispatch_read_seconds{},benchmark_wall_seconds{};
    unsigned target_preflight_flags{},target_attempted{},target_verified_candidates{};
    std::vector<std::pair<std::uint32_t,zeev::Hash>> mock_candidates;
    double target_elapsed_seconds{},target_dispatch_read_seconds{};
    std::string device,message;
};
// Explicit developer diagnostic. Fixed synthetic inputs, one selected device,
// 68 digests, compare each against CPU reference. No mining or pool access.
GpuSelfcheckResult gpu_selfcheck(unsigned one_based_index);
// A separate fixed 4096-digest benchmark after the 68-digest self-check.
inline constexpr unsigned gpu_benchmark_hashes=4096;
inline constexpr unsigned gpu_benchmark_batch=512;
GpuSelfcheckResult gpu_benchmark(unsigned one_based_index);
// Fixed, thermally guarded nonce search; no network or arbitrary input.
GpuSelfcheckResult gpu_target_fixture(unsigned one_based_index);
GpuSelfcheckResult gpu_mock_scan(unsigned one_based_index,unsigned job);
// Explicit bounded node-layout scan. No network access and no CPU fallback.
// Full flag verification in this alpha; no claim of sustained hashrate.
inline constexpr unsigned gpu_pilot_batch_max=2048;
GpuSelfcheckResult gpu_pilot_scan(unsigned index,const zeev::Work& work,
    const zeev::Hash& target,std::uint32_t start,unsigned count);
struct GpuTelemetryReport {bool matched{};std::string device,message;GpuTelemetry sample;};
GpuTelemetryReport gpu_telemetry(unsigned index);
using MonitorProgress=std::function<void(unsigned,double,const GpuTelemetry&)>;
GpuSelfcheckResult gpu_monitored_test(unsigned index,unsigned seconds,unsigned intensity,MonitorProgress progress,unsigned verification_workers=1,
    unsigned hash_cap=gpu_monitor_standard_hashes);
// Separate fixed-duration and fixed-cap profile. Every synthetic digest is still verified.
GpuSelfcheckResult gpu_monitored_sustained_test(unsigned index,unsigned intensity,MonitorProgress progress,
    unsigned verification_workers,unsigned seconds=gpu_monitor_sustained_seconds);
namespace detail {
// Only used by the optional CPU OpenCL runtime fixture executable.
// Reports CPU-runtime validation, never physical GPU validation.
GpuSelfcheckResult opencl_cpu_fixture();
GpuSelfcheckResult opencl_cpu_target_fixture();
GpuSelfcheckResult opencl_cpu_mock_fixture(unsigned job);
GpuSelfcheckResult opencl_cpu_pilot_fixture(unsigned job,std::uint32_t start,unsigned count);
GpuSelfcheckResult opencl_cpu_benchmark_fixture();
GpuSelfcheckResult opencl_cpu_persistent_fixture(unsigned verification_workers=1);
}
}
