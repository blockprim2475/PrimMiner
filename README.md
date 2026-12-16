# PrimMiner 0.3.3-dev — Windows Portable Build Preparation

Published identity: **PrimMiner by BlockPrim**. This patch derives from PrimMiner 0.3.2 and adds Windows x64 desktop packaging and a GUI smoke-test mode. The $4.95 Heritage Collection pricing is unchanged. The mining engine and testnet protocol remain unchanged. This is a developer source package, **not** a production miner or a compiled desktop installer. The 0.3.0 public accepted-share milestone remains open. All automated tests in this package used local fixtures on Linux, not the public testnet.

## Product direction

- PrimMiner is intended to become network-agnostic. ZEEV is its first supported reference protocol; no other algorithms have been implemented.
- The publisher identity in this development source is BlockPrim; this is not a published software release.

- Windows, macOS and Linux are equal development targets.
- PrimMiner Community Edition by BlockPrim is free, intended to be open source, with no developer mining fee, hidden mining, ads, subscriptions or paid mining functionality.
- The approved Copper Dark design is the sole standard interface. The updated dashboard design preview is delivered separately; its mining figures are illustrative and not test measurements.
- The optional Heritage Collection is one $4.95 USD purchase for the entire library, direct download. No individual purchases, recurring charges or functional restrictions. Theme import, visual assets and storefront are future work. Copper Light is no longer offered in the Settings selector.
- The app never needs private wallet keys. This build is not a wallet.

## 1. Build the offline reference engine and run tests

Requires C++20, CMake 3.21+, OpenSSL development libraries >=1.1.1 and Python 3.9+. On Windows use a compatible OpenSSL installation (e.g. vcpkg with its CMake toolchain); on macOS use openssl@3 (e.g. Homebrew); on Linux install the distribution OpenSSL development package. Set `OPENSSL_ROOT_DIR` if needed.

```
cmake -S . -B build-core -DPRIMMINER_DESKTOP=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-core --config Release
ctest --test-dir build-core -C Release --output-on-failure
```

`build-core/primminer-cli benchmark` runs a bounded, CPU-only offline benchmark. On Windows multi-config generators the executable is `build-core/Release/primminer-cli.exe`. This does not submit shares or earn coins. Other offline commands: `prepared-share HEX`, `handshake-share HEX`, `node-share HEX`, `scan-node HEX TARGET LIMIT [START]`. `scan-node` handles up to 50,000 hashes per invocation and rejects wraparound.

## 2. Testnet diagnostic (developer-only)

`tools/testnet_pilot.py` is a manually invoked, bounded, cross-platform Python protocol harness using the built C++ reference executable. It has no default endpoint, no mainnet mode, no automatic start, no repeated submission and no private-key inputs. **Do not run against an unverified pool.** The `--confirm-testnet` flag is operator attestation, not cryptographic proof of network identity. The actual testnet Stratum hostname, port and transport must be obtained from the pool operator. A website URL alone is not a Stratum listener. No public pool was contacted for testing this build.

Read-only subscription probe (no authorization or share submission):

```
python tools/testnet_pilot.py probe --host CONFIRMED_HOST --port CONFIRMED_PORT --transport tls --confirm-testnet
```

Pilot example (one possible share maximum, only after the probe and configuration are verified; replace all uppercase placeholders):

```
python tools/testnet_pilot.py pilot --host CONFIRMED_HOST --port CONFIRMED_PORT --transport tls --confirm-testnet --worker TESTNET_ADDRESS.worker --core PATH_TO_BUILT_CLI --multiplier 1 --hash-limit 50000
```

Use `--transport tcp` only for a confirmed plaintext testnet listener. TLS performs standard certificate and hostname verification; no insecure override. `--worker` accepts a lowercase `zv` Bech32/Bech32m witness address with optional worker suffix; this is only a syntactic checksum check, not proof of network identity or payout ownership. Verify the address in the testnet wallet first. `--multiplier 1` is the inspected source default; deployed configuration could differ. Maximum 1,000,000 hashes per pilot, at most one submitted share; a successful response is recorded, but a missing/ambiguous response is not retried. At ordinary pool difficulties, this small CPU workload may find no candidate at all. This tool is not a continuous miner and has no thermal control. See `docs/TESTNET_READINESS_0.3.0.md` for protocol behavior, assumptions, test evidence and remaining gates.

## 3. Windows portable build

See `docs/WINDOWS_PORTABLE.md` for the native Windows build, package and validation workflow. A Windows CI run is required to create the actual executable. The source package itself is not runnable.

## 4. Build desktop source

Install Qt 6.5+ (Widgets and Concurrent modules) for your OS/compiler, following the applicable Qt license obligations. Point `CMAKE_PREFIX_PATH` at the Qt kit and `OPENSSL_ROOT_DIR` at OpenSSL if needed.

```
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/kit -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Launch `PrimMiner` (macOS `.app`; Windows `Release/PrimMiner.exe` for multi-config). Qt and CMake are not installed in the current development environment, so the graphical source and CMake configuration have not been compiled or runtime-tested. The CLI and test executable were built directly with GCC, and all offline regression suites passed (see `docs/WINDOWS_PREPARATION_TEST_RESULTS.txt`). The desktop shell still performs an offline benchmark only; the separate Python pilot is not wired into it. The GUI uses a neutral text wordmark, PrimMiner by BlockPrim, pending any formal logo artwork. Packaging, code signing, GPU/ASIC support and the Heritage library are not implemented. No graphical values are fabricated.

## Source structure

- `src/core`: reference proof of work, bounded CPU scan and CLI
- `src/app`: Qt desktop shell and Copper Dark appearance
- `tools`: protocol reference and explicit testnet diagnostic
- `tests`: offline vectors, independent mock-pool verification, diagnostic tests
- `docs`: design reference, pinned upstream sources, release gates and test evidence
- `.github/workflows`: proposed three-platform core CI (not executed remotely)
- `third_party`: HS-Miner MIT notice

Publisher and licensing: PrimMiner by BlockPrim. PrimMiner Community Edition is free; the optional Heritage Collection is $4.95 USD for the full direct-download library. See `docs/PUBLISHER_AND_LICENSING.md` for the current product and licensing status. HS-Miner-derived material retains its MIT notice. New project code is proposed MIT; owner should confirm before publishing. OpenSSL and Qt retain their respective licenses. No upstream GitHub repositories were modified.
