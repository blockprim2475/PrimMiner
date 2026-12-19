#include "gpu_digest_verifier.hpp"
#include "gpu_batch_policy.hpp"
#include <algorithm>
#include <array>
#include <condition_variable>
#include <exception>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace primminer {
namespace {
unsigned effective_workers(unsigned requested){
    if(!valid_verifier_workers(requested))throw std::invalid_argument("CPU verification workers must be 1, 2, 4 or 8");
    return std::min(requested,std::max(1u,std::thread::hardware_concurrency()));
}
struct CompareResult {
    unsigned verified{};
    bool mismatch{};
    std::exception_ptr failure;
};
// All digest and hash contexts are thread-local. No worker writes input buffers.
CompareResult compare_range(const zeev::Work& work,std::uint32_t start,
    std::span<const std::uint8_t> digests,unsigned first,unsigned last){
    CompareResult r;
    try{
        for(unsigned i=first;i<last;++i){
            auto candidate=work;
            zeev::set_nonce(candidate,start+i);
            const auto digest=zeev::share_hash(candidate,zeev::WorkFormat::ZeevPreparedCommit);
            if(!std::equal(digest.begin(),digest.end(),digests.begin()+32u*i)){
                r.mismatch=true;break;
            }
            ++r.verified;
        }
    }catch(...){r.failure=std::current_exception();}
    return r;
}
void check_results(std::span<const CompareResult> results,unsigned count){
    unsigned verified=0;
    for(const auto& r:results){
        if(r.failure)std::rethrow_exception(r.failure);
        if(r.mismatch)throw std::runtime_error("Digest mismatch: persistent device output rejected");
        verified+=r.verified;
    }
    if(verified!=count)throw std::runtime_error("Incomplete CPU verification: device output rejected");
}
}
struct GpuDigestVerifier::Impl {
    const unsigned n;
    std::mutex submit_mutex,mutex;
    std::condition_variable available,complete;
    bool stopping=false;
    std::uint64_t generation=0;
    unsigned finished=0,count=0;
    std::uint32_t start=0;
    const zeev::Work* work=nullptr;
    std::span<const std::uint8_t> digests;
    std::array<CompareResult,gpu_verifier_max_workers> results{};
    std::vector<std::thread> threads;

    explicit Impl(unsigned requested):n(effective_workers(requested)){
        if(n==1)return;
        try{
            threads.reserve(n);
            for(unsigned i=0;i<n;++i)threads.emplace_back([this,i]{worker(i);});
        }catch(...){shutdown();throw;}
    }
    ~Impl(){shutdown();}
    void shutdown(){
        {
            std::lock_guard lock(mutex);stopping=true;
        }
        available.notify_all();
        for(auto& t:threads)if(t.joinable())t.join();
    }
    void worker(unsigned index){
        std::unique_lock lock(mutex);
        std::uint64_t seen=0;
        while(true){
            available.wait(lock,[&]{return stopping||generation!=seen;});
            if(stopping)return;
            seen=generation;
            // Immutable per-batch snapshot while holding the shared mutex.
            const auto* batch_work=work;
            const auto batch_start=start;
            const auto batch_digests=digests;
            // Disjoint contiguous partitions cover [0,count) without gaps.
            const unsigned first=count*index/n,last=count*(index+1)/n;
            lock.unlock();
            auto result=compare_range(*batch_work,batch_start,batch_digests,first,last);
            lock.lock();
            results[index]=std::move(result);
            if(++finished==n)complete.notify_one();
        }
    }
    void verify(const zeev::Work& w,std::uint32_t nonce,unsigned size,std::span<const std::uint8_t> bytes){
        if(size<1||size>gpu_monitor_batch_max||bytes.size()!=size*32u||
           std::uint64_t(nonce)+size>std::uint64_t(std::numeric_limits<std::uint32_t>::max())+1)
            throw std::invalid_argument("Invalid CPU verification batch");
        // Serialize callers; the current batch's readback buffer cannot be
        // replaced by another submission while the barrier is waiting.
        std::lock_guard submit_lock(submit_mutex);
        if(n==1){
            const auto r=compare_range(w,nonce,bytes,0,size);
            check_results(std::span<const CompareResult>(&r,1),size);
            return;
        }
        std::unique_lock lock(mutex);
        work=&w;start=nonce;count=size;digests=bytes;finished=0;
        ++generation;
        available.notify_all();
        complete.wait(lock,[&]{return finished==n;});
        // Every worker has stopped accessing the caller's data before return,
        // including the mismatch/exception path.
        work=nullptr;digests={};
        check_results(std::span<const CompareResult>(results.data(),n),size);
    }
};
GpuDigestVerifier::GpuDigestVerifier(unsigned requested_workers):p_(std::make_unique<Impl>(requested_workers)){}
GpuDigestVerifier::~GpuDigestVerifier()=default;
unsigned GpuDigestVerifier::workers()const noexcept{return p_->n;}
void GpuDigestVerifier::verify(const zeev::Work& work,std::uint32_t start,unsigned count,
    std::span<const std::uint8_t> digests){p_->verify(work,start,count,digests);}
}
