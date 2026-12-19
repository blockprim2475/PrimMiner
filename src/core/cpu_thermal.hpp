#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace primminer {
enum class CpuThermalKind { Physical, Control };
struct CpuThermalReading {
    std::string identity, label;
    double value{};
    CpuThermalKind kind{CpuThermalKind::Physical};
};
struct CpuThermalSnapshot {
    std::string source, system_state;
    std::vector<CpuThermalReading> readings;
    std::optional<double> highest_physical() const;
};
CpuThermalSnapshot read_cpu_thermal();
std::string format_cpu_thermal(const CpuThermalSnapshot& snapshot);
namespace detail {
std::optional<CpuThermalReading> provider_cpu_temperature(
    std::string_view parent,std::string_view identifier,std::string_view name,
    std::string_view sensor_type,double value);
CpuThermalSnapshot read_linux_cpu_thermal(const std::filesystem::path& hwmon_root);
}
}
