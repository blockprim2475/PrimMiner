# PrimMiner 0.4.0-alpha — Windows Testnet Pilot

Published identity: **PrimMiner by BlockPrim**. This developer branch builds on the validated 0.3.3 Windows x64 portable version, adds an explicit testnet diagnostics panel to Pools, and packages the existing bounded protocol helper as a local executable. This is not a production miner. Public testnet acceptance, continuous mining, GPU/ASIC support and payouts remain unverified or unimplemented. See [pilot gates](docs/TESTNET_PILOT_0.4.0.md).

## Product direction

- PrimMiner is intended to become network-agnostic. ZEEV is its first supported reference protocol; no other algorithms have been implemented.
- The publisher identity in this development source is BlockPrim; this is not a published software release.

- Windows, macOS and Linux are equal development targets.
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

`build-core/primminer-cli benchmark` runs a bounded, CPU-only offline benchmark. On Windows multi-config generators the executable is `build-core/Release/primminer-cli.exe`. This does not submit shares or earn coins. Other offline commands: `prepared-share HEX`, `handshake-share HEX`, `node-share HEX`, `scan-node HEX TARGET LIMIT [START]`. `scan-node` handles up to 50,000 hashes per invocation and rejects wraparound.

## 2. Testnet diagnostic (developer-only)

`tools/testnet_pilot.py` is a manually invoked, bounded, cross-platform Python protocol harness using the built C++ reference executable. It has no default endpoint, no mainnet mode, no automatic start, no repeated submission and no private-key inputs. **Do not run against an unverified pool.** The `--confirm-testnet` flag is operator attestation, not cryptographic proof of network identity. The actual testnet Stratum hostname, port and transport must be obtained from the pool operator. A website URL alone is not a Stratum listener. No public pool was contacted for testing this build.

In the packaged Windows build, open **Pools**, enter the verified endpoint and choose **Probe pool**. For a controlled one-share test, also enter the public payout address and operator-confirmed multiplier. Reconfirm testnet status before each operation. The probe does not authorize or submit shares. CLI equivalents follow.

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

See `docs/WINDOWS_PORTABLE.md` for the native Windows build, package and validation workflow. A successful Windows CI run creates the portable ZIP; the source package itself is not runnable. The validated 0.3.3 Windows portable package remains the stable developer baseline.

## 4. Build desktop source

Install Qt 6.5+ (Widgets and Concurrent modules) for your OS/compiler, following the applicable Qt license obligations. Point `CMAKE_PREFIX_PATH` at the Qt kit and `OPENSSL_ROOT_DIR` at OpenSSL if needed.

```
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/kit -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Launch `PrimMiner` (macOS `.app`; Windows `Release/PrimMiner.exe` for multi-config). The diagnostic panel is compiled cross-platform, but the standalone helper is currently packaged only for Windows; the CLI harness remains available for source testing on other operating systems. GCC reference vectors and all 15 Linux loopback tests passed for this alpha source. Windows packaging and GUI testing are CI gates; real desktop visual inspection and live testnet acceptance are still required. No graphical values are fabricated.

## Source structure

- `src/core`: reference proof of work, bounded CPU scan and CLI
- `src/app`: Qt desktop shell and Copper Dark appearance
- `tools`: protocol reference and explicit testnet diagnostic
- `tests`: offline vectors, independent mock-pool verification, diagnostic tests
- `docs`: design reference, pinned upstream sources, release gates and test evidence
- `.github/workflows`: three-platform core CI and Windows portable CI
- `third_party`: HS-Miner MIT notice

Publisher and licensing: PrimMiner by BlockPrim. PrimMiner Community Edition is free; the optional Heritage Collection is $4.95 USD for the full direct-download library. See `docs/PUBLISHER_AND_LICENSING.md` for the current product and licensing status. HS-Miner-derived material retains its MIT notice. New project code is proposed MIT; owner should confirm before publishing. OpenSSL and Qt retain their respective licenses. No upstream GitHub repositories were modified.
