# 0.3.0-dev testnet readiness — 2026-12-15

> Historical release record. Earlier Heritage pricing below has been superseded by $4.95 USD for the entire collection as of build 0.3.2.

## Source and deployment evidence

Base: `ZeevMiner_0.2.0_Development_Source.zip`. See `PROTOCOL.md` and `STRATUM_0.2.0.md` for pinned upstream source references and observed protocol. The inspected Miningcore revision is `084aec5e6b9688fda191d10061481f5188715ee2`.

- `src/Miningcore/coins.json`, lines 4342–4364: `zeevcoin` template selects BLAKE2b coinbase hashing and Handshake header/block hashing, without a share multiplier override.
- `src/Miningcore/Configuration/ClusterConfig.cs`, lines 565–567: `ZEEVCoinTemplate.ShareMultiplier` defaults to 1.0. This does not verify the deployed configuration.
- `src/Networks/Blockcore.Networks.ZEEV/ZEEVTest.cs` in the pinned node repository: observed Bech32 HRP `zv`. The client validates lowercase witness-format Bech32/Bech32m syntax only; it does not certify address ownership, actual wallet support, or chain identity.
- The public pool webpage `https://testpool.zeevcoin.com/` was not accessible through the web research tool. No verified listener hostname/port/transport was obtained. No guessing ports or submitting live shares.

## New components

- `scan-node` optional starting nonce with strict uint32 and no-wrap validation.
- Bounded multi-batch scanning: track consumed nonce offsets within each parsed job, do not repeat the same ranges on a difficulty-only change. Per-run random four-byte extranonce2 for the pilot. Independent Python verification of a C++ candidate before submission.
- Bounded JSON line framing, deadline, notification draining and revision tracking. If a job or difficulty changes while scanning, discard the old candidate and use the latest job. There is still a race between the last check and the actual submission; the pool is authoritative.
- Explicitly invoked probe and pilot with user-provided testnet endpoint; TLS with normal certificate verification, optional operator-confirmed TCP; no default endpoint or automated connection. Probe subscribes and reads job/difficulty; pilot authorizes and may submit at most one share. No retries on rejected, failed or uncertain acknowledgments. Exit 0 on successful probe or accepted share, 3 if pilot finds no accepted share, 1 on diagnostic error.
- Copper Dark sole standard interface. Settings now describes the future $5 entire Heritage library, not a purchase per theme. No payment code, theme package parser or sales infrastructure in this build.

## Verification completed

Three CTest suites passed on Linux with GCC 14.2, OpenSSL 3.5.7 and Python 3.13.5:
- Offline known-answer proof-of-work tests.
- Seven previous loopback protocol tests (valid mock share, rejected authorization/share, invalid fields, compact targets, independent digest).
- Eight new readiness tests (nonzero nonce range and wraparound, Bech32 checksum and explicit network confirmation, real local TCP probe and pilot CLI, difficulty update, job replacement, no candidate and nonoverlap, framing errors, subscribe-only flow).

All accepted shares are **local fixture responses** with intentionally easy synthetic targets. The new CLI fixture independently verifies the digest using Python hashlib. No public Zeevcoin testnet acceptance, real payout or cross-platform graphical execution has been established. See `READINESS_TEST_RESULTS.txt`.

## Release gates

1. Obtain and verify real listener host, port, transport, live multiplier and payout address from the pool operator. Start with subscribe-only probe. Record actual notify payloads and compare with pinned source (redact addresses as appropriate). Verify zero-root/mask assumptions and target semantics. Obtain authoritative node fixtures, not just synthetic hashes.
2. Run controlled one-share pilot, then independently verify the response and record test evidence. An ordinary pool share target may be unrealistic for the reference CPU budget; arrange an authorized low-difficulty testnet listener if necessary. No repeated attempts without operator review.
3. Integrate native desktop transport and cancellable mining worker; implement reconnect/backoff, sustained job scheduling, telemetry, safe hardware limits and explicit start/stop. Keep live GUI disabled until those protections are tested.
4. Import/modernize pinned HS-Miner CUDA/OpenCL backends; implement Apple Metal and validate each against node and pool fixtures. Existing adapter only reuses the relevant Handshake algorithm concepts/code, not the complete upstream miner. ASIC monitoring is later work.
5. Compile and test all target platforms (Windows, Intel and Apple silicon macOS, Linux). Implement secure declarative theme import with no executable assets, publish Copper Dark by default, keep optional theme distribution separate. Review licensing, third-party notices and code signing before public release.
