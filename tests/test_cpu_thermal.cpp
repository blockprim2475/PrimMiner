#include "cpu_thermal.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace primminer;
void require(bool value){if(!value)throw std::runtime_error("CPU thermal fixture failed");}
void file(const std::filesystem::path& p,const std::string& s){
    std::filesystem::create_directories(p.parent_path());std::ofstream(p)<<s<<"\n";
}
int main(){
    using primminer::detail::provider_cpu_temperature;
    auto package=provider_cpu_temperature("/intelcpu/0","/intelcpu/0/temperature/0","CPU Package","Temperature",55.5);
    require(package&&package->kind==CpuThermalKind::Physical&&package->value==55.5);
    require(!provider_cpu_temperature("/nvidiagpu/0","/nvidiagpu/0/temperature/0","CPU Package","Temperature",55.5));
    require(!provider_cpu_temperature("/intelcpu/0","/intelcpu/1/temperature/0","CPU Package","Temperature",55));
    require(!provider_cpu_temperature("/intelcpu/0","/intelcpu/0/temperature/0","CPU Package","Load",55));
    require(!provider_cpu_temperature("/intelcpu/0","/intelcpu/0/temperature/0","CPU Package","Temperature",0));
    require(!provider_cpu_temperature("/intelcpu/0","/intelcpu/0/temperature/0","CPU Package","Temperature",std::numeric_limits<double>::quiet_NaN()));
    require(!provider_cpu_temperature("/intelcpu/0","/intelcpu/0/temperature/0","Core Average","Temperature",55));
    require(!provider_cpu_temperature("/intelcpu/0","/intelcpu/0/temperature/1","CPU Core #1 Distance to TjMax","Temperature",51));
    require(provider_cpu_temperature("/intelcpu/0","/intelcpu/0/temperature/1","CPU Core #1","Temperature",51).has_value());
    require(provider_cpu_temperature("/amdcpu/0","/amdcpu/0/temperature/1","Core (Tdie)","Temperature",44).has_value());
    require(provider_cpu_temperature("/amdcpu/0","/amdcpu/0/temperature/2","CCD1 (Tdie)","Temperature",44).has_value());
    require(!provider_cpu_temperature("/amdcpu/0","/amdcpu/0/temperature/2","CCDs Average (Tdie)","Temperature",44));
    require(!provider_cpu_temperature("/amdcpu/0","/amdcpu/0/temperature/2","CCD1 (Tctl)","Temperature",44));
    auto ctl=provider_cpu_temperature("/amdcpu/1","/amdcpu/1/temperature/0","CPU (Tctl/Tdie)","Temperature",75);
    require(ctl&&ctl->kind==CpuThermalKind::Control);
    CpuThermalSnapshot s;s.readings={*package,*ctl};require(s.highest_physical()==55.5);
    s.readings={*ctl};require(!s.highest_physical()&&format_cpu_thermal(s).find("CPU temperature: Unavailable")!=std::string::npos);
    // Synthetic sysfs directory: real source parser, no hardware access.
    const auto root=std::filesystem::temp_directory_path()/("primminer-thermal-fixture-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}} cleanup{root};
    file(root/"hwmon0/name","coretemp");
    file(root/"hwmon0/temp1_label","Package id 0");file(root/"hwmon0/temp1_input","61000");
    file(root/"hwmon0/temp3_label","Core 1");file(root/"hwmon0/temp3_input","62500");
    file(root/"hwmon0/temp4_label","Core 2");file(root/"hwmon0/temp4_input","0");
    file(root/"hwmon0/temp5_label","Motherboard");file(root/"hwmon0/temp5_input","99000");
    file(root/"hwmon1/name","k10temp");
    file(root/"hwmon1/temp1_label","Tctl");file(root/"hwmon1/temp1_input","99000");
    file(root/"hwmon1/temp2_label","Tdie");file(root/"hwmon1/temp2_input","57500");
    file(root/"hwmon1/temp3_label","Tccd1");file(root/"hwmon1/temp3_input","58000");
    file(root/"hwmon2/name","amdgpu");file(root/"hwmon2/temp1_label","Tdie");file(root/"hwmon2/temp1_input","112000");
    file(root/"hwmon3/name","coretemp");file(root/"hwmon3/temp1_label","Package id 2");file(root/"hwmon3/temp1_input","77777junk");
    auto result=detail::read_linux_cpu_thermal(root);
    require(result.readings.size()==5&&result.highest_physical()==62.5);
    require(format_cpu_thermal(result).find("99.0 control degrees")!=std::string::npos);
    require(!detail::read_linux_cpu_thermal(root/"absent").highest_physical());
    std::cout<<"CPU thermal source identity, nonphysical control values, malformed readings and unavailable fixtures passed.\n";
}
