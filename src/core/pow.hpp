#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <optional>
#include <string>
#include <vector>
namespace zeev {
using Bytes=std::vector<std::uint8_t>;
using Hash=std::array<std::uint8_t,32>;
using Work=std::array<std::uint8_t,256>;
enum class WorkFormat { HandshakeMaskHash, ZeevPreparedCommit };
Bytes unhex(const std::string& s);
std::string hex(std::span<const std::uint8_t> bytes);
// BLAKE2b with a configured digest length; one-block inputs only.
Bytes blake2b(std::span<const std::uint8_t> data, unsigned outlen);
// Converts the 236-byte node serialization to its 256-byte ToMiner layout.
// Mirrors the observed node code's zero mask commitment; returns unmasked work.
Work prepare_node_header(std::span<const std::uint8_t> serialized);
// Raw share digest in cryptographic byte order. NOT a consensus block hash.
Hash share_hash(const Work& work, WorkFormat format);
void set_nonce(Work& work, std::uint32_t nonce);
// Offline CPU development primitive. Scan an entire bounded range exactly once,
// partitioned into disjoint contiguous intervals. Return lowest qualifying nonce
// and total attempted; do not stop early so the result describes a complete range.
struct ParallelScanResult {
    std::optional<std::uint32_t> nonce;
    Hash digest{};
    std::uint32_t attempted{};
    unsigned workers{};
    double elapsed_seconds{};
};
ParallelScanResult scan_prepared_parallel(const Work& prepared, const Hash& target,
    std::uint32_t start, std::uint32_t count, unsigned requested_workers);
struct Benchmark { double hashes_per_second{}; std::vector<double> samples; std::uint32_t hashes{}; };
// Bounded, offline, single-thread CPU benchmark; no network or wallet access.
Benchmark benchmark(std::uint32_t count=12000);
}
