#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <memory>

namespace primminer {
struct GpuIdentity {
    bool nvidia{};
    std::optional<std::array<std::uint32_t,4>> pci;
    std::optional<std::array<unsigned char,16>> uuid;
};
struct GpuTelemetry {
    std::optional<unsigned> temperature, utilization, memory_utilization, fan, power_mw;
};
inline constexpr unsigned gpu_stop_temperature=75;
inline constexpr unsigned gpu_monitor_standard_hashes=1048576;
inline constexpr unsigned gpu_monitor_extended_hashes=4194304;
inline constexpr bool valid_gpu_monitor_hash_cap(unsigned cap){
    return cap==gpu_monitor_standard_hashes||cap==gpu_monitor_extended_hashes;
}
inline constexpr unsigned gpu_monitor_max_seconds=10;
std::string pci_id(const std::array<std::uint32_t,4>& p);
std::string uuid_id(const std::array<unsigned char,16>& u);
std::string thermal_block(std::optional<unsigned> temperature);
std::string format_telemetry(const GpuTelemetry& sample);
class NvidiaMonitor {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    explicit NvidiaMonitor(const GpuIdentity& identity);
    ~NvidiaMonitor();
    NvidiaMonitor(const NvidiaMonitor&)=delete;
    std::string message() const;
    bool matched() const;
    std::optional<unsigned> temperature() const;
    GpuTelemetry sample() const;
};
}
