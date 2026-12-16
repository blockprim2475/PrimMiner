# Build 0.2.0 — Zeevcoin Stratum reference

Date: 2026-12-15. Development-only. No public mining, fees or private keys.

## Pinned upstream evidence
Miningcore: https://github.com/ZEEV-Platform/miningcore/tree/084aec5e6b9688fda191d10061481f5188715ee2
- `src/Miningcore/Blockchain/ZEEV/ZEEVPool.cs`: subscription, authorization, initial notifications, share response.
- `src/Miningcore/Blockchain/ZEEV/ZEEVJobManager.cs`: subscriber data, submission array order, share multiplier from coin configuration.
- `src/Miningcore/Blockchain/ZEEV/ZEEVJob.cs`: lines 321–350 header fields; 431–490 hashing, share difficulty and candidate validation; 790–801 notification; 819–849 time/nonce validation.
- `src/Miningcore/Blockchain/ZEEV/ZEEVConstants.cs`: 8-byte extranonce placeholder and Diff1.
- `src/Miningcore/Blockchain/ZEEV/ZEEVExtraNonceProvider.cs`: four-byte extranonce1 provider.
- `src/Miningcore/Blockchain/ZEEV/ZEEVBlockHeader.cs`: `ToMiner` uses a precomputed commitment and big-endian displayed root bytes, with little-endian numeric fields.
- `src/Miningcore/Crypto/Hashing/Algorithms/Handshake.cs`: raw digest reversed for pool-side uint256 construction.
- `src/Miningcore/Extensions/ArrayExtensions.cs`: `ToBigInteger` uses unsigned little-endian bytes; raw digest is compared as big-endian in this client.
Node and HS-Miner revisions remain pinned in `PROTOCOL.md`.

## Observed wire protocol
Newline-delimited JSON RPC. Subscribe `[user-agent]`; response `[subscriptions, extraNonce1, extraNonce2Size]`. Authorize `[address.worker, password]`. Nine notify fields: job ID, previous block hash, merkle root, witness root, tree root, reserved root, version, compact bits, time. Submit `[worker, job ID, extraNonce2, nTime, nonce]` with optional version bits not used by this client. `mining.set_difficulty` provides the current share difficulty. Both nonce/time are eight hex digits in submissions. Extranonce1/2 are four bytes each under the observed settings; zero-pad to 24 bytes in the header. Use the published roots as displayed, do not reconstruct Bitcoin-style coinbase branches. The inspected server hardcodes tree/reserved/mask roots to zero; the client rejects nonzero or null tree/reserved values. Build 0.2.0 does not negotiate version rolling.

## Local verification
The Python session runs exclusively against a fixture via the `local_session` loopback entry point. It invokes the existing C++ reference implementation for a bounded CPU nonce scan, compares the digest with independent Python hashlib, then submits to the fixture. The fixture verifies the nonce, wire parameters and digest independently. Source-based assumptions are not proof of compatibility with a deployed server. For the fixture only the multiplier is 1 and difficulty 0.0000001; production multiplier has not been verified. Strict share threshold uses floor(Diff1 × multiplier / difficulty); no exploitation of the server's tolerance or previous difficulty. No block-candidate bypass implemented. No real network target or economic result is represented by this fixture.

## Next gate
Verify deployed public testnet host, port, transport/TLS, actual configuration multiplier, live notify field values, authorized testnet payout address, and real node/pool fixtures including target/byte order and mask. Validate behavior during new jobs, disconnects, difficulty updates, stale submissions and duplicate work. Implement asynchronous native transport (Qt), cancellable job batches, non-overlapping ranges, backoff, secure config and hardware/thermal controls before enabling real mining. This build has neither external pool connectivity nor continuous hashing nor GPU acceleration nor native Apple Metal. Existing Qt desktop source is retained but not connected to the Python protocol test and has not been compiled here. Windows/macOS/Linux remain equal targets; only Linux reference tests have run. No changes to either upstream GitHub repository.
