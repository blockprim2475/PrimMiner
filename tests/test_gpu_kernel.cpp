#include "pow.hpp"
#include "gpu_target_fixture.hpp"
#include "gpu_mock_fixture.hpp"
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
    using namespace primminer::detail;
    const auto w=target_fixture_work();
    const auto t=target_fixture_target();
    unsigned total=0;
    for(unsigned offset=0;offset<target_fixture_count;offset+=target_fixture_batch){
        std::vector<std::uint8_t> flags(target_fixture_batch,0xa5);
        std::vector<unsigned> expected;
        for(auto hit:target_fixture_offsets)
            if(hit>=offset&&hit<offset+target_fixture_batch)expected.push_back(hit-offset);
        if(reference_offsets(w,t,target_fixture_start+offset,target_fixture_batch)!=expected)
            throw std::runtime_error("Independent known-answer target list disagrees with CPU reference");
        for(unsigned i=0;i<flags.size();++i){
            opencl_cpu_shim::id=i;
            opencl_cpu_shim::primminer_target_fixture(w.data(),target_fixture_start+offset,t.data(),flags.data());
        }
        total+=verify_target_flags(w,t,target_fixture_start+offset,flags,expected);
        auto reject=[&](std::vector<std::uint8_t> bad){
            bool rejected=false;
            try{verify_target_flags(w,t,target_fixture_start+offset,bad,expected);}
            catch(const std::runtime_error&){rejected=true;}
            if(!rejected)throw std::runtime_error("Corrupt target flags accepted");
        };
        auto bad=flags;bad[0]=0xa5;reject(bad);
        bad=flags;bad[0]^=1;reject(bad);
        if(!expected.empty()){bad=flags;bad[expected[0]]=0;reject(bad);}
    }
    // Even an expected positive cannot pass without an independent CPU digest.
    bool rejected=false;
    try{
        std::array<std::uint8_t,1> forged{1};
        std::array<unsigned,1> expected{0};
        zeev::Hash impossible{};
        verify_target_flags(w,impossible,target_fixture_start,forged,expected);
    }catch(const std::runtime_error&){rejected=true;}
    if(!rejected)throw std::runtime_error("CPU candidate verification was bypassed");
    if(total!=26||valid_target_batch(0xffffffffu,2)||!valid_target_batch(0xffffffffu,1)||
        valid_target_batch(0,0)||valid_target_batch(0,target_fixture_batch+1))
        throw std::runtime_error("Target fixture bounds or count failed");
    const auto start=0xffffffffu-16;
    auto ew=w;zeev::set_nonce(ew,0xffffffffu);
    auto eq=zeev::share_hash(ew,zeev::WorkFormat::ZeevPreparedCommit);
    zeev::Hash all{};all.fill(0xff);zeev::Hash zero{};
    for(auto threshold:{all,zero,eq}){
        auto expected=reference_offsets(w,threshold,start,17);
        std::array<std::uint8_t,17> flags{};
        for(unsigned i=0;i<17;++i){
            opencl_cpu_shim::id=i;
            opencl_cpu_shim::primminer_target_fixture(w.data(),start,threshold.data(),flags.data());
        }
        verify_target_flags(w,threshold,start,flags,expected);
        if(threshold==eq&&flags.back()!=1)throw std::runtime_error("Equality was excluded");
    }
    for(unsigned job:{1u,2u}){
        auto work=mock_work(job);auto target=mock_target();auto expected=mock_expected(job);
        if(reference_offsets(work,target,0,mock_nonce_count)!=expected)
            throw std::runtime_error("mock job serialization/target mismatch");
        std::vector<std::uint8_t> flags(mock_nonce_count,0xa5);
        for(unsigned i=0;i<flags.size();++i){
            opencl_cpu_shim::id=i;
            opencl_cpu_shim::primminer_target_fixture(work.data(),0,target.data(),flags.data());
        }
        if(verify_target_flags(work,target,0,flags,expected)!=expected.size())
           throw std::runtime_error("mock job target mismatch");
    }
    std::cout<<"Two mock node jobs: 512 target flags matched independently generated hits\n";
    std::cout<<"OpenCL kernel CPU-shim reference comparisons: "<<checked
        <<" passed; 8243 target flags checked, 26 fixed candidates matched; corrupted flags rejected\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
