#pragma once
// Shared optional system OpenCL loader. No SDK or bundled vendor driver.
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif
namespace primminer::detail {
class OpenClRuntime {
#if defined(_WIN32)
    HMODULE handle=LoadLibraryExW(L"OpenCL.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
#else
#if defined(__APPLE__)
    void* handle=dlopen("/System/Library/Frameworks/OpenCL.framework/OpenCL",RTLD_NOW|RTLD_LOCAL);
#else
    void* handle=dlopen("libOpenCL.so.1",RTLD_NOW|RTLD_LOCAL);
#endif
#endif
public:
    OpenClRuntime()=default;
    OpenClRuntime(const OpenClRuntime&)=delete;
    ~OpenClRuntime(){if(handle){
#if defined(_WIN32)
        FreeLibrary(handle);
#else
        dlclose(handle);
#endif
    }}
    template<class T> T find(const char* name)const{
        if(!handle)return nullptr;
#if defined(_WIN32)
        return reinterpret_cast<T>(GetProcAddress(handle,name));
#else
        return reinterpret_cast<T>(dlsym(handle,name));
#endif
    }
};
}
