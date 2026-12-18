#include "pow.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
namespace opencl_cpu_shim {
// Compile the actual OpenCL kernel as ordinary C++ for deterministic digest
// comparison. This does not test an OpenCL compiler, runtime or GPU driver.
using uchar=std::uint8_t;using uint=std::uint32_t;using ulong=std::uint64_t;
static std::size_t id=0;
inline std::size_t get_global_id(uint){return id;}
#define __constant const
#define __private
#define __global
#define __kernel
#include "../src/core/kernels/share_hash.cl"
#undef __constant
#undef __private
#undef __global
#undef __kernel
}
int main(){
 try{
    std::mt19937 random(0x5052494d);
    const std::array<std::uint32_t,5> starts={0,1,0xff,0x12345678u,std::numeric_limits<std::uint32_t>::max()-16};
    unsigned checked=0;
    for(unsigned fixture=0;fixture<8;++fixture){
        zeev::Work w{};
        if(fixture==1){for(unsigned i=0;i<w.size();++i)w[i]=static_cast<std::uint8_t>(i);}
        else if(fixture>1){for(auto& b:w)b=static_cast<std::uint8_t>(random());}
        for(auto start:starts){
            std::array<std::uint8_t,17*32> output{};
            for(unsigned i=0;i<17;++i){
                opencl_cpu_shim::id=i;
                opencl_cpu_shim::primminer_share_fixture(w.data(),start,output.data());
            }
            for(unsigned i=0;i<17;++i){
                auto expected=w;zeev::set_nonce(expected,start+i);
                auto digest=zeev::share_hash(expected,zeev::WorkFormat::ZeevPreparedCommit);
                if(!std::equal(digest.begin(),digest.end(),output.begin()+i*32))throw std::runtime_error("kernel/reference digest mismatch");
                ++checked;
            }
        }
    }
    std::cout<<"OpenCL kernel CPU-shim reference comparisons: "<<checked<<" passed\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
