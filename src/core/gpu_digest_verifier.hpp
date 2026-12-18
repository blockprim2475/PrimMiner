#pragma once
#include "pow.hpp"
#include <memory>
#include <span>

namespace primminer {
inline constexpr unsigned gpu_verifier_max_workers=8;
inline constexpr bool valid_verifier_workers(unsigned n){return n==1||n==2||n==4||n==gpu_verifier_max_workers;}

// A bounded CPU reference comparator. With multiple workers, reuse a small pool
// across batches. One worker preserves the serial calling-thread reference path.
// The input work and readback data remain immutable until every worker joins the
// batch barrier. Success means every digest compared; mismatches throw.
class GpuDigestVerifier {
    struct Impl;
    std::unique_ptr<Impl> p_;
public:
    explicit GpuDigestVerifier(unsigned requested_workers);
    ~GpuDigestVerifier();
    GpuDigestVerifier(const GpuDigestVerifier&)=delete;
    GpuDigestVerifier& operator=(const GpuDigestVerifier&)=delete;
    unsigned workers()const noexcept;
    void verify(const zeev::Work& work,std::uint32_t start,unsigned count,
                std::span<const std::uint8_t> digests);
};
}
