#pragma once
#include "hardware.hpp"
#include <cstddef>

// Internal ABI and dependency-injection seam for deterministic enumeration tests.
#if defined(_WIN32)
#define PM_CL_CALL __stdcall
#else
#define PM_CL_CALL
#endif
namespace primminer::detail {
using ClInt=std::int32_t;
using ClUInt=std::uint32_t;
using ClULong=std::uint64_t;
using ClPlatform=void*;
using ClDevice=void*;
inline constexpr ClInt cl_success=0,cl_device_not_found=-1,cl_platform_not_found=-1001;
inline constexpr ClULong cl_gpu=1ULL<<2;
inline constexpr ClUInt cl_device_name=0x102b,cl_device_vendor=0x102c,cl_driver_version=0x102d,
    cl_global_mem_size=0x101f,cl_max_compute_units=0x1002;
using Platforms=ClInt(PM_CL_CALL*)(ClUInt,ClPlatform*,ClUInt*);
using Devices=ClInt(PM_CL_CALL*)(ClPlatform,ClULong,ClUInt,ClDevice*,ClUInt*);
using Info=ClInt(PM_CL_CALL*)(ClDevice,ClUInt,std::size_t,void*,std::size_t*);
GpuInventory enumerate(Platforms platforms,Devices devices,Info info);
}
