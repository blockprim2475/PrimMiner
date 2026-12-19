#include "cpu_thermal.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <set>
#include <system_error>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wbemidl.h>
#include <oleauto.h>
#include <memory>
#include <chrono>
#endif

namespace primminer {
namespace {
bool digits(std::string_view s){
    return !s.empty()&&s.size()<=6&&std::all_of(s.begin(),s.end(),[](char c){return c>='0'&&c<='9';});
}
bool named_number(std::string_view s,std::string_view prefix){
    return s.starts_with(prefix)&&digits(s.substr(prefix.size()));
}
std::string clean(std::string_view s){
    std::string out;
    for(unsigned char c:s){
        if(out.size()>=100)break;
        out+=c>=32&&c<127?static_cast<char>(c):'?';
    }
    return out;
}
bool sane(double value){return std::isfinite(value)&&value>0&&value<=150;}
std::string line(const std::filesystem::path& path){
    std::ifstream in(path);std::string s;
    if(!std::getline(in,s)||s.size()>128)return {};
    return s;
}
std::optional<double> milli(std::string_view s){
    int n{};auto [p,e]=std::from_chars(s.data(),s.data()+s.size(),n);
    if(e!=std::errc{}||p!=s.data()+s.size())return {};
    const double v=n/1000.0;return sane(v)?std::optional<double>(v):std::nullopt;
}
}
std::optional<double> CpuThermalSnapshot::highest_physical() const {
    std::optional<double> max;
    for(const auto& r:readings)
        if(r.kind==CpuThermalKind::Physical&&sane(r.value)&&(!max||r.value>*max))max=r.value;
    return max;
}

std::optional<CpuThermalReading> detail::provider_cpu_temperature(
    std::string_view parent,std::string_view id,std::string_view name,
    std::string_view type,double value){
    // WMI has no freshness guarantee; this is advisory telemetry only.
    // Match CPU parent and temperature ID, never unrelated motherboard/DC/GPU data.
    if(type!="Temperature"||!sane(value)||id.size()>100||name.empty()||name.size()>100)return {};
    const bool intel=parent.starts_with("/intelcpu/")&&digits(parent.substr(10));
    const bool amd=parent.starts_with("/amdcpu/")&&digits(parent.substr(8));
    if(!intel&&!amd)return {};
    const std::string prefix=std::string(parent)+"/temperature/";
    if(!id.starts_with(prefix)||!digits(id.substr(prefix.size())))return {};
    // Only positively named temperature types are graphed as physical readings.
    if(intel){
        // Reject computed aggregates and "Distance to TjMax" (not temperature).
        if(name!="CPU Package"&&!named_number(name,"CPU Core #")&&!named_number(name,"Core #"))return {};
    }else{
        if(name=="CPU (Tctl)"||name=="Tctl"||name=="CPU (Tctl/Tdie)"||
           name=="Core (Tctl)"||name=="Core (Tctl/Tdie)")
            return CpuThermalReading{std::string(id),clean(name),value,CpuThermalKind::Control};
        const bool ccd=name.ends_with(" (Tdie)")&&
            (named_number(name.substr(0,name.size()-7),"CCD")||
             named_number(name.substr(0,name.size()-7),"CPU CCD #"));
        if(name!="CPU (Tdie)"&&name!="Tdie"&&name!="Core (Tdie)"&&!ccd)return {};
    }
    return CpuThermalReading{std::string(id),clean(name),value,CpuThermalKind::Physical};
}
CpuThermalSnapshot detail::read_linux_cpu_thermal(const std::filesystem::path& root){
    CpuThermalSnapshot out;out.source="Linux hwmon (coretemp/k10temp)";
    std::error_code ec;
    std::filesystem::directory_iterator end,dirs(root,std::filesystem::directory_options::skip_permission_denied,ec);
    unsigned visited=0;
    for(;!ec&&dirs!=end&&visited++<256;dirs.increment(ec)){
        const auto path=dirs->path();const auto dev=path.filename().string();
        if(!named_number(dev,"hwmon"))continue;
        const auto driver=line(path/"name");if(driver!="coretemp"&&driver!="k10temp")continue;
        std::error_code subec;unsigned files=0;
        std::filesystem::directory_iterator sensors(path,std::filesystem::directory_options::skip_permission_denied,subec);
        for(;!subec&&sensors!=end&&files++<1024;sensors.increment(subec)){
            const auto file=sensors->path().filename().string();
            if(!file.starts_with("temp")||!file.ends_with("_input")||file.size()<11||
               !digits(std::string_view(file).substr(4,file.size()-10)))continue;
            const auto stem=file.substr(0,file.size()-6);
            const auto label=line(path/(stem+"_label"));
            const auto val=milli(line(sensors->path()));if(!val)continue;
            CpuThermalKind kind=CpuThermalKind::Physical;
            if(driver=="coretemp"){
                if(!named_number(label,"Core ")&&!named_number(label,"Package id "))continue;
            }else{
                if(label=="Tctl"||(label.empty()&&stem=="temp1"))kind=CpuThermalKind::Control;
                else if(label!="Tdie"&&!named_number(label,"Tccd"))continue;
            }
            if(out.readings.size()>=128)return out;
            out.readings.push_back({dev+"/"+stem,driver+" "+(label.empty()?"Tctl (unlabeled)":clean(label)),*val,kind});
        }
    }
    std::sort(out.readings.begin(),out.readings.end(),[](const auto& a,const auto& b){return a.identity<b.identity;});
    return out;
}

#if defined(_WIN32)
namespace {
template<typename T>struct ComRelease {void operator()(T* p) const {if(p)p->Release();}};
template<typename T>using Com=std::unique_ptr<T,ComRelease<T>>;
struct Bstr {
    BSTR value;
    explicit Bstr(const wchar_t* s):value(SysAllocString(s)){}
    ~Bstr(){SysFreeString(value);}
};
struct Var {
    VARIANT v;
    Var(){VariantInit(&v);}
    ~Var(){VariantClear(&v);}
};
std::string property(IWbemClassObject* obj,const wchar_t* key){
    Var v;
    if(FAILED(obj->Get(key,0,&v.v,nullptr,nullptr))||V_VT(&v.v)!=VT_BSTR||!V_BSTR(&v.v))return {};
    const unsigned n=SysStringLen(V_BSTR(&v.v));
    if(n>100)return {};
    std::string s;for(unsigned i=0;i<n;++i){const wchar_t c=V_BSTR(&v.v)[i];if(c<32||c>126)return {};s+=static_cast<char>(c);}
    return s;
}
std::optional<double> value(IWbemClassObject* obj){
    Var v;if(FAILED(obj->Get(L"Value",0,&v.v,nullptr,nullptr)))return {};
    if(V_VT(&v.v)==VT_R4)return V_R4(&v.v);
    if(V_VT(&v.v)==VT_R8)return V_R8(&v.v);
    return {};
}
CpuThermalSnapshot wmi_cpu(){
    CpuThermalSnapshot out;out.source="Local LibreHardwareMonitor WMI (optional provider; advisory)";
    const HRESULT init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(init))return out;
    struct ComScope{~ComScope(){CoUninitialize();}} scope;
    const auto security=CoInitializeSecurity(nullptr,-1,nullptr,nullptr,RPC_C_AUTHN_LEVEL_DEFAULT,RPC_C_IMP_LEVEL_IMPERSONATE,nullptr,EOAC_NONE,nullptr);
    if(FAILED(security)&&security!=RPC_E_TOO_LATE)return out;
    IWbemLocator* loc=nullptr;
    if(FAILED(CoCreateInstance(CLSID_WbemLocator,nullptr,CLSCTX_INPROC_SERVER,IID_IWbemLocator,reinterpret_cast<void**>(&loc)))||!loc)return out;
    Com<IWbemLocator> locator(loc);IWbemServices* svc=nullptr;Bstr ns(L"ROOT\\LibreHardwareMonitor");
    if(!ns.value||FAILED(locator->ConnectServer(ns.value,nullptr,nullptr,nullptr,WBEM_FLAG_CONNECT_USE_MAX_WAIT,nullptr,nullptr,&svc))||!svc)return out;
    Com<IWbemServices> services(svc);
    if(FAILED(CoSetProxyBlanket(svc,RPC_C_AUTHN_WINNT,RPC_C_AUTHZ_NONE,nullptr,RPC_C_AUTHN_LEVEL_CALL,RPC_C_IMP_LEVEL_IMPERSONATE,nullptr,EOAC_NONE)))return out;
    Bstr language(L"WQL"),query(L"SELECT Parent, Identifier, Name, SensorType, Value FROM Sensor WHERE SensorType = 'Temperature'");
    IEnumWbemClassObject* objects=nullptr;
    if(!language.value||!query.value||FAILED(svc->ExecQuery(language.value,query.value,WBEM_FLAG_FORWARD_ONLY|WBEM_FLAG_RETURN_IMMEDIATELY,nullptr,&objects))||!objects)return out;
    Com<IEnumWbemClassObject> enumeration(objects);std::set<std::string> seen;
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    for(unsigned i=0;i<512&&std::chrono::steady_clock::now()<until;++i){
        IWbemClassObject* object=nullptr;ULONG count=0;
        const auto hr=objects->Next(200,1,&object,&count);
        Com<IWbemClassObject> row(object);
        if(hr==WBEM_S_FALSE&&count==0)return out;
        if(FAILED(hr)||count!=1||!row)break;
        const auto v=value(row.get());if(!v)continue;
        auto r=detail::provider_cpu_temperature(property(row.get(),L"Parent"),property(row.get(),L"Identifier"),
            property(row.get(),L"Name"),property(row.get(),L"SensorType"),*v);
        if(r&&seen.insert(r->identity).second)out.readings.push_back(std::move(*r));
        if(out.readings.size()>=128)break;
    }
    // Partial/timeout results are not accepted as a current snapshot.
    out.readings.clear();return out;
}
}
#endif
#if defined(__APPLE__)
std::string macos_thermal_state();
#endif
CpuThermalSnapshot read_cpu_thermal(){
#if defined(_WIN32)
    return wmi_cpu();
#elif defined(__linux__)
    return detail::read_linux_cpu_thermal("/sys/class/hwmon");
#elif defined(__APPLE__)
    CpuThermalSnapshot out;out.source="macOS Foundation system thermal state";
    out.system_state=macos_thermal_state();return out;
#else
    CpuThermalSnapshot out;out.source="No supported CPU sensor provider";return out;
#endif
}
std::string format_cpu_thermal(const CpuThermalSnapshot& s){
    std::ostringstream out;out<<std::fixed<<std::setprecision(1);
    out<<"CPU temperature: ";
    if(auto max=s.highest_physical())out<<*max<<" C (highest reported physical sensor)\n";
    else out<<"Unavailable\n";
    out<<"CPU thermal source: "<<clean(s.source)<<"\n";
    out<<"System thermal state: "<<(s.system_state.empty()?"Unavailable":clean(s.system_state))<<"\n";
    out<<"CPU thermal sensor entries: "<<s.readings.size()<<"\n";
    for(const auto& r:s.readings)if(sane(r.value))
        out<<clean(r.identity)<<" | "<<clean(r.label)<<" | "<<r.value<<(r.kind==CpuThermalKind::Control?" control degrees":" C")<<"\n";
    out<<"Advisory read-only telemetry; no freshness or thermal safety guarantee.\n";
    return out.str();
}
}
