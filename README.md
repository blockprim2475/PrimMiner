# PrimMiner 0.4.13-alpha — bounded variable-job GPU diagnostics

Published identity: **PrimMiner by BlockPrim**. The 0.4.9 physical GTX 1080 Ti Extended diagnostics verified 4,194,304 digests per run at 853,066 and 1,621,838 verified H/s with four and eight CPU verification workers. The previous alpha added a private local mock-pool protocol fixture for two fixed node-header jobs with independent CPU/Python verification, stale-job discard, accepted/rejected/unknown response accounting and no retries. It retains a fixed thermally guarded GPU nonce/target search with candidate-only CPU rehash and independently generated known-answer flags. It retains an explicitly enabled, read-only CPU thermal monitor for supported sensor sources, with a distinct system thermal-state indicator on macOS. CPU thermal data is advisory, not a workload guard; it does not require or install privileged drivers. All existing bounded diagnostic limits, GPU thermal cutoff and full digest verification remain unchanged. See [CPU thermal telemetry and 0.4.9 physical evidence](docs/CPU_THERMAL_0.4.10.md), [extended diagnostics](docs/GPU_EXTENDED_DIAGNOSTICS_0.4.9.md), and [profile and pilot gates](docs/TESTNET_PILOT_0.4.1.md). See [GPU target fixture and CPU telemetry physical evidence](docs/GPU_TARGET_SEARCH_0.4.11.md). See [GPU mock pool diagnostic](docs/GPU_MOCK_POOL_0.4.12.md). 0.4.13 adds a variable-work GPU scanner and private protocol fixture, with a separate explicitly authorized one-share testnet CLI pilot gated on physical fixture success and operator confirmation. See [variable-job GPU pilot](docs/GPU_TESTNET_PILOT_0.4.13.md). No continuous mining, writable thermal controls or verified payouts.

## Product direction

- PrimMiner is intended to become network-agnostic. ZEEV is its first supported reference protocol; no other algorithms have been implemented.
- The publisher identity in this development source is BlockPrim; this is not a published software release.

- Windows, macOS and Linux are equal development targets.
- PrimMiner is the standalone consumer application for one local computer, including future multiple local devices. Fleet management is a separate planned commercial product, PrimMiner Fleet. There is no remote discovery, control, fleet licensing or warehouse management in PrimMiner.
- PrimMiner Community Edition by BlockPrim is free, intended to be open source, with no developer mining fee, hidden mining, ads, subscriptions or paid mining functionality.
- The approved Copper Dark design is the sole standard interface. The updated dashboard design preview is delivered separately; its mining figures are illustrative and not test measurements.
- The optional Heritage Collection is one $4.95 USD purchase for the entire library, direct download. Other future premium interfaces are $9.95 each; no recurring charges or functional restrictions. Theme import, visual assets and storefront are future work. Copper Light is no longer offered in the Settings selector.
- The app never needs private wallet keys. This build is not a wallet.

## 1. Build the offline reference engine and run tests

Requires C++20, CMake 3.21+, OpenSSL development libraries >=1.1.1 and Python 3.9+. On Windows use a compatible OpenSSL installation (e.g. vcpkg with its CMake toolchain); on macOS use openssl@3 (e.g. Homebrew); on Linux install the distribution OpenSSL development package. Set `OPENSSL_ROOT_DIR` if needed.

```
cmake -S . -B build-core -DPRIMMINER_DESKTOP=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```

`build-core/primminer-cli benchmark` runs a bounded, CPU-only offline benchmark. On Windows multi-config generators the executable is `build-core/Release/primminer-cli.exe`. This does not submit shares or earn coins. For a bounded parallel test: `primminer-cli cpu-test 1 2 10000` (seconds, workers, maximum hashes). Read-only advisory CPU thermal snapshot: `primminer-cli cpu-thermal` (platform-dependent, optional Windows WMI provider, no driver installation; UI helper has a watchdog). Read-only local GPU inventory: `primminer-cli gpu-inventory`. Explicit developer-only device test: `primminer-cli gpu-selfcheck 1` (one-based entry from a fresh complete inventory; launches only 68 fixed synthetic digests on one device, then checks every digest against the CPU reference). A further bounded command, `primminer-cli gpu-benchmark 1`, first performs the 68-digest self-check, then measures 4096 hashes and validates every digest. Fixed offline target scan: `primminer-cli gpu-target-fixture 1` (8,192 synthetic nonces, 26 expected candidates, required exact matched NVIDIA temperature; no arbitrary work or pool). Read-only NVIDIA sensors: `primminer-cli gpu-telemetry 1`. Bounded monitored test: `primminer-cli gpu-monitored-test 1 5 3 2` (entry, seconds 1–10, intensity 1–3, optional verification workers 1/2/4/8; default 1, capped by reported logical CPUs, optional hash cap 1048576 or 4194304; default 1048576); it requires exact NVML device identity and valid temperature below 75 C throughout. The cutoff is not a hardware safety guarantee. Start with the Standard cap and repeat four-worker and eight-worker tests separately before selecting Extended (for example, `primminer-cli gpu-monitored-test 1 5 3 4 4194304`). Optional advisory CPU monitoring is separate; stop if the host becomes unstable or unusually hot. These Hardware diagnostics perform no mining or network connection. Other offline commands: `prepared-share HEX`, `handshake-share HEX`, `node-share HEX`, `scan-node HEX TARGET LIMIT [START]`. `scan-node` handles up to 50,000 hashes per invocation and rejects wraparound.

## 2. Testnet diagnostic (developer-only)

`tools/testnet_pilot.py` is a manually invoked, bounded, cross-platform Python protocol harness using the built C++ reference executable. It has no default endpoint, no mainnet mode, no automatic start, no repeated submission and no private-key inputs. **Do not run against an unverified pool.** The `--confirm-testnet` flag is operator attestation, not cryptographic proof of network identity. The pool operator publishes the TCP listeners at https://testpool.zeevcoin.com/connect.html. Verify the current settings before use. A website URL alone is not a Stratum listener. No public pool was contacted for testing this build.

In the packaged Windows build, open **Pools**, select the ZEEV testnet CPU profile (13037), confirm the endpoint and choose **Probe pool**. GPU and ASIC profiles (13038–13040) are probe-only in the desktop UI. A successful probe is required before the GUI permits the bounded CPU pilot. For that test, enter your public testnet payout address and operator-confirmed multiplier, and separately confirm payout ownership. Reconfirm testnet status before each operation. The probe does not authorize or submit shares. CLI equivalents follow.

Read-only subscription probe (no authorization or share submission):

```
python tools/testnet_pilot.py probe --host testpool.zeevcoin.com --port 13037 --transport tcp --confirm-testnet
```

Pilot example (one possible share maximum, only after the probe and configuration are verified; replace all uppercase placeholders):

```
python tools/testnet_pilot.py pilot --host testpool.zeevcoin.com --port 13037 --transport tcp --confirm-testnet --confirm-payout --worker TESTNET_ADDRESS.worker --core PATH_TO_BUILT_CLI --multiplier 1 --hash-limit 50000
```

Use `--transport tcp` only for a confirmed plaintext testnet listener. TLS performs standard certificate and hostname verification; no insecure override. `--worker` accepts testnet Base58Check (double SHA3-256 checksum, versions 66/127) or lowercase `zv1` witness-v0 Bech32 with optional worker suffix; this is only a checksum/format check, not proof of wallet ownership. The witness prefix is shared with mainnet. The pool source currently reports authorization independently of its address-validation result; verify the deployed version and your address with the operator. Verify the address in the testnet wallet first. `--multiplier 1` is the inspected source default; deployed configuration could differ. Maximum 1,000,000 hashes per pilot, at most one submitted share; a successful response is recorded, but a missing/ambiguous response is not retried. At ordinary pool difficulties, this small CPU workload may find no candidate at all. This tool is not a continuous miner and has no thermal control. See `docs/TESTNET_READINESS_0.3.0.md` for protocol behavior, assumptions, test evidence and remaining gates.

### Private test lab — local node synchronization check

Before attempting MiningCore integration, use the source-only [local node preflight](docs/LAB_NODE_PREFLIGHT.md) from the Ubuntu machine running the node. It reads only the explicitly configured IPv4 loopback RPC endpoint, checks sync state and returns no credentials. A sync pass is not authorization to mine. No wallet, pool or payout is accessed.

## 3. Windows portable build

See `docs/WINDOWS_PORTABLE.md` for the native Windows build, package and validation workflow. A successful Windows CI run creates the portable ZIP; the source package itself is not runnable. The validated 0.3.3 Windows portable package remains the stable developer baseline.

## 4. Build desktop source

Install Qt 6.5+ (Widgets and Concurrent modules) for your OS/compiler, following the applicable Qt license obligations. Point `CMAKE_PREFIX_PATH` at the Qt kit and `OPENSSL_ROOT_DIR` at OpenSSL if needed.

```
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/kit -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Launch `PrimMiner` (macOS `.app`; Windows `Release/PrimMiner.exe` for multi-config). The diagnostic panel is compiled cross-platform, but the standalone helper is currently packaged only for Windows; the CLI harness remains available for source testing on other operating systems. Core vector, session and localhost protocol tests are release gates. Windows packaging and GUI testing are CI gates; real desktop visual inspection and live testnet acceptance are still required. No graphical values are fabricated.

## Source structure

- `src/core`: reference proof of work, bounded parallel CPU scan, CPU session and CLI
- `src/app`: Qt desktop shell and Copper Dark appearance
- `tools`: protocol reference and explicit testnet diagnostic
- `tests`: offline vectors, independent mock-pool verification, diagnostic tests
- `docs`: design reference, pinned upstream sources, release gates and test evidence
- `.github/workflows`: three-platform core CI and Windows portable CI
- `third_party`: HS-Miner MIT notice

Publisher and licensing: PrimMiner by BlockPrim. PrimMiner Community Edition is free; the optional Heritage Collection is $4.95 USD for the full direct-download library. See `docs/PUBLISHER_AND_LICENSING.md` for the current product and licensing status. HS-Miner-derived material retains its MIT notice. New project code is proposed MIT; owner should confirm before publishing. OpenSSL and Qt retain their respective licenses. No upstream GitHub repositories were modified.
