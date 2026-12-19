#include "gpu_digest_verifier.hpp"
#include "gpu_selfcheck.hpp"
#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace primminer;
void require(bool value){if(!value)throw std::runtime_error("GPU verifier fixture failed");}
template<class F>void require_rejected(F fn){bool rejected=false;try{fn();}catch(const std::exception&){rejected=true;}require(rejected);}
std::vector<std::uint8_t> make_readback(const zeev::Work& work,std::uint32_t start,unsigned count){
    std::vector<std::uint8_t> bytes(count*32u);
    for(unsigned i=0;i<count;++i){
        auto w=work;zeev::set_nonce(w,start+i);
        const auto digest=zeev::share_hash(w,zeev::WorkFormat::ZeevPreparedCommit);
        std::copy(digest.begin(),digest.end(),bytes.begin()+i*32u);
    }
    return bytes;
}
int main(){
    zeev::Work work{};
    for(unsigned i=0;i<work.size();++i)work[i]=static_cast<std::uint8_t>(i*23u+117u);
    require_rejected([]{GpuDigestVerifier v(0);});
    require_rejected([]{GpuDigestVerifier v(3);});
    require_rejected([]{GpuDigestVerifier v(5);});
    require_rejected([]{GpuDigestVerifier v(9);});
    require_rejected([]{GpuDigestVerifier v(16);});
    require(gpu_monitored_test(1,5,3,{},3).state==GpuSelfcheckResult::State::Failed);
    for(unsigned requested:{1u,2u,4u,8u}){
        GpuDigestVerifier verifier(requested);
        require(verifier.workers()==std::min(requested,std::max(1u,std::thread::hardware_concurrency())));
        // Vary partition sizes, including fewer hashes than workers and a
        // partial batch. Repeat on the same worker pool.
        for(unsigned count:{1u,3u,7u,8u,9u,127u,128u,257u,4096u,17u}){
            const std::uint32_t start=count==17?std::numeric_limits<std::uint32_t>::max()-16:0x12345678u;
            auto bytes=make_readback(work,start,count);
            verifier.verify(work,start,count,bytes);
            // Corruption at first, middle and last position must fail closed.
            for(unsigned at:{0u,count/2,count-1}){
                bytes[at*32u+13]^=1;
                require_rejected([&]{verifier.verify(work,start,count,bytes);});
                bytes[at*32u+13]^=1;
            }
            verifier.verify(work,start,count,bytes);
            require_rejected([&]{verifier.verify(work,start,count,std::span<const std::uint8_t>(bytes).first(bytes.size()-1));});
        }
        auto two=make_readback(work,0,2);
        require_rejected([&]{verifier.verify(work,std::numeric_limits<std::uint32_t>::max(),2,two);});
        require_rejected([&]{verifier.verify(work,0,0,{});});
        require_rejected([&]{verifier.verify(work,0,4097,{});});
        std::cout<<"Parallel verifier fixture passed; requested "<<requested<<", effective "<<verifier.workers()<<" worker(s).\n";
    }
}
