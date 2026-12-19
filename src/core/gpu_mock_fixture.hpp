#pragma once
#include "gpu_target_fixture.hpp"
namespace primminer::detail {
// Two synthetic node-layout jobs used solely by the localhost mock pool.
// No host, wallet, arbitrary work/target or unbounded scanning input.
inline constexpr unsigned mock_nonce_count=256;
inline zeev::Work mock_work(unsigned job){
    if(job!=1&&job!=2)throw std::invalid_argument("Mock job must be 1 or 2");
    std::array<std::uint8_t,236> raw{};
    const std::uint32_t time=0x6553f100u+job-1;
    for(unsigned i=0;i<4;++i)raw[4+i]=static_cast<std::uint8_t>(time>>(8*i));
    for(unsigned i=0;i<32;++i){
        raw[12+i]=static_cast<std::uint8_t>(i);
        raw[132+i]=static_cast<std::uint8_t>(64+i);
        raw[164+i]=static_cast<std::uint8_t>(32+i);
    }
    raw[76]=0x11;raw[77]=0x22;raw[78]=0x33;raw[79]=0x44;
    raw[196]=2; // version (little endian)
    raw[200]=0xff;raw[201]=0xff;raw[202]=0;raw[203]=0x1d;
    return zeev::prepare_node_header(raw);
}
inline zeev::Hash mock_target(){
    const auto data=zeev::unhex("05f5db0a1f000000000000000000000000000000000000000000000000000000");
    zeev::Hash target{};std::copy(data.begin(),data.end(),target.begin());return target;
}
inline std::vector<unsigned> mock_expected(unsigned job){
    if(job==1)return {12,110,123,132};
    if(job==2)return {39,143,186};
    throw std::invalid_argument("Mock job must be 1 or 2");
}
}
