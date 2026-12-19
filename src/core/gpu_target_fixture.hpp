#pragma once
#include "pow.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>
namespace primminer::detail {
inline constexpr std::uint32_t target_fixture_start=0x02000000u;
inline constexpr unsigned target_fixture_count=8192;
inline constexpr unsigned target_fixture_batch=2048;
// Independently generated with Python hashlib, see docs/GPU_TARGET_SEARCH_0.4.11.md.
inline constexpr std::array<unsigned,26> target_fixture_offsets={
    699,865,1447,1682,1870,1879,2581,2635,2749,2825,3054,3217,3259,
    3435,4550,4666,4694,4900,5191,5282,7246,7305,7633,7724,7761,8127};
inline zeev::Work target_fixture_work(){
    zeev::Work w{};
    for(unsigned i=0;i<w.size();++i)w[i]=static_cast<std::uint8_t>(i*23u+117u);
    return w;
}
inline zeev::Hash target_fixture_target(){
    zeev::Hash t{};t.fill(0xff);t[0]=0;return t;
}
inline bool valid_target_batch(std::uint32_t start,std::size_t count){
    return count>0&&count<=target_fixture_batch&&
        std::uint64_t(start)+count<=std::uint64_t(std::numeric_limits<std::uint32_t>::max())+1;
}
// This is a fixed test harness, not a pool validator. Exact expected flags
// detect both false positives and missing candidates; CPU rehashes every hit.
inline unsigned verify_target_flags(const zeev::Work& work,const zeev::Hash& target,
    std::uint32_t start,std::span<const std::uint8_t> flags,std::span<const unsigned> expected){
    if(!valid_target_batch(start,flags.size()))throw std::runtime_error("Invalid target fixture batch");
    if(!std::is_sorted(expected.begin(),expected.end())||
       std::adjacent_find(expected.begin(),expected.end())!=expected.end()||
       (!expected.empty()&&expected.back()>=flags.size()))throw std::runtime_error("Invalid expected offsets");
    unsigned hits=0;
    for(unsigned i=0;i<flags.size();++i){
        const bool wanted=std::binary_search(expected.begin(),expected.end(),i);
        if(flags[i]>1)throw std::runtime_error("Unwritten or invalid target flag");
        if(flags[i]!=(wanted?1:0))throw std::runtime_error("Target flag mismatch; missing or unexpected candidate");
        if(flags[i]){
            auto w=work;zeev::set_nonce(w,start+i);
            if(zeev::share_hash(w,zeev::WorkFormat::ZeevPreparedCommit)>target)
                throw std::runtime_error("CPU rejected target candidate");
            ++hits;
        }
    }
    return hits;
}
inline std::vector<unsigned> reference_offsets(const zeev::Work& work,const zeev::Hash& target,
    std::uint32_t start,unsigned count){
    if(!valid_target_batch(start,count))throw std::runtime_error("Invalid reference target batch");
    std::vector<unsigned> out;
    for(unsigned i=0;i<count;++i){
        auto w=work;zeev::set_nonce(w,start+i);
        if(zeev::share_hash(w,zeev::WorkFormat::ZeevPreparedCommit)<=target)out.push_back(i);
    }
    return out;
}
}
