# Protocol integration notes

Source revisions inspected on 2026-12-15:
- HS-Miner: https://github.com/handshake-org/hs-miner/tree/91838a9e4abb70b4ebb668804f375789e0a31234 (MIT). `src/header.c` share construction and share proof-of-work, `src/simple.cc`, `test/vendor/powHash.js`.
- Zeevcoin: https://github.com/ZEEV-Platform/blockcoreZeev/tree/21790284bf17dfb575115c609021e9d0bf1fd3bc . `src/Networks/Blockcore.Networks.ZEEV/Crypto/HandShake.cs` and `Consensus/ZEEVBlockHeader.cs`.
- HandyMiner: https://github.com/HandyOSS/HandyMiner-CLI (reference only; license not established, no code imported).

The initial adapter adapts HS-Miner's share preparation and hash sequence, not the entire upstream engine. The existing CUDA/OpenCL backends are not yet imported. A direct Git clone from this environment failed because network DNS is unavailable; inspect/fetch the pinned upstream code on the development machine before importing kernels. Keep the upstream MIT notice.

## Critical distinction
Both work formats have 256 bytes. Offsets 0–11 nonce/time, 12–31 padding, 32–63 previous block, 64–95 tree root, 96–127 commitment field, 128–255 subheader. In HS-Miner input, 96–127 is the mask hash; it calculates BLAKE2b-256(subhash || maskhash) before hashing the 128-byte share. In the inspected Zeevcoin `ToMiner()`, that slot is already the commitment. The `prepare_node_header` adapter assumes the actual serialized fields in `ReadWrite` total 236 bytes, although `HeaderSize` reports 256; verify using real node fixtures. The observed node commitment uses a zero mask in `maskHash()`. A separate mask XOR is applied by `GetPoWHash()`. This first build deliberately returns the raw share digest only, not a full consensus hash or target validation. Do not feed a prepared work buffer into upstream HS-Miner as-is or assume raw hash equality implies accepted mining work.

## Release gates before any live mining

Build 0.3.0-dev extends the 0.2.0 loopback Stratum reference with a bounded, manually configured developer diagnostic; see `TESTNET_READINESS_0.3.0.md`. These gates remain required for public network use.
1. Obtain exact testnet Stratum endpoint, port, TLS support, source/configuration, actual subscribe/authorize/notify/difficulty/submit examples, public payout-address format, and response examples. No guesses.
2. Obtain authoritative node fixtures: serialized header, ToMiner output, raw share hash, nonzero mask, final consensus hash and target comparison. Check endianness, compact bits, mask semantics, accepted/rejected vectors, nonce/extranonce handling and job invalidation.
3. Import pinned HS-Miner CPU/CUDA/OpenCL source as appropriate, adapt work format, test against reference and use safe non-overlapping nonce ranges. Implement Apple Metal backend with the same fixtures. Modernize dependencies and review upstream licenses.
4. Test CPU and every GPU backend against fixtures on Windows, Intel and Apple silicon macOS, Linux; verify accepted testnet shares on each platform; test reconnection, stale jobs, cancellation and thermal controls. Live hashing must require explicit user start; no autostart or hidden fees.
5. Independently review code, release checksums, packaging/signing costs and reproducible builds. No mainnet release until independently verified. 

The hash vectors shipped here are synthetic expected outputs computed separately using Python hashlib, not consensus fixtures or pool acceptance evidence. The benchmark uses a synthetic prepared buffer only and produces no coins.
