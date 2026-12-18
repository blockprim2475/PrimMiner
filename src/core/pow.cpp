#include "pow.hpp"
#include <openssl/evp.h>
#include <algorithm>
#include <bit>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <exception>
#include <limits>
namespace zeev {
namespace {
constexpr std::uint64_t iv[8]={0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL};
constexpr unsigned sigma[10][16]={
{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15},{14,10,4,8,9,15,13,6,1,12,0,2,11,7,5,3},
{11,8,12,0,5,2,15,13,10,14,3,6,7,1,9,4},{7,9,3,1,13,12,11,14,2,6,5,10,4,0,15,8},
{9,0,5,7,2,4,10,15,14,1,11,12,6,8,3,13},{2,12,6,10,0,11,8,3,4,13,7,5,15,14,1,9},
{12,5,1,15,14,13,4,10,0,7,6,3,9,2,8,11},{13,11,7,14,12,1,3,9,5,0,15,4,8,6,2,10},
{6,15,14,9,11,3,0,8,12,2,13,7,1,4,10,5},{10,2,8,4,7,6,1,5,15,11,9,14,3,12,13,0}};
Bytes concat(std::span<const std::uint8_t> a,std::span<const std::uint8_t> b){Bytes r;r.reserve(a.size()+b.size());r.insert(r.end(),a.begin(),a.end());r.insert(r.end(),b.begin(),b.end());return r;}
Hash sha3(std::span<const std::uint8_t> data){Hash out{};unsigned n=0;if(EVP_Digest(data.data(),data.size(),out.data(),&n,EVP_sha3_256(),nullptr)!=1||n!=32)throw std::runtime_error("SHA3-256 failed");return out;}
int digit(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;throw std::invalid_argument("invalid hex");}
}
Bytes unhex(const std::string& s){if(s.size()%2)throw std::invalid_argument("odd hex length");Bytes out;out.reserve(s.size()/2);for(std::size_t i=0;i<s.size();i+=2)out.push_back(static_cast<std::uint8_t>((digit(s[i])<<4)|digit(s[i+1])));return out;}
std::string hex(std::span<const std::uint8_t> b){static constexpr char d[]="0123456789abcdef";std::string s;s.reserve(b.size()*2);for(auto x:b){s+=d[x>>4];s+=d[x&15];}return s;}
// Compact RFC 7693 one-block reference implementation; not an optimized miner.
Bytes blake2b(std::span<const std::uint8_t> data,unsigned outlen){
 if(data.size()>128||outlen<1||outlen>64)throw std::invalid_argument("unsupported BLAKE2b input");
 std::uint64_t h[8],v[16],m[16]{};std::copy_n(iv,8,h);h[0]^=0x01010000ULL|outlen;
 for(std::size_t i=0;i<data.size();++i)m[i/8]|=std::uint64_t(data[i])<<(8*(i%8));
 std::copy_n(h,8,v);std::copy_n(iv,8,v+8);v[12]^=data.size();v[14]=~v[14];
 auto g=[&](int a,int b,int c,int d,std::uint64_t x,std::uint64_t y){v[a]+=v[b]+x;v[d]=std::rotr(v[d]^v[a],32);v[c]+=v[d];v[b]=std::rotr(v[b]^v[c],24);v[a]+=v[b]+y;v[d]=std::rotr(v[d]^v[a],16);v[c]+=v[d];v[b]=std::rotr(v[b]^v[c],63);};
 for(int r=0;r<12;++r){const auto& s=sigma[r%10];g(0,4,8,12,m[s[0]],m[s[1]]);g(1,5,9,13,m[s[2]],m[s[3]]);g(2,6,10,14,m[s[4]],m[s[5]]);g(3,7,11,15,m[s[6]],m[s[7]]);g(0,5,10,15,m[s[8]],m[s[9]]);g(1,6,11,12,m[s[10]],m[s[11]]);g(2,7,8,13,m[s[12]],m[s[13]]);g(3,4,9,14,m[s[14]],m[s[15]]);}
 for(int i=0;i<8;++i)h[i]^=v[i]^v[i+8];Bytes out(outlen);for(unsigned i=0;i<outlen;++i)out[i]=static_cast<std::uint8_t>(h[i/8]>>(8*(i%8)));return out;
}
Work prepare_node_header(std::span<const std::uint8_t> raw){
 if(raw.size()!=236)throw std::invalid_argument("expected 236-byte observed node serialization");
 Work w{};std::copy_n(raw.begin(),12,w.begin());std::copy_n(raw.begin()+12,64,w.begin()+32);for(int i=0;i<20;++i)w[12+i]=w[32+i]^w[64+i];
 std::copy_n(raw.begin()+76,128,w.begin()+128);
 std::array<std::uint8_t,32> zero{};auto maskhash=blake2b(concat(raw.subspan(12,32),zero),32);auto subhash=blake2b(raw.subspan(76,128),32);auto commitment=blake2b(concat(subhash,maskhash),32);std::copy(commitment.begin(),commitment.end(),w.begin()+96);return w;
}
// Adapted from hs-miner src/header.c hs_header_share_pow and share preparation.
// Copyright (c) 2018 Christopher Jeffrey, MIT; see third_party/HS-MINER-LICENSE.
Hash share_hash(const Work& work,WorkFormat format){
 std::array<std::uint8_t,128> share{};std::copy_n(work.begin(),128,share.begin());
 if(format==WorkFormat::HandshakeMaskHash){auto sub=blake2b(std::span(work).subspan(128),32);auto commit=blake2b(concat(sub,std::span(work).subspan(96,32)),32);std::copy(commit.begin(),commit.end(),share.begin()+96);}
 Hash pad{};for(unsigned i=0;i<32;++i)pad[i]=work[32+i]^work[64+i];
 auto left=blake2b(share,64);auto right=sha3(concat(share,std::span(pad).first(8)));auto digest=blake2b(concat(concat(left,pad),right),32);Hash out{};std::copy(digest.begin(),digest.end(),out.begin());return out;
}
void set_nonce(Work& w,std::uint32_t n){for(int i=0;i<4;++i)w[i]=static_cast<std::uint8_t>(n>>(8*i));}
ParallelScanResult scan_prepared_parallel(const Work& prepared,const Hash& target,
    std::uint32_t start,std::uint32_t count,unsigned requested_workers) {
    if(count<1||count>50000)throw std::invalid_argument("scan limit 1..50000");
    if(requested_workers<1||requested_workers>32)throw std::invalid_argument("worker count 1..32");
    if(std::uint64_t(start)+count>std::uint64_t(std::numeric_limits<std::uint32_t>::max())+1)
        throw std::invalid_argument("nonce range wraps");
    const unsigned detected=std::max(1u,std::thread::hardware_concurrency());
    // Never request more workers than the OS reports or more than hashes.
    const unsigned workers=std::min({requested_workers,detected,unsigned(count)});
    struct Partial {
        std::optional<std::uint32_t> nonce;
        Hash digest{};
        std::uint32_t attempted{};
        std::exception_ptr failure;
    };
    std::vector<Partial> parts(workers);
    const auto begun=std::chrono::steady_clock::now();
    // Each thread owns its work buffer and result slot. No shared hash context.
    // Joining before aggregation also ensures no result is read while written.
    {
        std::vector<std::jthread> threads;
        threads.reserve(workers);
        for(unsigned worker=0;worker<workers;++worker){
            threads.emplace_back([&,worker]{
                auto& part=parts[worker];
                try {
                    auto work=prepared;
                    const auto first=std::uint64_t(count)*worker/workers;
                    const auto end=std::uint64_t(count)*(worker+1)/workers;
                    for(auto offset=first;offset<end;++offset){
                        const auto nonce=static_cast<std::uint32_t>(std::uint64_t(start)+offset);
                        set_nonce(work,nonce);
                        auto digest=share_hash(work,WorkFormat::ZeevPreparedCommit);
                        ++part.attempted;
                        if(!part.nonce&&!std::lexicographical_compare(target.begin(),target.end(),digest.begin(),digest.end())){
                            part.nonce=nonce;
                            part.digest=digest;
                        }
                    }
                } catch(...) {part.failure=std::current_exception();}
            });
        }
    }
    ParallelScanResult out;out.workers=workers;
    for(const auto& part:parts){
        if(part.failure)std::rethrow_exception(part.failure);
        out.attempted+=part.attempted;
        if(part.nonce&&(!out.nonce||*part.nonce<*out.nonce)){
            out.nonce=part.nonce;out.digest=part.digest;
        }
    }
    if(out.attempted!=count)throw std::logic_error("parallel scan did not cover complete range");
    out.elapsed_seconds=std::max(std::chrono::duration<double>(std::chrono::steady_clock::now()-begun).count(),1e-9);
    return out;
}
CpuSessionResult run_cpu_session(CpuSessionControl& control, unsigned requested_workers,
    unsigned seconds, std::uint32_t max_hashes) {
    if(requested_workers<1||requested_workers>32)throw std::invalid_argument("worker count 1..32");
    if(seconds<1||seconds>120)throw std::invalid_argument("duration 1..120 seconds");
    if(max_hashes<1||max_hashes>cpu_session_hash_cap)throw std::invalid_argument("invalid CPU session hash limit");
    if(control.hashes.load()!=0||control.workers.load()!=0)throw std::invalid_argument("use a fresh session control");
    using clock=std::chrono::steady_clock;
    const auto begun=clock::now(),deadline=begun+std::chrono::seconds(seconds);
    const Work fixture{};const Hash target{};
    CpuSessionResult result;
    // Each batch is disjoint. Cancellation and deadlines are checked between
    // batches; counts reflect completed work, never an estimate.
    while(true) {
        if(control.stop_requested.load()){result.end=SessionEnd::Stopped;break;}
        if(result.hashes>=max_hashes){result.end=SessionEnd::HashLimit;break;}
        if(clock::now()>=deadline){result.end=SessionEnd::Deadline;break;}
        auto batch=scan_prepared_parallel(fixture,target,result.hashes,
            std::min(4096u,max_hashes-result.hashes),requested_workers);
        result.workers=std::max(result.workers,batch.workers);
        result.hashes+=batch.attempted;
        control.workers.store(result.workers);
        control.hashes.store(result.hashes);
    }
    result.elapsed_seconds=std::max(std::chrono::duration<double>(clock::now()-begun).count(),1e-9);
    return result;
}
Benchmark benchmark(std::uint32_t count){if(count<1||count>100000)throw std::invalid_argument("benchmark count outside 1..100000");using clock=std::chrono::steady_clock;Work w{};Benchmark r;auto start=clock::now(),last=start;std::uint32_t prior=0;volatile std::uint8_t sink=0;const auto chunk=std::max(1u,count/30);for(std::uint32_t i=0;i<count;++i){set_nonce(w,i);auto h=share_hash(w,WorkFormat::ZeevPreparedCommit);sink=h[0];if((i+1)%chunk==0||i+1==count){auto now=clock::now();double dt=std::chrono::duration<double>(now-last).count();r.samples.push_back((i+1-prior)/std::max(dt,1e-9));last=now;prior=i+1;}}(void)sink;r.hashes=count;r.hashes_per_second=count/std::max(std::chrono::duration<double>(clock::now()-start).count(),1e-9);return r;}
}
